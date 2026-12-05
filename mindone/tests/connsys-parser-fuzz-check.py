# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

CHECK = 'connsys-parser-fuzz'

REMOVED_FILES = (
    'modules/wlan_drv_gen4m_6789/os/linux/gl_wext.c',
    'modules/wlan_drv_gen4m_6789/os/linux/gl_wext_priv.c',
    'modules/wlan_drv_gen4m_6789/os/linux/gl_proc.c',
    'modules/wlan_drv_gen4m_6789/mgmt/wapi.c',
    'modules/wmt_drv/common_detect/sdio_detect.c',
    'modules/wmt_drv/common_main/platform/mtk_wcn_cmb_hw.c',
    'modules/wmt_drv/common_main/linux/hif_sdio.c',
    'modules/wmt_drv/common_main/linux/stp_dbg_combo.c',
    'modules/wmt_drv/common_main/linux/stp_sdio.c',
    'modules/wmt_drv/common_main/linux/stp_uart.c',
)


def fail(msg):
    raise SystemExit(f'{CHECK}: {msg}')


def extract_function(text, signature_regex, name):
    m = re.search(signature_regex + r'.*?^\}', text, re.M | re.S)
    if not m:
        fail(f'could not extract {name}')
    return m.group(0)


def compile_and_run(tmpdir, harness_c, name, extracted_inc, expect_pass=True):
    case_dir = tmpdir / name
    case_dir.mkdir()
    (case_dir / 'extracted_parsers.inc').write_text(extracted_inc)
    bin_path = case_dir / 'runner'
    built = subprocess.run(
        ['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
         '-I', str(case_dir),
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
         str(harness_c), '-o', str(bin_path)],
        capture_output=True, text=True, timeout=60,
    )
    if built.returncode != 0:
        fail(f'compile failed for {name}:\n{built.stderr}')
    run = subprocess.run([str(bin_path)], capture_output=True, text=True, timeout=30)
    if expect_pass and run.returncode != 0:
        fail(f'{name} failed (rc={run.returncode}):\n{run.stdout}\n{run.stderr}')
    if not expect_pass and run.returncode == 0:
        fail(f'mutant {name} unexpectedly passed')
    return run.stdout.strip()


def main():
    parser = argparse.ArgumentParser(description='ASan/UBSan fuzz and mutation check for Connsys parsers')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    mindone = args.tree.resolve() / 'mindone'
    harness_c = Path(__file__).with_name('connsys-parser-fuzz') / 'harness.c'

    for rel in REMOVED_FILES:
        if (mindone / rel).exists():
            fail(f'dead Connsys source still present: {rel}')

    psm_h = (mindone / 'modules/wmt_drv/common_main/core/include/psm_core.h').read_text()
    stp_h = (mindone / 'modules/wmt_drv/common_main/core/include/stp_core.h').read_text()
    if 'CFG_PSM_CORE_FIFO_SPIN_LOCK 0' not in psm_h or 'CFG_PSM_CORE_FIFO_SPIN_LOCK 1' in psm_h:
        fail('CFG_PSM_CORE_FIFO_SPIN_LOCK must stay unconditionally pinned to 0')
    if 'CFG_STP_CORE_CTX_SPIN_LOCK 0' not in stp_h or 'CFG_STP_CORE_CTX_SPIN_LOCK 1' in stp_h:
        fail('CFG_STP_CORE_CTX_SPIN_LOCK must stay unconditionally pinned to 0')

    wmt_dev = (mindone / 'modules/wmt_drv/common_main/linux/wmt_dev.c').read_text()
    if "wMtPatchInfo.patchName[sizeof(wMtPatchInfo.patchName) - 1] = '\\0';" not in wmt_dev:
        fail('missing patchName NUL termination in WMT_IOCTL_SET_PATCH_INFO')
    if "wmtRomPatchInfo.patchName[sizeof(wmtRomPatchInfo.patchName) - 1] = '\\0';" not in wmt_dev:
        fail('missing patchName NUL termination in WMT_IOCTL_SET_ROM_PATCH_INFO')

    priv_cmd = (mindone / 'modules/wlan_drv_gen4m_6789/os/linux/gl_priv_cmd.c').read_text()
    ie_parse = (mindone / 'modules/wlan_drv_gen4m_6789/os/linux/gl_ie_parse.c').read_text()

    wmt_fn = extract_function(wmt_dev, r'^static INT32 wmt_dev_parse_dynamic_dump\(', 'wmt_dev_parse_dynamic_dump')
    bounds_fn = extract_function(priv_cmd, r'^static int mindone_validate_priv_cmd_bounds\(', 'mindone_validate_priv_cmd_bounds')
    wpa_fn = extract_function(ie_parse, r'^u_int8_t\nwextSrchDesiredWPAIE\(', 'wextSrchDesiredWPAIE')
    hs20_fn = extract_function(ie_parse, r'^u_int8_t\nwextSrchDesiredHS20IE\(', 'wextSrchDesiredHS20IE')
    wps_fn = extract_function(ie_parse, r'^u_int8_t\nwextSrchDesiredWPSIE\(', 'wextSrchDesiredWPSIE')

    with tempfile.TemporaryDirectory(prefix='connsys-fuzz-') as tmp:
        tmpdir = Path(tmp)
        clean_inc = '\n\n'.join((wmt_fn, bounds_fn, wpa_fn, hs20_fn, wps_fn)) + '\n'
        compile_and_run(tmpdir, harness_c, 'clean', clean_inc, expect_pass=True)

        m_wmt = wmt_fn.replace('if (k >= sizeof(Buffer[0]) - 1)\n\t\t\t\treturn -EINVAL;', 'if (k > sizeof(Buffer[0])) return -EINVAL;')
        assert m_wmt != wmt_fn
        compile_and_run(tmpdir, harness_c, 'mut_wmt_oob', '\n\n'.join((m_wmt, bounds_fn, wpa_fn, hs20_fn, wps_fn)) + '\n', expect_pass=False)

        m_max = bounds_fn.replace('total_len > MINDONE_PRIV_CMD_MAX_LEN', '0')
        assert m_max != bounds_fn
        compile_and_run(tmpdir, harness_c, 'mut_priv_max', '\n\n'.join((wmt_fn, m_max, wpa_fn, hs20_fn, wps_fn)) + '\n', expect_pass=False)

        m_used = bounds_fn.replace('used_len > total_len', '0')
        assert m_used != bounds_fn
        compile_and_run(tmpdir, harness_c, 'mut_priv_used', '\n\n'.join((wmt_fn, m_used, wpa_fn, hs20_fn, wps_fn)) + '\n', expect_pass=False)

        m_ie = wpa_fn.replace('if (ie_len > rem)\n\t\t\treturn FALSE;', 'if (0) return FALSE;')
        assert m_ie != wpa_fn
        compile_and_run(tmpdir, harness_c, 'mut_ie_trunc', '\n\n'.join((wmt_fn, bounds_fn, m_ie, hs20_fn, wps_fn)) + '\n', expect_pass=False)

    print(f'{CHECK}: PASS (100000 fuzz runs clean under ASan+UBSan, 4 mutants killed, 10 dead files absent, spinlocks pinned)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

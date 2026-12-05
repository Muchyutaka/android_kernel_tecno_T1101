#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
FIXTURE = Path(__file__).resolve().parent / 'dsi-panel-select'
HEADER = ROOT / 'modules/include/mindone/dsi-panel-select.h'
DTSO = ROOT / 'dts/mindone-overlay.dtso'
CALLERS = (
    ROOT / 'modules/mediatek_drm_v2/mtk_dsi.c',
    ROOT / 'modules/panel_sd5302h_fhd1240_dsi_vdo_amoled_ocp2133_61/panel-sd5302h-fhd1240-dsi-vdo-amoled-ocp2133.c',
    ROOT / 'modules/panel_ch13721c_fhd_dsi_vdo_amoled_ocp2133/panel_ch13721c_fhd_dsi_vdo_amoled_ocp2133.c',
)


def check_dtso():
    text = DTSO.read_text(encoding='utf-8')
    m = re.search(r'&dsi0\s*\{.*?\n\};', text, re.S)
    assert m, '&dsi0 block missing in mindone-overlay.dtso'
    block = m.group(0)
    assert 'panel1@0' in block and '"ch13726a,boe,mipi4,hdp,vdo"' in block, 'panel1@0 ch13726a missing'
    assert 'panel2@0' in block and '"ch13721c,dsi,vdo,amoled"' in block, 'panel2@0 ch13721c missing'
    assert 'panel3@0' in block and '"sd5302h,dsi,vdo,amoled"' in block, 'panel3@0 sd5302h missing'
    assert 'remote-endpoint = <&panel_in3>;' in block, 'dsi_out default must point to panel_in3'

    with tempfile.TemporaryDirectory(prefix='dsi-dtso-') as td:
        dtb = Path(td) / 'mindone-overlay.dtbo'
        subprocess.run(['dtc', '-@', '-I', 'dts', '-O', 'dtb', '-o', str(dtb), str(DTSO)], check=True, capture_output=True)
        decompiled = subprocess.check_output(['dtc', '-I', 'dtb', '-O', 'dts', str(dtb)], stderr=subprocess.DEVNULL).decode()
        assert 'panel3@0' in decompiled and 'sd5302h,dsi,vdo,amoled' in decompiled


def check_callers():
    for path in CALLERS:
        src = path.read_text(encoding='utf-8')
        assert '#include <mindone/dsi-panel-select.h>' in src, f'missing header include in {path}'
        assert 'mindone_dsi_get_active_panel(' in src, f'missing helper call in {path}'


def check_c_harness():
    with tempfile.TemporaryDirectory(prefix='dsi-panel-select-') as td:
        exe = Path(td) / 'harness'
        subprocess.run(
            ['clang', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
             f'-I{FIXTURE / "include"}', f'-I{ROOT / "modules/include"}',
             str(FIXTURE / 'cases.c'), '-o', str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)


def main():
    assert HEADER.is_file(), f'missing {HEADER}'
    check_dtso()
    check_callers()
    check_c_harness()
    print('PASS dsi-panel-select-check: DTBO V14 layout + 3 callers + 9 C/ASan/UBSan cases')


if __name__ == '__main__':
    sys.exit(main())

# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

CHECK = 'wifi-rssi-monitor-event'
VENDOR_SRC = 'mindone/modules/wlan_drv_gen4m_6789/os/linux/gl_vendor.c'
VENDOR_HDR = 'mindone/modules/wlan_drv_gen4m_6789/os/linux/include/gl_vendor.h'
INIT_SRC = 'mindone/modules/wlan_drv_gen4m_6789/os/linux/gl_init.c'
EVT_SRC = 'mindone/modules/wlan_drv_gen4m_6789/nic/nic_cmd_event.c'
FLAGS = ['cc', '-std=gnu11', '-O2', '-g', '-Wall', '-Wextra', '-Werror',
         '-Wno-unused-function', '-Wno-unused-parameter', '-Wno-unused-variable',
         '-Wno-unused-but-set-variable', '-Wno-sign-compare',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all']


def fail(msg):
    raise SystemExit(f'{CHECK}: {msg}')


def extract(source, pattern):
    matches = list(re.finditer(pattern, source, re.S | re.M))
    if len(matches) != 1:
        fail(f'expected 1 match for {pattern}, got {len(matches)}')
    return matches[0].group(0)


def compile_and_run(work, name, code):
    c_path = work / f'{name}.c'
    bin_path = work / name
    c_path.write_text(code)
    res = subprocess.run(FLAGS + [str(c_path), '-o', str(bin_path)],
                         capture_output=True, text=True, timeout=120)
    if res.returncode:
        fail(f'{name} failed to compile:\n{res.stdout}{res.stderr}')
    return subprocess.run([str(bin_path)], capture_output=True, text=True, timeout=120)


def main():
    parser = argparse.ArgumentParser(
        description='ASan/UBSan check for WIFI_EVENT_RSSI_MONITOR raw vendor payload ABI')
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    here = Path(__file__).resolve().parent / CHECK
    prelude = (here / 'prelude.c').read_text()
    cases = (here / 'cases.c').read_text()
    hdr = (tree / VENDOR_HDR).read_text()
    vendor = (tree / VENDOR_SRC).read_text()
    init = (tree / INIT_SRC).read_text()
    evt = (tree / EVT_SRC).read_text()

    if not re.search(
        r'struct PARAM_RSSI_MONITOR_EVENT\s*\{\s*'
        r'uint8_t\s+version;\s*'
        r'int8_t\s+rssi;\s*'
        r'uint8_t\s+BSSID\[PARAM_MAC_ADDR_LEN\];\s*\};',
        hdr, re.S,
    ):
        fail('struct PARAM_RSSI_MONITOR_EVENT layout drifted in gl_vendor.h')

    if not re.search(
        r'\.vendor_id\s*=\s*GOOGLE_OUI,\s*\.subcmd\s*=\s*WIFI_EVENT_RSSI_MONITOR',
        init, re.S,
    ):
        fail('missing WIFI_EVENT_RSSI_MONITOR entry in mtk_wlan_vendor_events')

    vendor_fn = extract(
        vendor,
        r'^int mtk_cfg80211_vendor_event_rssi_beyond_range\([^\n]*(?:\n.*?)*?^\}',
    )
    nic_fn = extract(
        evt,
        r'^void nicEventRssiMonitor\([^\n]*(?:\n.*?)*?^\}',
    )
    combined = vendor_fn + '\n' + nic_fn

    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as tmp:
        work = Path(tmp)
        res = compile_and_run(work, 'candidate', prelude + '\n' + combined + '\n' + cases)
        if res.returncode:
            fail(f'candidate failed:\n{res.stdout}{res.stderr}')
        print(res.stdout.rstrip())

        mutants = (
            ('nested-nla-put',
             'nla_put_nohdr(skb,\n\t\t\t\t   sizeof(struct PARAM_RSSI_MONITOR_EVENT),\n\t\t\t\t   &rRSSIEvt)',
             'nla_put(skb, WIFI_EVENT_RSSI_MONITOR,\n\t\t\t\t   sizeof(struct PARAM_RSSI_MONITOR_EVENT),\n\t\t\t\t   &rRSSIEvt)'),
            ('wrong-version', 'rRSSIEvt.version = 1;', 'rRSSIEvt.version = 2;'),
            ('drop-low-clamp', 'else if (rssi < -120)', 'else if (0)'),
            ('drop-short-event-guard',
             'if (prEvent->u2PacketLength <\n\t    offsetof(struct WIFI_EVENT, aucBuffer) + sizeof(int32_t))\n\t\treturn;',
             'if (0)\n\t\treturn;'),
        )
        for name, before, after in mutants:
            if combined.count(before) != 1:
                fail(f'mutant {name} target count={combined.count(before)}')
            mres = compile_and_run(
                work, name, prelude + '\n' + combined.replace(before, after, 1) + '\n' + cases)
            if mres.returncode == 0:
                fail(f'mutant {name} survived')
            print(f'PASS mutant-killed {name}')
    print(f'{CHECK}: PASS (12 rssi cases, 16 short-event bounds, {len(mutants)} mutants)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

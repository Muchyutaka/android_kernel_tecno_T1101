# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile

CHECK = 'wlan-suspend-action-filter'
MODULE = 'mindone/modules/wlan_drv_gen4m_6789'
OID_SRC = MODULE + '/common/wlan_oid.c'
OID_HDR = MODULE + '/include/wlan_oid.h'
CMD_HDR = MODULE + '/include/nic_cmd_event.h'
DEF_HDR = MODULE + '/include/nic/wlan_def.h'
CFG_HDR = MODULE + '/include/config.h'
INIT_SRC = MODULE + '/os/linux/gl_init.c'
NIC_SRC = MODULE + '/nic/nic.c'
P2P_SRC = MODULE + '/mgmt/p2p_func.c'
FLAGS = ['cc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
         '-Wno-unused-function', '-Wno-unused-parameter', '-Wno-unused-variable',
         '-Wno-unused-but-set-variable', '-Wno-sign-compare',
         '-fno-omit-frame-pointer', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all']
FILTER_BITS = ('DIRECTED', 'MULTICAST', 'ALL_MULTICAST', 'BROADCAST', 'PROMISCUOUS',
               'ALL_LOCAL', 'P2P_MASK', 'PROBE_REQ', 'ACTION_FRAME', 'AUTH', 'ASSOC_REQ')
EXPECTED_BITS = {'DIRECTED': 0x1, 'MULTICAST': 0x2, 'ALL_MULTICAST': 0x4,
                 'BROADCAST': 0x8, 'PROMISCUOUS': 0x20, 'ALL_LOCAL': 0x80,
                 'P2P_MASK': 0xF0000000, 'PROBE_REQ': 0x80000000,
                 'ACTION_FRAME': 0x40000000, 'AUTH': 0x20000000,
                 'ASSOC_REQ': 0x10000000}


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


def one(source, pattern):
    matches = list(re.finditer(pattern, source, re.S | re.M))
    if len(matches) != 1:
        fail(f'expected 1 match for {pattern!r}, got {len(matches)}')
    return matches[0].group(0)


def define(source, name):
    found = re.search(r'^#define\s+' + re.escape(name) + r'\s+(\S+)', source, re.M)
    if not found:
        fail(f'missing #define {name}')
    return found[1]


def joined_defines(source, name):
    bodies = []
    lines = source.split('\n')
    for index, line in enumerate(lines):
        if not re.match(r'#define\s+' + re.escape(name) + r'\s', line):
            continue
        body = re.sub(r'^#define\s+' + re.escape(name) + r'\s+', '', line)
        cursor = index
        while body.endswith('\\'):
            cursor += 1
            body = body[:-1] + lines[cursor]
        bodies.append(' '.join(body.split()))
    return bodies


def abi(tree):
    oid = (tree / OID_HDR).read_text()
    cmd = (tree / CMD_HDR).read_text()
    wlan_def = (tree / DEF_HDR).read_text()
    config = (tree / CFG_HDR).read_text()
    lines = []
    for name in FILTER_BITS:
        value = int(define(oid, 'PARAM_PACKET_FILTER_' + name), 0)
        if value != EXPECTED_BITS[name]:
            fail(f'PARAM_PACKET_FILTER_{name} is {value:#x}, expected '
                 f'{EXPECTED_BITS[name]:#x}')
        lines.append(f'#define PARAM_PACKET_FILTER_{name} {value:#010x}')
    supported = joined_defines(oid, 'PARAM_PACKET_FILTER_SUPPORTED')
    if not supported:
        fail('missing #define PARAM_PACKET_FILTER_SUPPORTED')
    for body in supported:
        names = set(re.findall(r'PARAM_PACKET_FILTER_(\w+)', body))
        if names != {'DIRECTED', 'MULTICAST', 'BROADCAST', 'ALL_MULTICAST'}:
            fail(f'PARAM_PACKET_FILTER_SUPPORTED carries {sorted(names)}')
    lines.append('#define PARAM_PACKET_FILTER_SUPPORTED ' + supported[0])
    for name, expected in (('MAX_BSSID_NUM', 4), ('HW_BSSID_NUM', 4),
                           ('CFG_ENABLE_WIFI_DIRECT_CFG_80211', 1),
                           ('CFG_SUPPORT_DROP_ALL_MC_PACKET', 0)):
        value = int(define(config, name), 0)
        if value != expected:
            fail(f'{name} is {value}, expected {expected}')
        lines.append(f'#define {name} {value}')
    lines.append(one(wlan_def, r'^enum ENUM_NETWORK_TYPE \{.*?^\};'))
    lines.append(one(cmd, r'^struct CMD_RX_PACKET_FILTER \{.*?^\};'))
    return '\n'.join(lines) + '\n'


def build(work, name, abi_text, source):
    (work / 'abi.h').write_text(abi_text)
    path = work / (name + '.c')
    binary = work / name
    path.write_text(source)
    result = subprocess.run(FLAGS + [str(path), '-o', str(binary)],
                            capture_output=True, text=True, timeout=180)
    if result.returncode:
        fail(f'{name} failed to compile:\n{result.stdout}{result.stderr}')
    return binary


def main():
    parser = argparse.ArgumentParser(
        description='ASan/UBSan check for the suspend-time Action frame RX filter mask')
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    here = Path(__file__).resolve().parent / CHECK
    prelude = (here / 'prelude.c').read_text()
    cases = (here / 'cases.c').read_text()
    oid = (tree / OID_SRC).read_text()
    oid_hdr = (tree / OID_HDR).read_text()
    init = (tree / INIT_SRC).read_text()
    nic = (tree / NIC_SRC).read_text()
    p2p = (tree / P2P_SRC).read_text()

    proto_block = one(
        oid_hdr,
        r'^#if CFG_ENABLE_WIFI_DIRECT_CFG_80211\n(?:(?!^#endif\b).)*?wlanRefreshSuspendPacketFilter(?:(?!^#endif\b).)*?^#endif')
    if not re.search(r'^\s*struct\s+BSS_INFO\s*;', proto_block, re.M):
        fail('wlan_oid.h missing file-scope forward declaration for struct BSS_INFO')

    suspend = one(init, r'^void wlanSetSuspendMode\(struct GLUE_INFO \*prGlueInfo,.*?^\}')
    if not re.search(r'u4PacketFilter\s*=\s*\n?\s*prGlueInfo->prAdapter->u4OsPacketFilter\s*&\s*\n?\s*\(~PARAM_PACKET_FILTER_P2P_MASK\);',
                     suspend):
        fail('wlanSetSuspendMode no longer strips PARAM_PACKET_FILTER_P2P_MASK')
    if 'wlanoidSetCurrentPacketFilter' not in suspend:
        fail('wlanSetSuspendMode no longer pushes the packet filter')
    for name, source, pattern in (
            ('p2pFuncMgmtFrameRegister', p2p, r'wlanoidSetPacketFilter\('),
            ('p2pFuncUpdateMgmtFrameRegister', p2p, r'wlanoidSetPacketFilter\('),
            ('nicActivateNetworkEx', nic, r'wlanRefreshSuspendPacketFilter\(prAdapter,\s*prBssInfo\)'),
            ('nicDeactivateNetworkEx', nic, r'wlanRefreshSuspendPacketFilter\(prAdapter,\s*prBssInfo\)')):
        body = one(source, r'^(?:void|static void|uint32_t)\s+' + name + r'\(.*?^\}')
        if not re.search(pattern, body):
            fail(f'{name} missing expected filter hook')
    if re.search(r'CMD_ID_SET_RX_FILTER', oid.replace(
            one(oid, r'^uint32_t wlanoidSetPacketFilter\(struct ADAPTER \*prAdapter,.*?^\}'), '')):
        fail('CMD_ID_SET_RX_FILTER is emitted outside wlanoidSetPacketFilter')

    mask = one(oid, r'^uint32_t wlanSuspendMgmtFilterMask\(struct ADAPTER \*prAdapter\)\n\{.*?^\}')
    setter = one(oid, r'^uint32_t wlanoidSetPacketFilter\(struct ADAPTER \*prAdapter,.*?^\}')
    refresh = one(oid, r'^void wlanRefreshSuspendPacketFilter\(struct ADAPTER \*prAdapter,.*?^\}')
    current = one(oid, r'^uint32_t\nwlanoidSetCurrentPacketFilter\(IN struct ADAPTER \*prAdapter,.*?^\}')
    p2p_update = one(p2p, r'^void p2pFuncUpdateMgmtFrameRegister\(IN struct ADAPTER \*prAdapter,.*?^\}')
    extracted = mask + '\n' + setter + '\n' + refresh + '\n' + current + '\n' + p2p_update + '\n'
    abi_text = abi(tree)

    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as temporary:
        work = Path(temporary)
        proto_path = work / 'proto_check.c'
        proto_path.write_text(
            '#include <stdint.h>\n'
            '#define CFG_ENABLE_WIFI_DIRECT_CFG_80211 1\n'
            'struct ADAPTER;\n'
            + proto_block + '\n'
            'struct BSS_INFO { int dummy; };\n'
            'void proto_check_call(struct ADAPTER *a, struct BSS_INFO *b) {\n'
            '    wlanRefreshSuspendPacketFilter(a, b);\n'
            '}\n'
        )
        proto_res = subprocess.run(
            ['cc', '-std=gnu11', '-c', '-Wall', '-Wextra', '-Werror',
             '-Werror=visibility', str(proto_path), '-o', str(work / 'proto_check.o')],
            capture_output=True, text=True, timeout=60)
        if proto_res.returncode:
            fail(f'wlan_oid.h prototype visibility check failed:\n{proto_res.stdout}{proto_res.stderr}')

        binary = build(work, 'candidate', abi_text, prelude + '\n' + extracted + cases)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600)
        if result.returncode:
            fail(f'candidate failed:\n{result.stdout}{result.stderr}')
        print(result.stdout.rstrip())

        mutants = (
            ('no-suspend-mask',
             '\tprSetRxPacketFilter->u4RxPacketFilter &=\n\t\t~wlanSuspendMgmtFilterMask(prAdapter);\n', ''),
            ('always-mask',
             '\tif (!prAdapter || !prAdapter->prGlueInfo ||\n'
             '\t    !prAdapter->prGlueInfo->fgIsInSuspendMode)\n\t\treturn 0;',
             '\tif (!prAdapter || !prAdapter->prGlueInfo)\n\t\treturn 0;'),
            ('drop-role-gate',
             '\t\tif (prBssInfo && prBssInfo->fgIsInUse &&\n'
             '\t\t    !IS_BSS_AIS(prBssInfo) && prBssInfo->fgIsNetActive)\n\t\t\treturn 0;',
             '\t\tif (0)\n\t\t\treturn 0;'),
            ('role-gate-in-use-only',
             'if (prBssInfo && prBssInfo->fgIsInUse &&\n\t\t    !IS_BSS_AIS(prBssInfo) && prBssInfo->fgIsNetActive)',
             'if (prBssInfo && prBssInfo->fgIsInUse &&\n\t\t    !IS_BSS_AIS(prBssInfo))'),
            ('role-gate-active-only',
             'if (prBssInfo && prBssInfo->fgIsInUse &&\n\t\t    !IS_BSS_AIS(prBssInfo) && prBssInfo->fgIsNetActive)',
             'if (prBssInfo && prBssInfo->fgIsNetActive &&\n\t\t    !IS_BSS_AIS(prBssInfo))'),
            ('drop-refresh-suspend-filter',
             '\twlanoidSetPacketFilter(prAdapter, &rSetRxPacketFilter, FALSE,\n'
             '\t\t\t       &prAdapter->u4OsPacketFilter,\n'
             '\t\t\t       sizeof(prAdapter->u4OsPacketFilter));',
             '\t(void)rSetRxPacketFilter;'),
            ('drop-p2p-update-suspend-push',
             '\t\tif (((prAdapter->u4OsPacketFilter\n'
             '\t\t\t& PARAM_PACKET_FILTER_P2P_MASK) ^ u4OsFilter) ||\n'
             '\t\t    (prAdapter->prGlueInfo &&\n'
             '\t\t     prAdapter->prGlueInfo->fgIsInSuspendMode)) {',
             '\t\tif ((prAdapter->u4OsPacketFilter\n'
             '\t\t\t& PARAM_PACKET_FILTER_P2P_MASK) ^ u4OsFilter) {'),
            ('drop-device-gate',
             '\t\tif (prBssInfo && prBssInfo->fgIsInUse &&\n'
             '\t\t    prBssInfo->fgIsNetActive)\n\t\t\treturn 0;',
             '\t\tif (0)\n\t\t\treturn 0;'),
            ('device-gate-in-use-only',
             'if (prBssInfo && prBssInfo->fgIsInUse &&\n\t\t    prBssInfo->fgIsNetActive)',
             'if (prBssInfo && prBssInfo->fgIsInUse)'),
            ('mask-whole-p2p-range',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME;',
             '\treturn PARAM_PACKET_FILTER_P2P_MASK;'),
            ('mask-unicast',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME;',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME |\n'
             '\t\tPARAM_PACKET_FILTER_DIRECTED;'),
            ('mask-broadcast',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME;',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME |\n'
             '\t\tPARAM_PACKET_FILTER_BROADCAST;'),
            ('mask-solicited-multicast',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME;',
             '\treturn PARAM_PACKET_FILTER_ACTION_FRAME |\n'
             '\t\tPARAM_PACKET_FILTER_MULTICAST;'),
            ('unbounded-role-loop',
             'for (ucBssIndex = 0; ucBssIndex < prAdapter->ucHwBssIdNum &&\n'
             '\t     ucBssIndex < ARRAY_SIZE(prAdapter->aprBssInfo); ucBssIndex++) {',
             'for (ucBssIndex = 0; ucBssIndex < prAdapter->ucHwBssIdNum;\n'
             '\t     ucBssIndex++) {'),
            ('unbounded-device-index',
             'if (prAdapter->ucP2PDevBssIdx < ARRAY_SIZE(prAdapter->aprBssInfo)) {',
             'if (1) {'),
            ('forget-registered-filter',
             '\t\tprAdapter->u4OsPacketFilter &= PARAM_PACKET_FILTER_P2P_MASK;',
             '\t\tprAdapter->u4OsPacketFilter &= ~PARAM_PACKET_FILTER_P2P_MASK;'),
        )
        for name, before, after in mutants:
            if extracted.count(before) != 1:
                fail(f'mutant {name} target count={extracted.count(before)}')
            binary = build(work, name, abi_text,
                           prelude + '\n' + extracted.replace(before, after, 1) + cases)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600)
            if result.returncode == 0:
                fail(f'mutant {name} survived')
            print(f'PASS mutant-killed {name}')

    for path in (OID_SRC, INIT_SRC):
        digest = hashlib.sha256((tree / path).read_bytes()).hexdigest()
        print(f'{digest} {path}')
    print(f'{CHECK}: PASS (20000 fuzz topologies, {len(mutants)} mutants)')
    print('LIMIT: host fault controls cannot prove MT6789 firmware honours the '
          'cleared ACTION_FRAME classify bit; an on-device suspend wakeup count '
          'remains required.')
    return 0


if __name__ == '__main__':
    sys.exit(main())

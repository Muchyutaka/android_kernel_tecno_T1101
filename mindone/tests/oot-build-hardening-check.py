# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import sys

CHECK = 'oot-build-hardening'

REQUIRED_GKI = (
    'CONFIG_CFI=y',
    'CONFIG_SLAB_FREELIST_RANDOM=y',
    'CONFIG_SLAB_FREELIST_HARDENED=y',
    'CONFIG_INIT_ON_ALLOC_DEFAULT_ON=y',
    'CONFIG_FORTIFY_SOURCE=y',
    'CONFIG_HARDENED_USERCOPY=y',
    'CONFIG_UBSAN=y',
    'CONFIG_UBSAN_TRAP=y',
    'CONFIG_KFENCE=y',
)

FORBIDDEN_FRAGMENT = (
    'CONFIG_CFI_PERMISSIVE=y',
    'CONFIG_NL80211_TESTMODE=y',
    'CONFIG_CFG80211_DEBUGFS=y',
    'CONFIG_CFG80211_KUNIT_TEST=y',
    'CONFIG_INIT_STACK_NONE=y',
)

FORBIDDEN_COPT_PATTERNS = (
    r'-fno-stack-protector',
    r'-U_FORTIFY_SOURCE',
    r'-D_FORTIFY_SOURCE=0',
    r'-fno-sanitize',
    r'-ftrivial-auto-var-init=uninitialized',
    r'UBSAN_SANITIZE\s*:?=\s*n',
    r'KASAN_SANITIZE\s*:?=\s*n',
    r'CFI_PERMISSIVE',
)

FORBIDDEN_DEFINES = (
    '"CONFIG_MTK_GPU_POWER_ON_OFF_TEST=1"',
    '"CONFIG_MT_GZ_TRUSTY_DEBUGFS=1"',
    '"GED_DEBUG_FS"',
    '"MALI_UNIT_TEST=1"',
    '"MALI_KERNEL_TEST_API=1"',
    '"BUILD_QA_DBG=1"',
    '"CFG_SUPPORT_DEBUG_FS=1"',
    '"CONFIG_TEST_MTK_TRUSTED_MEMORY=1"',
)


def fail(msg):
    raise SystemExit(f'{CHECK}: {msg}')


def main():
    parser = argparse.ArgumentParser(description='Verify GKI and OOT Kleaf hardening configuration')
    parser.add_argument('tree', type=Path)
    parser.add_argument('--ack-repo', type=Path, default=None)
    args = parser.parse_args()
    tree = args.tree.resolve()
    mindone = tree / 'mindone'
    ack_repo = args.ack_repo
    if ack_repo is None:
        ack_repo = tree if (tree / 'arch/arm64/configs/gki_defconfig').is_file() else tree.parent / 'ack-6.18'

    gki_cfg = (ack_repo / 'arch/arm64/configs/gki_defconfig').read_text()
    gki_lines = set(gki_cfg.splitlines())
    for opt in REQUIRED_GKI:
        if opt not in gki_lines:
            fail(f'missing required hardening option in gki_defconfig: {opt}')

    frag = (mindone / 'mindone.fragment').read_text()
    frag_lines = set(frag.splitlines())
    for opt in REQUIRED_GKI:
        sym = opt.split('=')[0]
        if f'# {sym} is not set' in frag_lines or f'{sym}=n' in frag_lines:
            fail(f'mindone.fragment disables {sym}')
    for bad in FORBIDDEN_FRAGMENT:
        if bad in frag_lines:
            fail(f'mindone.fragment enables forbidden option: {bad}')

    for rel in ('BUILD.bazel', 'modules/BUILD.bazel'):
        txt = (mindone / rel).read_text()
        for pat in FORBIDDEN_COPT_PATTERNS:
            if re.search(pat, txt):
                fail(f'{rel} contains forbidden hardening-disabling pattern: {pat}')
        for d in FORBIDDEN_DEFINES:
            if d in txt:
                fail(f'{rel} contains forbidden debug/test define: {d}')

    print(f'{CHECK}: PASS ({len(REQUIRED_GKI)} GKI protections intact, 0 weakened OOT flags/defines)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

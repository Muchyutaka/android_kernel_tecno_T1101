# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

CHECK = 'musb-host-defer-resume'
CORE = 'mindone/modules/musb_hdrc_recon/musb_core.c'
HOST = 'mindone/modules/musb_hdrc_recon/musb_host.c'
USB20_HOST = 'mindone/modules/musb_hdrc_recon/usb20_host.c'
HARNESS = Path(__file__).resolve().parent / CHECK
CASES = (
    'defer-wlan-wakeup',
    'usb-spm-wake-full-resume',
    'fail-open-missing-spm-or-irq',
    'fail-open-hw-and-usb-state',
    'fail-open-module-param-off',
    'bus-notify-scope',
    'asymmetric-role-flip-noirq',
)
FLAGS = ['cc', '-std=gnu11', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-parameter',
         '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-Wno-sign-compare', '-Wno-missing-field-initializers',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all']


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


def extract_unit(core):
    start = core.index('#define MT6789_SPM_WAKEUP_STA')
    end = core.index('static int musb_suspend(struct device *dev)')
    return '\n'.join([
        '#include "stubs.h"',
        core[start:end],
        '#include "cases.c"',
    ]) + '\n'


def build(directory, name, text):
    path = directory / (name + '.c')
    path.write_text(text)
    binary = directory / name
    res = subprocess.run(FLAGS + ['-I', str(HARNESS), str(path), '-o', str(binary)],
                         capture_output=True, text=True, timeout=300)
    if res.returncode:
        fail(f'{name} failed to compile:\n{res.stdout}{res.stderr}')
    return binary


def run(binary, case):
    return subprocess.run([str(binary), case], capture_output=True, text=True, timeout=300)


def main():
    parser = argparse.ArgumentParser(description='Verify MUSB deferred host resume, SPM wake checks, and PM domain scope')
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    core = (tree / CORE).read_text()
    host = (tree / HOST).read_text()
    usb20 = (tree / USB20_HOST).read_text()

    if '(power & MUSB_POWER_SUSPENDM) &&\n\t\t\t\t    (int_usb & MUSB_INTR_SUSPEND)' not in core:
        fail('musb_stage0_irq must gate spurious SUSPENDM on MUSB_INTR_SUSPEND')
    if 'pm_suspend_ignore_children(musb->controller, true);' not in core:
        fail('musb_init_controller must ignore children in parent runtime PM')
    if 'device_set_wakeup_enable(&rhdev->dev, 1);' not in host or 'musb_usb_pm_register(musb, rhdev);' not in host:
        fail('musb_h_start must enable root hub wakeup and register PM domain')
    if '(mtk_musb->port1_status & USB_PORT_STAT_CONNECTION)' not in usb20:
        fail('do_host_work must disconnect suspended connected host port')

    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as temporary:
        directory = Path(temporary)
        candidate = build(directory, 'candidate', extract_unit(core))
        for case in CASES:
            res = run(candidate, case)
            if res.returncode:
                fail(f'FAIL {case}:\n{res.stdout}{res.stderr}')
            print(res.stdout.rstrip())

        mutants = (
            ('drop-spm-wake-check', 'return ((bk_event | wake_sta) & MT6789_R12_USB_WAKE_MASK) != 0;', 'return false;'),
            ('drop-spm-irq-guard', 'if (wake_irq == 0 || wake_irq == (unsigned int)musb->spm_irq)', 'if (0)'),
            ('drop-intr-resume-guard', 'if (int_usb & (MUSB_INTR_RESUME | MUSB_INTR_DISCONNECT |', 'if (0 & (MUSB_INTR_RESUME | MUSB_INTR_DISCONNECT |'),
            ('drop-remote-wakeup-guard', 'if (!udev->do_remote_wakeup)', 'if (0)'),
            ('drop-intf-usage-guard', 'if (atomic_read(&intf->dev.power.usage_count) > max_usage)', 'if (0)'),
            ('drop-udev-usage-guard', 'if (atomic_read(&udev->dev.power.usage_count) > max_udev_usage)', 'if (0)'),
            ('drop-param-guard', 'else if (host_defer_resume &&\n\t\t\t\t   musb_can_defer_host_resume(musb, wake_irq)) {', 'else if (musb_can_defer_host_resume(musb, wake_irq)) {'),
            ('drop-bus-scope-guard', 'if (udev->bus != &musb_to_hcd(musb)->self)', 'if (0)'),
            ('drop-pm-host-suspended', 'if (musb->pm_host_suspended) {\n\t\tmusb->pm_host_suspended = false;', 'if (is_host_active(musb)) {'),
        )
        for name, before, after in mutants:
            assert core.count(before) == 1, name
            mc = core.replace(before, after, 1)
            mutant = build(directory, name, extract_unit(mc))
            if all(run(mutant, case).returncode == 0 for case in CASES):
                fail(f'mutant {name} survived')
            print(f'PASS mutant-killed {name}')
    print(f'{CHECK}: PASS ({len(CASES)} cases, {len(mutants)} mutants)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

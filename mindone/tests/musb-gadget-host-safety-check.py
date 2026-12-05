# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

CHECK = 'musb-gadget-host-safety'
GADGET = 'mindone/modules/musb_hdrc_recon/musb_gadget.c'
EP0 = 'mindone/modules/musb_hdrc_recon/musb_gadget_ep0.c'
QMU = 'mindone/modules/musb_hdrc_recon/mtk_qmu.c'
CORE = 'mindone/modules/musb_hdrc_recon/musb_core.c'
HOST = 'mindone/modules/musb_hdrc_recon/usb20_host.c'
HARNESS = Path(__file__).resolve().parent / CHECK
FLAGS = [
    'cc', '-std=gnu11', '-g', '-Wall', '-Wextra', '-Werror',
    '-Wno-unused-function', '-Wno-unused-parameter', '-Wno-unused-variable',
    '-Wno-unused-but-set-variable', '-Wno-sign-compare',
    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
]


def fail(msg):
    raise SystemExit(f'{CHECK}: {msg}')


def extract_unit(gadget, qmu):
    nuke_s = gadget.index('static void nuke(struct musb_ep *ep, const int status)')
    nuke_e = gadget.index('static inline int max_ep_writesize(')
    gf_s = gadget.index('static int musb_gadget_get_frame(struct usb_gadget *gadget)')
    gf_e = gadget.index('static int musb_gadget_wakeup(struct usb_gadget *gadget)')
    pu_s = gadget.index('static void musb_pullup(struct musb *musb, int is_on, bool usb_in)')
    pu_e = gadget.index('#ifdef NEVER', pu_s)
    gpu_s = gadget.index('static int musb_gadget_pullup(struct usb_gadget *gadget, int is_on)')
    gpu_e = gadget.index('static int musb_gadget_start\n', gpu_s)
    gs_s = gadget.index('static int musb_gadget_start\n\t\t\t(struct usb_gadget *g,')
    gs_e = gadget.index('void musb_g_resume(struct musb *musb)', gs_s)
    q_s = qmu.index('void mtk_qmu_stop(u8 ep_num, u8 isRx)')
    q_e = qmu.index('EXPORT_SYMBOL(mtk_qmu_stop);', q_s)
    return '\n'.join([
        '#include "stubs.h"',
        gadget[nuke_s:nuke_e],
        gadget[gf_s:gf_e],
        gadget[pu_s:pu_e],
        gadget[gpu_s:gpu_e],
        gadget[gs_s:gs_e],
        qmu[q_s:q_e],
        '#include "cases.c"',
    ]) + '\n'


def build_and_run(directory, name, src):
    cpath = directory / f'{name}.c'
    binpath = directory / name
    cpath.write_text(src)
    res = subprocess.run(
        FLAGS + ['-I', str(HARNESS), str(cpath), '-o', str(binpath)],
        capture_output=True, text=True, timeout=120,
    )
    if res.returncode:
        fail(f'{name} compile failed:\n{res.stdout}{res.stderr}')
    return subprocess.run([str(binpath)], capture_output=True, text=True, timeout=60)


def main():
    parser = argparse.ArgumentParser(
        description='Verify MUSB gadget stop/start/pullup does not disrupt active host mode or unclocked MMIO'
    )
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    gadget = (tree / GADGET).read_text()
    ep0 = (tree / EP0).read_text()
    qmu = (tree / QMU).read_text()
    core = (tree / CORE).read_text()
    host = (tree / HOST).read_text()

    if 'if (!musb->is_host && musb->softconnect)' not in core:
        fail('musb_core.c musb_start missing !musb->is_host guard before MUSB_POWER_SOFTCONN')
    if 'if (unlikely(!musb->power || is_host_active(musb)))' not in ep0:
        fail('musb_gadget_ep0.c missing post-forward_to_driver power/host guard')
    if 'if (!musb->is_active || is_host_active(musb) || !musb->power)' not in ep0:
        fail('musb_gadget_ep0.c musb_g_ep0_queue missing host/power guard')
    if 'spin_lock_irqsave(&mtk_musb->lock, flags);\n\t\tMUSB_HST_MODE(mtk_musb);' not in host:
        fail('usb20_host.c missing musb->lock around MUSB_HST_MODE')

    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as td:
        d = Path(td)
        res = build_and_run(d, 'candidate', extract_unit(gadget, qmu))
        if res.returncode:
            fail(f'candidate failed:\n{res.stdout}{res.stderr}')
        print(res.stdout.rstrip())

        mutants = (
            ('drop-stop-activity-host-guard', 'gadget',
             'if (!is_host_active(musb)) {\n\t\tif (musb->power) {\n\t\t\tmusb->g.speed = USB_SPEED_UNKNOWN;\n\t\t\tmusb_stop(musb);',
             'if (1) {\n\t\tif (musb->power) {\n\t\t\tmusb->g.speed = USB_SPEED_UNKNOWN;\n\t\t\tmusb_stop(musb);'),
            ('drop-nuke-power-guard', 'gadget',
             'if (musb->power && !is_host_active(musb)) {\n#if IS_ENABLED(CONFIG_MTK_MUSB_QMU_SUPPORT)',
             'if (1) {\n#if IS_ENABLED(CONFIG_MTK_MUSB_QMU_SUPPORT)'),
            ('drop-pullup-host-guard', 'gadget',
             'if (!is_host_active(musb) && musb->power) {',
             'if (musb->power) {'),
            ('drop-qmu-stop-power-guard', 'qmu',
             'if (!mtk_musb || !mtk_musb->power || ep_num == 0 || ep_num > MAX_QMU_EP)',
             'if (0 && (!mtk_musb || !mtk_musb->power || ep_num == 0 || ep_num > MAX_QMU_EP))'),
        )
        for name, target, before, after in mutants:
            mg, mq = gadget, qmu
            if target == 'gadget':
                assert mg.count(before) == 1, name
                mg = mg.replace(before, after, 1)
            else:
                assert mq.count(before) == 1, name
                mq = mq.replace(before, after, 1)
            mres = build_and_run(d, name, extract_unit(mg, mq))
            if mres.returncode == 0:
                fail(f'mutant {name} survived!')
            print(f'PASS mutant-killed {name}')


if __name__ == '__main__':
    sys.exit(main())

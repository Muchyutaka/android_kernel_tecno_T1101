# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import sys

CHECK = 'venc-gop-size'
ENC = 'mindone/modules/mtk_vcodec_enc_v2/mtk-vcodec-enc.c'
VCU = 'mindone/modules/mtk_vcodec_enc_v2/venc/venc_vcu_if.c'
COMMON = 'mindone/modules/mtk_vcodec_enc_v2/venc/venc_common_if.c'


def fail(msg):
    raise SystemExit(f'{CHECK}: {msg}')


def main():
    parser = argparse.ArgumentParser(
        description='Verify mtk_vcodec_enc_v2 does not leak default GOP_SIZE=0 onto frame 0 or send 0 as ALL-INTRA'
    )
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    enc = (tree / ENC).read_text()
    vcu = (tree / VCU).read_text()
    common = (tree / COMMON).read_text()

    m_setup = re.search(
        r'v4l2_ctrl_handler_setup\(&ctx->ctrl_hdl\);\s*ctx->param_change\s*=\s*MTK_ENCODE_PARAM_NONE;',
        enc,
    )
    if not m_setup:
        fail('mtk_vcodec_enc_ctrls_setup must clear ctx->param_change after v4l2_ctrl_handler_setup')

    m_bq = re.search(
        r'static void vb2ops_venc_buf_queue\(struct vb2_buffer \*vb\)(.*?)v4l2_m2m_buf_queue_check',
        enc,
        re.S,
    )
    if not m_bq:
        fail('vb2ops_venc_buf_queue not found')
    bq_body = m_bq.group(1)
    for req in (
        'vb2_start_streaming_called(&ctx->m2m_ctx->out_q_ctx.q)',
        'vb2_start_streaming_called(&ctx->m2m_ctx->cap_q_ctx.q)',
        'mtk_buf->param_change = MTK_ENCODE_PARAM_NONE;',
    ):
        if req not in bq_body:
            fail(f'vb2ops_venc_buf_queue missing {req!r}')

    m_gop = re.search(
        r'case VENC_SET_PARAM_GOP_SIZE:(.*?)break;',
        vcu,
        re.S,
    )
    if not m_gop:
        fail('VENC_SET_PARAM_GOP_SIZE case not found in venc_vcu_if.c')
    if 'enc_param->gop_size ? enc_param->gop_size : ~0U' not in m_gop.group(1):
        fail('VENC_SET_PARAM_GOP_SIZE must translate 0 to ~0U for VCU infinite GOP')

    if 'vsi->config.gop_size = enc_prm->gop_size;' not in common:
        fail('VENC_SET_PARAM_ENC in venc_common_if.c must preserve raw enc_prm->gop_size (0 = infinite GOP)')

    print(f'{CHECK}: PASS (ctrl_handler_setup clears param_change, buf_queue gated on both queues streaming, VCU GOP_SIZE 0->~0U)')


if __name__ == '__main__':
    sys.exit(main())

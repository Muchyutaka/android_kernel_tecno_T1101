# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

CHECK = 'dsi-vfp-timing'
SOURCES = {
    'panel': 'mindone/modules/panel_sd5302h_fhd1240_dsi_vdo_amoled_ocp2133_61/'
             'panel-sd5302h-fhd1240-dsi-vdo-amoled-ocp2133.c',
    'platform': 'mindone/modules/mediatek_drm_v2/platform/mtk_drm_6789.c',
    'dsi': 'mindone/modules/mediatek_drm_v2/mtk_dsi.c',
    'lowpower': 'mindone/modules/mediatek_drm_v2/mtk_drm_lowpower.c',
    'crtc': 'mindone/modules/mediatek_drm_v2/mtk_drm_crtc.c',
    'dtsi': 'mindone/dts/mt6789-display.dtsi',
}
ACTIVE_FPS = 96
IDLE_FPS = 60
DEFINES = ('HFP', 'HSA', 'HBP', 'VFP', 'VSA', 'VBP', 'HAC', 'VAC', 'PCLK_KHZ', 'VFP_60HZ',
           'PHYSICAL_WIDTH_UM', 'PHYSICAL_HEIGHT_UM')
MODE_FIELDS = ('clock', 'hdisplay', 'hsync_start', 'hsync_end', 'htotal',
               'vdisplay', 'vsync_start', 'vsync_end', 'vtotal')
EXT_FIELDS = ('pll_clk', 'data_rate', 'vfp_low_power', 'wait_sof_before_dec_vfp',
              'lfr_enable', 'lfr_minimum_fps', 'vdo_per_frame_lp_enable')
ANCHORS = (
    ('dsi', 'case DSI_VFP_IDLE_MODE:', 'the idle-mode porch command arm'),
    ('dsi', 'if (panel_ext && panel_ext->params && panel_ext->params->vfp_low_power) '
            'vfp_low_power = panel_ext->params->vfp_low_power;',
     'the panel-driven idle porch value'),
    ('dsi', 'mtk_dsi_porch_setting(comp, handle, DSI_VFP, vfp_lp_dyn);',
     'the idle VFP write'),
    ('dsi', 'case DSI_VFP_DEFAULT_MODE:', 'the leave-idle porch command arm'),
    ('dsi', 'if (panel_ext && panel_ext->params && panel_ext->params->wait_sof_before_dec_vfp) { '
            'cmdq_pkt_clear_event(handle, crtc->gce_obj.event[EVENT_DSI_SOF]); '
            'cmdq_pkt_wait_no_clear(handle, crtc->gce_obj.event[EVENT_DSI_SOF]); }',
     'the SOF barrier that guards shortening the porch'),
    ('dsi', 'mtk_dsi_porch_setting(comp, handle, DSI_VFP, mod_vfront_porch);',
     'the leave-idle VFP restore'),
    ('dsi', 'if (dsi->driver_data->max_vfp && value > dsi->driver_data->max_vfp) { '
            'DDPINFO("VFP overflow: %u, set to 4094\\n", value); value = 0xffe; }',
     'the DSI_VFP_NL clamp'),
    ('dsi', 'if (dsi->ext && dsi->ext->params->lfr_enable == 0) return -1;',
     'the LFR opt-in gate'),
    ('lowpower', 'mtk_ddp_comp_io_cmd(comp, handle, DSI_VFP_IDLE_MODE, NULL);',
     'the video-mode idle entry'),
    ('lowpower', 'mtk_ddp_comp_io_cmd(comp, handle, DSI_VFP_DEFAULT_MODE, NULL);',
     'the video-mode idle exit'),
    ('crtc', 'if (params->dyn_fps.switch_en == 1 && params->dyn_fps.vact_timing_fps != 0) '
             'gs_ctx[idx].vrefresh = params->dyn_fps.vact_timing_fps;',
     'the golden-setting vact pin'),
)
FORBIDDEN = (
    ('lowpower', 'mtk_dsi_enter_ulps',
     'ULPS must stay out of the idle manager; it is reached only through the command-mode path'),
    ('lowpower', 'MTK_DRM_OPT_IDLEMGR_ENTER_ULPS',
     'the ULPS helper option is dead in this driver drop and must not gain a user without review'),
)
HELPERS = {
    'MTK_DRM_OPT_IDLE_MGR': 1,
    'MTK_DRM_OPT_IDLEMGR_BY_REPAINT': 1,
    'MTK_DRM_OPT_IDLEMGR_DISABLE_ROUTINE_IRQ': 1,
    'MTK_DRM_OPT_LFR': 1,
    'MTK_DRM_OPT_SODI_SUPPORT': 0,
    'MTK_DRM_OPT_IDLEMGR_SWTCH_DECOUPLE': 0,
    'MTK_DRM_OPT_IDLEMGR_ENTER_ULPS': 0,
    'MTK_DRM_OPT_IDLEMGR_KEEP_LP11': 0,
    'MTK_DRM_OPT_DYNAMIC_RDMA_GOLDEN_SETTING': 0,
}
SOF_EVENT = 'disp_dsi0_sof0'
MUTANTS = (
    ('idle-porch-back-to-active', 'panel', ('.vfp_low_power = VFP_60HZ,', '.vfp_low_power = VFP,')),
    ('idle-porch-off-by-one', 'panel', ('#define VFP_60HZ 822', '#define VFP_60HZ 821')),
    ('no-sof-barrier-request', 'panel', ('\t.wait_sof_before_dec_vfp = 1,\n', '')),
    ('vact-pin-follows-idle-fps', 'panel', ('.vact_timing_fps = 96,', '.vact_timing_fps = 60,')),
    ('vact-pin-disarmed', 'panel', ('.switch_en = 1,', '.switch_en = 0,')),
    ('pixel-clock-moved', 'panel', ('#define PCLK_KHZ 143270', '#define PCLK_KHZ 150000')),
    ('lane-rate-starved', 'panel', ('.pll_clk = 430,', '.pll_clk = 420,')),
    ('second-mode-vtotal-drift', 'panel', ('.vtotal = VAC + VFP_60HZ + VSA + VBP,',
                                           '.vtotal = VAC + VFP_60HZ + VSA + VBP + 4,')),
    ('vfp-clamp-fires', 'platform', ('.max_vfp = 0x7ffe,', '.max_vfp = 0x200,')),
    ('sof-barrier-dropped', 'dsi', ('\t\t\tcmdq_pkt_clear_event(handle,\n'
                                    '\t\t\t\tcrtc->gce_obj.event[EVENT_DSI_SOF]);\n'
                                    '\t\t\tcmdq_pkt_wait_no_clear(handle,\n'
                                    '\t\t\t\tcrtc->gce_obj.event[EVENT_DSI_SOF]);\n', '')),
    ('idle-entry-dropped', 'lowpower', ('mtk_ddp_comp_io_cmd(comp, handle, DSI_VFP_IDLE_MODE, NULL);',
                                        '(void)handle;')),
    ('idle-manager-off', 'dtsi', ('"MTK_DRM_OPT_IDLE_MGR"', '"MTK_DRM_OPT_IDLE_MGR_UNUSED"')),
)
FLAGS = ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all']


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


def flat(text):
    return re.sub(r'\s+', ' ', text)


def closing(text, start):
    depth = 0
    for index in range(text.index('{', start), len(text)):
        if text[index] == '{':
            depth += 1
        elif text[index] == '}':
            depth -= 1
            if depth == 0:
                return index + 1
    fail(f'unbalanced braces near offset {start}')


def defines(text):
    out = {}
    for name in DEFINES:
        found = re.findall(r'^#define\s+' + re.escape(name) + r'\s+(\d+)\b', text, re.M)
        if len(found) != 1:
            fail(f'the panel has {len(found)} definitions of {name}')
        out[name] = int(found[0])
    return out


def evaluate(expression, names):
    body = expression.strip()
    for name in sorted(names, key=len, reverse=True):
        body = re.sub(r'\b' + re.escape(name) + r'\b', str(names[name]), body)
    if not re.fullmatch(r'[0-9+\-*/() ]+', body):
        fail(f'cannot evaluate mode expression {expression!r} (left {body!r})')
    return int(eval(body, {'__builtins__': {}}, {}))


def mode(text, name, names):
    found = list(re.finditer(r'static const struct drm_display_mode ' + re.escape(name) + r' = \{', text))
    if len(found) != 1:
        fail(f'the panel has {len(found)} definitions of {name}')
    body = text[found[0].start():closing(text, found[0].start())]
    out = {}
    for field in MODE_FIELDS:
        got = re.findall(r'\.' + field + r'\s*=\s*([^,\n]+),', body)
        if len(got) != 1:
            fail(f'{name}.{field} has {len(got)} assignments')
        out[field] = evaluate(got[0], names)
    for axis, total in (('h', 'htotal'), ('v', 'vtotal')):
        display, start, end = out[axis + 'display'], out[axis + 'sync_start'], out[axis + 'sync_end']
        if not display < start < end <= out[total]:
            fail(f'{name} has a non-monotonic {axis} timing: '
                 f'{display} {start} {end} {out[total]}')
    out['hfp'] = out['hsync_start'] - out['hdisplay']
    out['hsa'] = out['hsync_end'] - out['hsync_start']
    out['hbp'] = out['htotal'] - out['hsync_end']
    out['vfp'] = out['vsync_start'] - out['vdisplay']
    out['vsa'] = out['vsync_end'] - out['vsync_start']
    out['vbp'] = out['vtotal'] - out['vsync_end']
    return out


def ext_params(text):
    found = list(re.finditer(r'static struct mtk_panel_params ext_params = \{', text))
    if len(found) != 1:
        fail(f'the panel has {len(found)} ext_params initialisers')
    body = text[found[0].start():closing(text, found[0].start())]
    out = {}
    for field in EXT_FIELDS:
        got = re.findall(r'\.' + re.escape(field) + r'\s*=\s*([A-Za-z0-9_]+)\s*,', body)
        if len(got) > 1:
            fail(f'ext_params.{field} has {len(got)} assignments')
        out[field] = got[0] if got else '0'
    nested = re.search(r'\.dyn_fps = \{', body)
    fps = body[nested.start():closing(body, nested.start())] if nested else ''
    for field in ('switch_en', 'vact_timing_fps', 'data_rate'):
        got = re.findall(r'\.' + field + r'\s*=\s*([A-Za-z0-9_]+)\s*,', fps)
        if len(got) > 1:
            fail(f'ext_params.dyn_fps.{field} has {len(got)} assignments')
        out['dyn_fps_' + field] = got[0] if got else '0'
    if re.search(r'\.dyn = \{', body):
        fail('ext_params gained a dynamic_mipi_params block; the idle porch math assumes no mipi hopping')
    if re.search(r'\.dsc_params = \{', body):
        fail('ext_params gained dsc_params; the porch math assumes an uncompressed stream')
    if re.search(r'\.msync2_enable\s*=\s*[1-9]', body):
        fail('ext_params enabled Msync 2.0, which drives VFP from a second owner')
    return out


def host(text):
    lanes = re.findall(r'dsi->lanes\s*=\s*(\d+);', text)
    fmt = re.findall(r'dsi->format\s*=\s*(MIPI_DSI_FMT_[A-Z0-9_]+);', text)
    flags = re.search(r'dsi->mode_flags\s*=\s*([^;]+);', text)
    if len(lanes) != 1 or len(fmt) != 1 or not flags:
        fail('cannot read lanes, format and mode_flags from the panel probe')
    if 'MIPI_DSI_MODE_VIDEO' not in flags.group(1):
        fail('the panel is no longer a video-mode panel; idle VFP stretching does not apply')
    bits = {'MIPI_DSI_FMT_RGB565': 16, 'MIPI_DSI_FMT_RGB666_PACKED': 18,
            'MIPI_DSI_FMT_RGB666': 24, 'MIPI_DSI_FMT_RGB888': 24}[fmt[0]]
    return {'lanes': int(lanes[0]), 'bits': bits,
            'bytes': 2 if fmt[0] == 'MIPI_DSI_FMT_RGB565' else 3,
            'sync_pulse': 1 if 'MIPI_DSI_MODE_VIDEO_SYNC_PULSE' in flags.group(1) else 0}


def max_vfp(text):
    found = re.findall(r'mt6789_dsi_driver_data = \{(.*?)\n\};', text, re.S)
    if len(found) != 1:
        fail(f'mtk_drm_6789.c has {len(found)} mt6789_dsi_driver_data initialisers')
    got = re.findall(r'\.max_vfp\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*,', found[0])
    if len(got) != 1:
        fail(f'mt6789_dsi_driver_data has {len(got)} max_vfp assignments')
    return int(got[0], 0)


def helpers(text):
    names = re.search(r'helper-name\s*=\s*(.*?);', text, re.S)
    values = re.search(r'helper-value\s*=\s*<(.*?)>;', text, re.S)
    if not names or not values:
        fail('mt6789-display.dtsi has no helper-name/helper-value pair')
    keys = re.findall(r'"([^"]+)"', names.group(1))
    numbers = [int(token, 0) for token in values.group(1).split()]
    if len(keys) != len(numbers):
        fail(f'helper-name has {len(keys)} entries but helper-value has {len(numbers)}')
    table = dict(zip(keys, numbers))
    for option, want in HELPERS.items():
        got = table.get(option, 0)
        if got != want:
            fail(f'{option} is {got}, expected {want}')
    events = re.search(r'gce-event-names\s*=\s*(.*?);', text, re.S)
    if not events or f'"{SOF_EVENT}"' not in events.group(1):
        fail(f'the display node does not name the {SOF_EVENT} GCE event the SOF barrier waits on')
    return table


def anchors(sources):
    for key, needle, what in ANCHORS:
        if flat(sources[key]).count(flat(needle)) != 1:
            fail(f'{SOURCES[key]} no longer carries {what} exactly once')
    for key, needle, why in FORBIDDEN:
        if needle in sources[key]:
            fail(f'{SOURCES[key]} mentions {needle}: {why}')


def fixtures(sources):
    panel = sources['panel']
    names = defines(panel)
    active = mode(panel, 'default_mode', names)
    second = mode(panel, 'mode_60hz', names)
    params = ext_params(panel)
    probe = host(panel)
    limit = max_vfp(sources['platform'])
    helpers(sources['dtsi'])
    anchors(sources)

    for field in ('hfp', 'hsa', 'hbp', 'vsa', 'vbp'):
        if active[field] != names[field.upper()]:
            fail(f'default_mode {field} {active[field]} does not match #define '
                 f'{field.upper()} {names[field.upper()]}')
    if active['vfp'] != names['VFP']:
        fail(f'default_mode vfp {active["vfp"]} does not match #define VFP {names["VFP"]}')
    if second['vfp'] != names['VFP_60HZ']:
        fail(f'mode_60hz vfp {second["vfp"]} does not match #define VFP_60HZ {names["VFP_60HZ"]}')
    idle_porch = params['vfp_low_power']
    if idle_porch not in names:
        fail(f'ext_params.vfp_low_power is {idle_porch!r}, expected one of the panel porch defines')
    if names[idle_porch] != second['vfp']:
        fail(f'ext_params.vfp_low_power resolves to {names[idle_porch]} but mode_60hz uses '
             f'{second["vfp"]}; the idle porch and the advertised 60 Hz mode must agree')
    for field in ('htotal', 'clock', 'vdisplay', 'hdisplay'):
        if active[field] != second[field]:
            fail(f'default_mode and mode_60hz disagree on {field}: {active[field]} vs {second[field]}')

    active_frame = 10 ** 15 // ACTIVE_FPS
    idle_frame = 10 ** 15 // IDLE_FPS
    lines = [
        '#define PANEL_HAC %uu' % active['hdisplay'],
        '#define PANEL_HFP %uu' % active['hfp'],
        '#define PANEL_HSA %uu' % active['hsa'],
        '#define PANEL_HBP %uu' % active['hbp'],
        '#define PANEL_VAC %uu' % active['vdisplay'],
        '#define PANEL_VFP %uu' % active['vfp'],
        '#define PANEL_VSA %uu' % active['vsa'],
        '#define PANEL_VBP %uu' % active['vbp'],
        '#define PANEL_PCLK_KHZ %uu' % active['clock'],
        '#define MODE_ACTIVE_HTOTAL %uu' % active['htotal'],
        '#define MODE_ACTIVE_VTOTAL %uu' % active['vtotal'],
        '#define MODE_IDLE_HTOTAL %uu' % second['htotal'],
        '#define MODE_IDLE_VTOTAL %uu' % second['vtotal'],
        '#define PANEL_VFP_LOW_POWER %uu' % names[idle_porch],
        '#define PANEL_MAX_VFP %uu' % limit,
        '#define PANEL_PLL_CLK %uu' % int(params['pll_clk'], 0),
        '#define PANEL_DATA_RATE %uu' % int(params['data_rate'], 0),
        '#define PANEL_DYN_FPS_DATA_RATE %uu' % int(params['dyn_fps_data_rate'], 0),
        '#define PANEL_DYN_FPS_SWITCH_EN %uu' % int(params['dyn_fps_switch_en'], 0),
        '#define PANEL_VACT_TIMING_FPS %uu' % int(params['dyn_fps_vact_timing_fps'], 0),
        '#define PANEL_WAIT_SOF_BEFORE_DEC_VFP %uu' % int(params['wait_sof_before_dec_vfp'], 0),
        '#define PANEL_LFR_ENABLE %uu' % int(params['lfr_enable'], 0),
        '#define PANEL_LANES %uu' % probe['lanes'],
        '#define PANEL_BPP_BITS %uu' % probe['bits'],
        '#define PANEL_BPP_BYTES %uu' % probe['bytes'],
        '#define PANEL_SYNC_PULSE %u' % probe['sync_pulse'],
        '#define PANEL_ACTIVE_FPS %uu' % ACTIVE_FPS,
        '#define PANEL_IDLE_FPS %uu' % IDLE_FPS,
        '#define PANEL_ACTIVE_FRAME_FS_MIN %ullu' % (active_frame - active_frame // 1000),
        '#define PANEL_ACTIVE_FRAME_FS_MAX %ullu' % (active_frame + active_frame // 1000),
        '#define PANEL_IDLE_FRAME_FS_MIN %ullu' % (idle_frame - idle_frame // 1000),
        '#define PANEL_IDLE_FRAME_FS_MAX %ullu' % (idle_frame + idle_frame // 1000),
    ]
    return '\n'.join(lines) + '\n'


def build_and_run(sources, harness, work, tag, compiler):
    code = harness.replace('PANEL_FIXTURES', fixtures(sources))
    source = work / (tag + '.c')
    binary = work / tag
    source.write_text(code, encoding='utf-8')
    built = subprocess.run([compiler, *FLAGS, str(source), '-o', str(binary)],
                           capture_output=True, text=True, timeout=300)
    if built.returncode:
        return False, 'compile: ' + (built.stderr.strip().splitlines() or ['?'])[0]
    ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=300)
    output = (ran.stdout + ran.stderr).strip()
    if ran.returncode:
        return False, 'run: ' + (output.splitlines() or ['?'])[-1]
    return True, output


def main():
    parser = argparse.ArgumentParser(
        description='Prove the SD5302H idle VFP stretch lands on exactly 60 Hz with an unchanged '
                    'pixel clock, line time and DSI lane rate, and that the kernel side that drives '
                    'it is still wired')
    parser.add_argument('tree', type=Path)
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    tree = args.tree.resolve()
    sources = {key: (tree / path).read_text(encoding='utf-8') for key, path in SOURCES.items()}
    harness = Path(__file__).with_name(CHECK + '.c').read_text(encoding='utf-8')
    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as temporary:
        work = Path(temporary)
        ok, message = build_and_run(sources, harness, work, 'real', args.cc)
        if not ok:
            fail('the shipped panel and driver failed: ' + message)
        report = message
        for index, (label, key, (old, new)) in enumerate(MUTANTS):
            if sources[key].count(old) != 1:
                fail(f'mutant {label} anchor matched {sources[key].count(old)} times in {SOURCES[key]}')
            mutated = dict(sources)
            mutated[key] = sources[key].replace(old, new, 1)
            try:
                ok, _ = build_and_run(mutated, harness, work, 'mutant%d' % index, args.cc)
            except SystemExit:
                continue
            if ok:
                fail(f'mutant {label} survived')
    for line in report.splitlines():
        print(line)
    print('PASS %s: %d Hz active and %d Hz idle from one pixel clock, %d source anchors, '
          '%d helper options, %d mutants caught'
          % (CHECK, ACTIVE_FPS, IDLE_FPS, len(ANCHORS), len(HELPERS), len(MUTANTS)))


if __name__ == '__main__':
    main()

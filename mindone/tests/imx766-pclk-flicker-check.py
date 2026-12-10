# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

CHECK = 'imx766-pclk-flicker'
SOURCE = 'mindone/modules/imgsensor_isp6s/common/v1_1/imx766_mipi_raw/imx766mipiraw_Sensor.c'
FUNCTIONS = ('write_frame_len', 'set_dummy', 'set_max_framerate', 'extend_frame_length',
             'set_max_framerate_by_scenario')
INT32_MAX = 2147483647
TRUE_CLOCKS = (4128000000, 1785600000)
MODES = (
    ('pre', 'MSDK_SCENARIO_ID_CAMERA_PREVIEW', 'imx766_preview_setting'),
    ('cap', 'MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG', 'imx766_capture_30_setting'),
    ('normal_video', 'MSDK_SCENARIO_ID_VIDEO_PREVIEW', 'imx766_normal_video_setting'),
    ('hs_video', 'MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO', 'imx766_hs_video_setting'),
    ('slim_video', 'MSDK_SCENARIO_ID_SLIM_VIDEO', 'imx766_preview_setting'),
    ('custom1', 'MSDK_SCENARIO_ID_CUSTOM1', 'imx766_custom1_setting'),
    ('custom2', 'MSDK_SCENARIO_ID_CUSTOM2', 'imx766_custom2_setting'),
    ('custom3', 'MSDK_SCENARIO_ID_CUSTOM3', 'imx766_custom3_setting'),
)
MUTANTS = (
    ('pclk-back-to-4128mhz', ('.pre = {\n\t\t.pclk = 2064000000,', '.pre = {\n\t\t.pclk = 4128000000,')),
    ('linelength-not-scaled', ('\t\t.linelength = 23424,\n\t\t.framelength = 2937,',
                              '\t\t.linelength = 46848,\n\t\t.framelength = 2937,')),
    ('hs-video-pclk-only', ('\t\t.pclk = 2064000000,\n\t\t.linelength = 14336,\n\t\t.framelength = 1200,',
                            '\t\t.pclk = 1032000000,\n\t\t.linelength = 14336,\n\t\t.framelength = 1200,')),
    ('smf-divides-linelength', ('frame_length = imgsensor.pclk / framerate * 10 / imgsensor.line_length;',
                                'frame_length = imgsensor.pclk / framerate * 10 / '
                                '(imgsensor.line_length / 2);')),
    ('by-scenario-32bit-math', ('frame_length = (kal_uint32)(((u64)mode->pclk * 10) /',
                                'frame_length = (kal_uint32)(((kal_uint32)mode->pclk * 10) /')),
    ('extend-halves-pclk', ('(unsigned long long)imgsensor.pclk);',
                            '(unsigned long long)(imgsensor.pclk / 2));')),
    ('write-frame-len-no-rounding', ('kal_uint32 fll_reg = min_t(kal_uint32, round_up(fll / exp_cnt, 4),',
                                     'kal_uint32 fll_reg = min_t(kal_uint32, (fll / exp_cnt),')),
)
FLAGS = ['-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
         '-Wno-unused-parameter', '-Wno-sign-compare', '-Wno-unused-variable',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all']


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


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


def function(text, name):
    found = list(re.finditer(r'^static [^\n;]*\b' + re.escape(name) + r'\([^;{}]*\)\s*\{', text, re.M))
    if len(found) != 1:
        fail(f'{name} has {len(found)} definitions')
    start = found[0].start()
    return text[start:closing(text, start)] + '\n'


def scalar(text, name):
    found = re.findall(r'^\t\.' + re.escape(name) + r'\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*,', text, re.M)
    if len(found) != 1:
        fail(f'imgsensor_info.{name} has {len(found)} assignments')
    return int(found[0], 0)


def mode_struct(text, name):
    found = list(re.finditer(r'^\t\.' + re.escape(name) + r' = \{', text, re.M))
    if len(found) != 1:
        fail(f'imgsensor_info.{name} has {len(found)} initialisers')
    body = text[found[0].start():closing(text, found[0].start())]
    out = {}
    for field in ('pclk', 'linelength', 'framelength', 'max_framerate', 'mipi_pixel_rate'):
        got = re.findall(r'\.' + field + r'\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*,', body)
        if len(got) != 1:
            fail(f'imgsensor_info.{name}.{field} has {len(got)} assignments')
        out[field] = int(got[0], 0)
    return out


def table(text, name):
    start = text.index('static kal_uint16 ' + name + '[] = {')
    body = text[text.index('{', start) + 1:text.index('\n};', start)]
    values = [int(token, 0) for token in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', body)]
    if len(values) % 2:
        fail(f'{name} is not a register/value table')
    pairs = {}
    for index in range(0, len(values), 2):
        pairs[values[index]] = values[index + 1]
    return pairs


def be16(pairs, high, low, name, label):
    if high not in pairs or low not in pairs:
        fail(f'{name} does not program {label} (0x{high:04x}/0x{low:04x})')
    return (pairs[high] << 8) | pairs[low]


def fixtures(text):
    rows = []
    for name, scenario, table_name in MODES:
        mode = mode_struct(text, name)
        pairs = table(text, table_name)
        llp = be16(pairs, 0x0342, 0x0343, table_name, 'LINE_LENGTH_PCK')
        fll = be16(pairs, 0x0340, 0x0341, table_name, 'FRM_LENGTH_LINES')
        if mode['linelength'] == 0 or llp % mode['linelength']:
            fail(f'{name}: 0x0342 {llp} is not a multiple of linelength {mode["linelength"]}')
        scale = llp // mode['linelength']
        true_pclk = mode['pclk'] * scale
        if true_pclk not in TRUE_CLOCKS:
            fail(f'{name}: pclk {mode["pclk"]} x {scale} = {true_pclk} is not an IMX766 pixel clock')
        if mode['pclk'] > INT32_MAX:
            fail(f'{name}: pclk {mode["pclk"]} exceeds INT32_MAX, FlickerHal would read it negative')
        rows.append((name, scenario, mode, llp, fll, true_pclk))
    return rows


def emit(rows, margin, max_frame_length):
    lines = ['static const struct mode_fixture modes[] = {']
    for name, scenario, mode, llp, fll, true_pclk in rows:
        lines.append('    { "%s", %s, %uu, %uu, %uu, %uu, %uu, %uu, %uu, %uu },' % (
            name, scenario, mode['pclk'], mode['linelength'], mode['framelength'],
            mode['max_framerate'], mode['mipi_pixel_rate'], llp, fll, true_pclk))
    lines.append('};')
    lines.append('#define SENSOR_MARGIN %uu' % margin)
    lines.append('#define SENSOR_MAX_FRAME_LENGTH %uu' % max_frame_length)
    return '\n'.join(lines) + '\n'


def build_and_run(text, harness, work, tag, compiler):
    rows = fixtures(text)
    code = harness.replace('PRODUCTION_FUNCTIONS',
                           '\n'.join(function(text, name) for name in FUNCTIONS))
    code = code.replace('MODE_FIXTURES', emit(rows, scalar(text, 'margin'),
                                              scalar(text, 'max_frame_length')))
    source = work / (tag + '.c')
    binary = work / tag
    source.write_text(code, encoding='utf-8')
    built = subprocess.run([compiler, *FLAGS, str(source), '-o', str(binary)],
                           capture_output=True, text=True, timeout=300)
    if built.returncode:
        return False, 'compile: ' + (built.stderr.strip().splitlines() or ['?'])[0]
    ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600)
    output = (ran.stdout + ran.stderr).strip()
    if ran.returncode:
        return False, 'run: ' + (output.splitlines() or ['?'])[-1]
    return True, output


def main():
    parser = argparse.ArgumentParser(
        description='Prove the IMX766 pclk/linelength halving keeps clkFreq inside int32 for FlickerHal '
                    'and leaves every shutter, frame_length and fps computation bit-identical')
    parser.add_argument('tree', type=Path)
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    text = (args.tree.resolve() / SOURCE).read_text(encoding='utf-8')
    harness = Path(__file__).with_name(CHECK + '.c').read_text(encoding='utf-8')
    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as temporary:
        work = Path(temporary)
        ok, message = build_and_run(text, harness, work, 'real', args.cc)
        if not ok:
            fail('shipped driver failed: ' + message)
        for index, (label, (old, new)) in enumerate(MUTANTS):
            if text.count(old) != 1:
                fail(f'mutant {label} anchor matched {text.count(old)} times')
            try:
                ok, _ = build_and_run(text.replace(old, new, 1), harness, work,
                                      'mutant%d' % index, args.cc)
            except SystemExit:
                continue
            if ok:
                fail(f'mutant {label} survived')
    print('PASS %s: %d scenarios, pclk <= INT32_MAX, register-true line duration, '
          'framerate sweep 1.0-300.0 fps, extend_frame_length, exp_cnt 1-3, %d mutants caught'
          % (CHECK, len(MODES), len(MUTANTS)))


if __name__ == '__main__':
    main()

# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

CHECK = 'imx766-ae-timing'
SOURCE = 'mindone/modules/imgsensor_isp6s/common/v1_1/imx766_mipi_raw/imx766mipiraw_Sensor.c'


def extract_function(text, name):
    m = re.search(r'^static [^\n]*\b' + re.escape(name) + r'\([^;]*?\)\s*\{', text, re.M | re.S)
    if not m:
        raise ValueError(f'{CHECK}: missing function {name}')
    start = m.start()
    depth = 0
    for i in range(text.index('{', start), len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    raise ValueError(f'{CHECK}: unbalanced braces in {name}')


def check_source(text, harness):
    errors = []
    if not re.search(r'\.temperature_support\s*=\s*1\s*,', text):
        errors.append('temperature_support must be 1')
    if re.search(r'set_max_framerate\s*\(\s*(?:296|146)\s*,|current_fps\s*=\s*(?:296|146)\s*;', text):
        errors.append('silent 296/146 autoflicker frame-length stretch must stay removed')
    m_step = re.search(
        r'case\s+SENSOR_FEATURE_GET_MIN_SHUTTER_BY_SCENARIO:\s*'
        r'\*\(feature_data \+ 1\) = imgsensor_info\.min_shutter;\s*'
        r'\*\(feature_data \+ 2\) = (\d+);',
        text,
    )
    if not m_step or int(m_step.group(1)) != 4:
        errors.append('GET_MIN_SHUTTER_BY_SCENARIO shutter_step must be 4')
    open_fn = extract_function(text, 'open')
    if 'qsc_flag = 0;' not in open_fn:
        errors.append('open() must reset qsc_flag = 0 before sensor_init()')
    elif open_fn.index('qsc_flag = 0;') > open_fn.index('sensor_init()'):
        errors.append('open() must reset qsc_flag = 0 before sensor_init()')

    fns = '\n\n'.join(
        extract_function(text, name)
        for name in (
            'write_shutter',
            'imx766_mode_min_frame_length',
            'set_shutter_frame_length',
            'set_max_framerate_by_scenario',
        )
    )
    code = harness.replace('PRODUCTION_FUNCTIONS', fns)
    with tempfile.TemporaryDirectory(prefix='imx766-ae-timing-') as tmp:
        src = Path(tmp) / 'check.c'
        exe = Path(tmp) / 'check'
        src.write_text(code, encoding='utf-8')
        cc = subprocess.run(
            ['clang', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
             '-Wno-unused-function', '-Wno-unused-parameter',
             '-fsanitize=address,undefined', str(src), '-o', str(exe)],
            capture_output=True, text=True, timeout=30,
        )
        if cc.returncode != 0:
            errors.append('compile failed: ' + cc.stderr.strip())
            return errors
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
        if run.returncode != 0:
            errors.append('runtime failed: ' + (run.stdout + run.stderr).strip())
    return errors


def main():
    parser = argparse.ArgumentParser(description='Check IMX766 AE shutter step, l_shift, frame_length, QSC reset and temperature flags')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    text = (args.tree / SOURCE).read_text(encoding='utf-8')
    harness = Path(__file__).with_name('imx766-ae-timing.c').read_text(encoding='utf-8')
    errors = check_source(text, harness)
    if errors:
        raise SystemExit(f'{CHECK}: FAIL: ' + '; '.join(errors))
    mutants = (
        ('shutter-step-24', '*(feature_data + 2) = 4;', '*(feature_data + 2) = 24;'),
        ('temp-off', '.temperature_support = 1,', '.temperature_support = 0,'),
        ('qsc-stale', '\timx766_dol_mode = 0;\n\tqsc_flag = 0;\n', '\timx766_dol_mode = 0;\n'),
        ('fl-stuck', '\telse\n\t\timgsensor.frame_length = min_frame_length;\n', ''),
        ('margin-missing', 'imgsensor.frame_length > imgsensor.shutter + imgsensor_info.margin',
         'imgsensor.frame_length > imgsensor.shutter'),
    )
    for name, old, new in mutants:
        if text.count(old) != 1:
            raise SystemExit(f'{CHECK}: mutant {name} anchor mismatch')
        if not check_source(text.replace(old, new, 1), harness):
            raise SystemExit(f'{CHECK}: mutant {name} survived')
    print(f'PASS {CHECK}: AE timing, l_shift, QSC reset, margin guard, temperature_support and {len(mutants)} mutants')


if __name__ == '__main__':
    main()

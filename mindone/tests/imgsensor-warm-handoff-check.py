# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

CHECK = 'imgsensor-warm-handoff'
SOURCE = 'mindone/modules/imgsensor_isp6s/common/v1_1/imgsensor_hw.c'


def extract_function(text, name):
    m = re.search(r'^(?:static\s+)?[^\n]*\b' + re.escape(name) + r'\([^;]*?\)\s*\{', text, re.M | re.S)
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
    fns = '\n\n'.join(
        extract_function(text, name)
        for name in (
            'imgsensor_hw_power_off_locked',
            'imgsensor_hw_warm_off_work_fn',
            'imgsensor_hw_warm_flush',
            'imgsensor_hw_consume_warm_reopen',
            'imgsensor_hw_power_held',
            'imgsensor_hw_power',
        )
    )
    code = harness.replace('PRODUCTION_FUNCTIONS', fns)
    with tempfile.TemporaryDirectory(prefix='imgsensor-warm-') as tmp:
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
    parser = argparse.ArgumentParser(description='Check imgsensor_hw warm flip handoff vs same-sensor cold reset')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    text = (args.tree / SOURCE).read_text(encoding='utf-8')
    harness = Path(__file__).with_name('imgsensor-warm-handoff.c').read_text(encoding='utf-8')
    errors = check_source(text, harness)
    if errors:
        raise SystemExit(f'{CHECK}: FAIL: ' + '; '.join(errors))
    mutants = (
        ('same-sensor-warm',
         'if (!strcmp(phw->warm_sensor_name, name) &&\n\t\t    sensor_idx != phw->power_owner) {',
         'if (!strcmp(phw->warm_sensor_name, name)) {'),
        ('rail-owner-instead-of-power-owner',
         'sensor_idx != phw->power_owner',
         'sensor_idx != phw->rail_owner_idx'),
        ('stale-warm-flag-on-cold',
         '\tphw->last_reopen_warm = false;\n\tplatform_ret = imgsensor_hw_power_sequence',
         '\tplatform_ret = imgsensor_hw_power_sequence'),
    )
    for name, old, new in mutants:
        if text.count(old) != 1:
            raise SystemExit(f'{CHECK}: mutant {name} anchor mismatch')
        if not check_source(text.replace(old, new, 1), harness):
            raise SystemExit(f'{CHECK}: mutant {name} survived')
    print(f'PASS {CHECK}: flip handoff, same-sensor cold reset, rail accounting and {len(mutants)} mutants')


if __name__ == '__main__':
    main()

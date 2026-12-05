# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

CHECK = 'dw9800waf'
SOURCE = 'mindone/modules/mainaf/common/dw9800waf/DW9800WAF.c'


def extract_function(text, name):
    m = re.search(r'^(?:static\s+)?(?:inline\s+)?int\s+' + re.escape(name) + r'\([^;]*?\)\s*\{', text, re.M | re.S)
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
    if 'udelay(' in text:
        errors.append('busy-wait udelay must be replaced by usleep_range')
    fns = '\n\n'.join(
        extract_function(text, name)
        for name in (
            'i2c_read',
            's4DW9800WAF_ReadReg',
            's4AF_WriteReg',
            'initdrv',
            'moveAF',
            'DW9800WAF_Release',
            'DW9800WAF_SetI2Cclient',
        )
    )
    code = harness.replace('PRODUCTION_FUNCTIONS', fns)
    with tempfile.TemporaryDirectory(prefix='dw9800waf-') as tmp:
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
    parser = argparse.ArgumentParser(description='Check DW9800WAF register read, init sequence, address handling, and soft-landing release')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    text = (args.tree / SOURCE).read_text(encoding='utf-8')
    harness = Path(__file__).with_name('dw9800waf.c').read_text(encoding='utf-8')
    errors = check_source(text, harness)
    if errors:
        raise SystemExit(f'{CHECK}: FAIL: ' + '; '.join(errors))
    mutants = (
        ('msb-unmasked', '(msb & 0x03) << 8', 'msb << 8'),
        ('no-pd', 'i2c_master_send(g_pstAF_I2Cclient, pd_cmd, 2);', ''),
        ('udelay-back', 'usleep_range(100, 150);', 'udelay(100);'),
    )
    for name, old, new in mutants:
        if text.count(old) != 1:
            raise SystemExit(f'{CHECK}: mutant {name} anchor mismatch')
        if not check_source(text.replace(old, new, 1), harness):
            raise SystemExit(f'{CHECK}: mutant {name} survived')
    print(f'PASS {CHECK}: ReadReg, WriteReg, initdrv, moveAF, soft-landing Release and {len(mutants)} mutants')


if __name__ == '__main__':
    main()

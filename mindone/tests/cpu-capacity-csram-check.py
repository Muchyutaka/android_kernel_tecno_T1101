# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

CHECK = 'cpu-capacity-csram'
MODULE = 'mindone/modules/mtk_cpu_capacity'
HARNESS = Path(__file__).resolve().parent / CHECK
CASES = ('decode-two-domains', 'optional-thermal-limit', 'require-csram-base', 'require-offs-cap',
         'reject-ascending-cap', 'reject-zero-cap', 'reject-bad-terminator', 'reject-window-overflow',
         'reject-too-many-domains', 'reject-empty-domain', 'equal-caps-plateau', 'opp-and-cpu-bounds',
         'no-energy-model', 'fault-ioremap', 'fault-kcalloc-caps', 'fault-kcalloc-util',
         'fault-proc-mkdir', 'fault-proc-create')
FLAGS = ['cc', '-std=gnu11', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
         '-Wno-unused-parameter', '-Wno-unused-variable', '-Wno-unused-but-set-variable',
         '-Wno-sign-compare', '-Wno-missing-field-initializers', '-Wno-unused-const-variable',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
MUTANTS = (
    ('restore-mandatory-thermal-limit',
     '\tret |= of_property_read_u32(node, "offs-cap", &offset);\n\tof_node_put(node);',
     '\tret |= of_property_read_u32(node, "offs-cap", &offset);\n'
     '\t{\n\t\tu32 thermal_offset;\n\n'
     '\t\tret |= of_property_read_u32_index(node, "offs-thermal-limit", 0,\n'
     '\t\t\t\t\t\t  &thermal_offset);\n\t}\n\tof_node_put(node);'),
    ('drop-descending-cap-check',
     'if (!cap || (j && cap > info->caps[j - 1]))',
     'if (!cap)'),
    ('drop-zero-cap-check',
     'if (!cap || (j && cap > info->caps[j - 1]))',
     'if ((j && cap > info->caps[j - 1]))'),
    ('drop-table-terminator-check',
     'if (ioread16(base + offset) != info->caps[info->nr_caps - 1])\n\t\t\treturn -EINVAL;',
     'if (0)\n\t\t\treturn -EINVAL;'),
    ('relax-capacity-window-bound',
     'if ((unsigned long)pd->nr_perf_states >=\n\t\t    (CAPACITY_TBL_SIZE - offset) / CAPACITY_ENTRY_SIZE)',
     'if ((unsigned long)pd->nr_perf_states >\n\t\t    (CAPACITY_TBL_SIZE - offset) / CAPACITY_ENTRY_SIZE)'),
    ('drop-max-pd-count-bound',
     'if (pd_count == MAX_PD_COUNT || pd->nr_perf_states <= 0)',
     'if (pd->nr_perf_states <= 0)'),
    ('drop-empty-domain-bound',
     'if (pd_count == MAX_PD_COUNT || pd->nr_perf_states <= 0)',
     'if (pd_count == MAX_PD_COUNT)'),
    ('drop-energy-model-check',
     'if (!pd)\n\t\t\treturn -ENODEV;',
     'if (!pd)\n\t\t\t(void)0;'),
    ('shrink-util-opp-table',
     'info->util_opp = kcalloc(info->caps[0] + 1,',
     'info->util_opp = kcalloc(info->caps[0],'),
    ('reverse-util-freq-order',
     'states[info->nr_caps - j - 1].frequency;',
     'states[j].frequency;'),
    ('drop-opp-index-clamp',
     'if (opp < 0 || opp >= info->nr_caps)\n\t\t\treturn info->caps[0];',
     'if (0)\n\t\t\treturn info->caps[0];'),
    ('drop-cpu-id-bounds',
     'if (cpu < 0 || cpu >= nr_cpu_ids)\n\t\treturn 0;',
     'if (0)\n\t\treturn 0;'),
    ('drop-rebuild-sched-domains',
     '\trebuild_sched_domains();\n',
     '\t(void)0;\n'),
    ('ignore-ioremap-failure',
     'if (!base)\n\t\treturn -ENOMEM;',
     'if (!base)\n\t\t(void)0;'),
    ('drop-free-table-on-error',
     'free_table:\n\tfree_capacity_table();',
     'free_table:\n\t(void)0;'),
    ('drop-proc-remove-on-create-failure',
     'remove_proc:\n\tproc_remove(capacity_dir);',
     'remove_proc:\n\t(void)0;'),
)


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


def build(work, name, source_text, header_text):
    unit = work / name
    unit.mkdir()
    src = unit / 'mtk_cpu_capacity.c'
    src.write_text(source_text)
    (unit / 'mtk_cpu_capacity.h').write_text(header_text)
    fake = unit / 'fake'
    for inc in re.findall(r'^#include <([^>]+)>', source_text, re.M):
        path = fake / inc
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
    flags = FLAGS + ['-include', str(HARNESS / 'stubs.h'), '-I', str(unit), '-I', str(fake)]
    objs = []
    for index, path in enumerate((HARNESS / 'model.c', src)):
        obj = unit / f'{index}.o'
        res = subprocess.run(flags + ['-c', str(path), '-o', str(obj)],
                             capture_output=True, text=True, timeout=300)
        if res.returncode:
            fail(f'{name} failed to compile {path.name}:\n{res.stdout}{res.stderr}')
        objs.append(str(obj))
    binary = unit / 'bin'
    res = subprocess.run(['cc', '-fsanitize=address,undefined'] + objs + ['-o', str(binary)],
                         capture_output=True, text=True, timeout=300)
    if res.returncode:
        fail(f'{name} failed to link:\n{res.stdout}{res.stderr}')
    return binary


def run(binary, case):
    return subprocess.run([str(binary), case], capture_output=True, text=True, timeout=120)


def main():
    parser = argparse.ArgumentParser(
        description='Verify the MT6789 CSRAM capacity-table decode, its bounds and its error paths')
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    if not shutil.which('cc'):
        fail('no host compiler')
    source = (tree / MODULE / 'mtk_cpu_capacity.c').read_text()
    header = (tree / MODULE / 'mtk_cpu_capacity.h').read_text()
    if 'offs-thermal-limit' in source:
        fail('mtk_cpu_capacity.c still parses offs-thermal-limit without using it')

    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as temporary:
        work = Path(temporary)
        candidate = build(work, 'candidate', source, header)
        for case in CASES:
            res = run(candidate, case)
            if res.returncode:
                fail(f'FAIL {case}:\n{res.stdout}{res.stderr}')
            print(res.stdout.rstrip())
        for name, before, after in MUTANTS:
            if source.count(before) != 1:
                fail(f'mutant {name} target count={source.count(before)}')
            mutant = build(work, name, source.replace(before, after, 1), header)
            if all(run(mutant, case).returncode == 0 for case in CASES):
                fail(f'mutant {name} survived')
            print(f'PASS mutant-killed {name}')
    print(f'{CHECK}: PASS ({len(CASES)} cases, {len(MUTANTS)} mutants)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

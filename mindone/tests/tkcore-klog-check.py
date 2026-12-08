# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile

CHECK = 'tkcore-klog'
PROCFS_SRC = 'mindone/modules/tkcore/tee_procfs.c'
PROCFS_HDR = 'mindone/modules/tkcore/tee_procfs.h'
COMPANION_TA = 'a23d6235-2700-5bfd-a7584a1a91429efb'
BENIGN = (
    'load TA ' + COMPANION_TA + ' failed with 0xffff0008',
    'internal_read_meta_file:1353: open ree file failed with 0xffff0008',
)
FLAGS = ['cc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
         '-Wno-unused-function', '-Wno-unused-parameter', '-Wno-unused-variable',
         '-Wno-unused-but-set-variable', '-Wno-sign-compare',
         '-fno-omit-frame-pointer', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all']


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


def one(source, pattern):
    matches = list(re.finditer(pattern, source, re.S | re.M))
    if len(matches) != 1:
        fail(f'expected 1 match for {pattern!r}, got {len(matches)}')
    return matches[0].group(0)


def main():
    parser = argparse.ArgumentParser(
        description='ASan/UBSan check for benign TEE companion-TA log suppression')
    parser.add_argument('tree', type=Path)
    tree = parser.parse_args().tree.resolve()
    here = Path(__file__).resolve().parent / CHECK
    prelude = (here / 'prelude.c').read_text()
    cases = (here / 'cases.c').read_text()
    source = (tree / PROCFS_SRC).read_text()
    header = (tree / PROCFS_HDR).read_text()

    if '#define ENABLE_PRINTK_TEE_LOG' not in source:
        fail('ENABLE_PRINTK_TEE_LOG is no longer defined, dmesg forwarding is off')
    for text in BENIGN:
        if source.count('"' + text + '"') != 1:
            fail(f'benign pattern {text!r} is not present exactly once')
    reader = one(source, r'^static size_t ulog_rb\(struct klog \*klog,.*?^\}')
    for name in ('klog_forward_line', 'klog_line_is_benign_probe', 'forward',
                 'suppress'):
        if name in reader:
            fail(f'ulog_rb now consults {name}, the proc ring buffer is filtered')
    if 'kprint_line' not in one(source, r'^static void log_rb\(struct klog \*klog\).*?^\}'):
        fail('log_rb no longer forwards through kprint_line')

    buf_size = re.search(r'^#define TEE_LOG_CTL_BUF_SIZE\s+(\d+)', header, re.M)
    if not buf_size or int(buf_size[1]) != 256:
        fail('unexpected TEE_LOG_CTL_BUF_SIZE')

    abi = '\n'.join([
        '#define ENABLE_PRINTK_TEE_LOG',
        f'#define TEE_LOG_CTL_BUF_SIZE {buf_size[1]}',
        one(source, r'^union tee_log_ctrl \{.*?^\};'),
    ]) + '\n'

    extracted = '\n'.join([
        one(source, r'^struct klog \{.*?^\};'),
        one(source, r'^struct ulog \{.*?^\};'),
        one(source, r'^static inline bool rb_overrun\(uint32_t rseq,.*?^\}'),
        one(source, r'^static size_t ulog_rb\(struct klog \*klog,.*?^\}'),
        one(source, r'^#define LINE_LENGTH\t120U$'),
        one(source, r'^static void kprint_line\(const char \*logline\)\n\{.*?^\}'),
        one(source, r'^static const char \* const klog_benign_probe\[\] = \{.*?^\};'),
        one(source, r'^static bool klog_line_is_benign_probe\(const char \*line\)\n\{.*?^\}'),
        one(source, r'^static bool klog_forward_line\(struct klog \*klog, const char \*line\)\n\{.*?^\}'),
        one(source, r'^static void log_rb\(struct klog \*klog\)\n\{.*?^\}'),
    ]) + '\n'

    def build(work, name, text):
        (work / 'abi.h').write_text(abi)
        path = work / (name + '.c')
        binary = work / name
        path.write_text(text)
        result = subprocess.run(FLAGS + [str(path), '-o', str(binary)],
                                capture_output=True, text=True, timeout=180)
        if result.returncode:
            fail(f'{name} failed to compile:\n{result.stdout}{result.stderr}')
        return binary

    with tempfile.TemporaryDirectory(prefix=CHECK + '-') as temporary:
        work = Path(temporary)
        binary = build(work, 'candidate', prelude + '\n' + extracted + cases)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=900)
        if result.returncode:
            fail(f'candidate failed:\n{result.stdout}{result.stderr}')
        print(result.stdout.rstrip())

        mutants = (
            ('no-suppression',
             '\tif (klog_line_is_benign_probe(line))\n\t\tklog->suppress = true;\n\n',
             ''),
            ('ignore-suppress-flag',
             'return klog->forward && line[0] != \'\\0\' && !klog->suppress;',
             'return klog->forward && line[0] != \'\\0\';'),
            ('never-reset-suppress-on-header',
             '\t\t\tklog->forward = p != NULL &&\n'
             '\t\t\t\tstrncmp(p + 1, "KERN:", 5) == 0;\n'
             '\t\t\tklog->suppress = false;\n',
             '\t\t\tklog->forward = p != NULL &&\n'
             '\t\t\t\tstrncmp(p + 1, "KERN:", 5) == 0;\n'),
            ('drop-newline-suppress-reset',
             '\t\t\tif (i != copy_len)\n\t\t\t\tklog->suppress = false;\n', ''),
            ('drop-overrun-suppress-reset',
             '\t\t\trseq = log_ctl->info.tee_read_seq =\n'
             '\t\t\t\twseq - klog->tee_rb_len;\n'
             '\t\t\tklog->suppress = false;\n',
             '\t\t\trseq = log_ctl->info.tee_read_seq =\n'
             '\t\t\t\twseq - klog->tee_rb_len;\n'),
            ('match-uuid-only',
             '"load TA a23d6235-2700-5bfd-a7584a1a91429efb failed with 0xffff0008",',
             '"a23d6235-2700-5bfd-a7584a1a91429efb",'),
            ('match-any-status',
             ' failed with 0xffff0008",\n\t"internal_read_meta_file:1353:',
             ' failed with",\n\t"internal_read_meta_file:1353:'),
            ('match-any-meta-line',
             '"internal_read_meta_file:1353: open ree file failed with 0xffff0008",',
             '"open ree file failed",'),
            ('mute-every-load-failure',
             '"load TA a23d6235-2700-5bfd-a7584a1a91429efb failed with 0xffff0008",',
             '"load TA",'),
            ('drop-kern-gate',
             'klog->forward = p != NULL &&\n\t\t\t\tstrncmp(p + 1, "KERN:", 5) == 0;',
             'klog->forward = true;'),
            ('suppress-everything',
             '\tif (klog_line_is_benign_probe(line))\n\t\tklog->suppress = true;',
             '\tklog->suppress = true;'),
            ('scan-past-array',
             'for (i = 0; i < ARRAY_SIZE(klog_benign_probe); i++) {',
             'for (i = 0; i <= ARRAY_SIZE(klog_benign_probe); i++) {'),
        )
        for name, before, after in mutants:
            if extracted.count(before) != 1:
                fail(f'mutant {name} target count={extracted.count(before)}')
            binary = build(work, name, prelude + '\n' +
                           extracted.replace(before, after, 1) + cases)
            result = subprocess.run([str(binary)], capture_output=True, text=True,
                                    timeout=900)
            if result.returncode == 0:
                fail(f'mutant {name} survived')
            print(f'PASS mutant-killed {name}')

    digest = hashlib.sha256((tree / PROCFS_SRC).read_bytes()).hexdigest()
    print(f'{digest} {PROCFS_SRC}')
    print(f'{CHECK}: PASS (20000 fuzz log bursts, {len(mutants)} mutants)')
    print('LIMIT: host controls cannot prove the live Silead TA emits exactly '
          'these two strings; a dmesg capture across wake and unlock remains '
          'required.')
    return 0


if __name__ == '__main__':
    sys.exit(main())

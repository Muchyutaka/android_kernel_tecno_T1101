# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re

CHECK = 'imx766-delay-frame'
SOURCE = 'mindone/modules/imgsensor_isp6s/common/v1_1/imx766_mipi_raw/imx766mipiraw_Sensor.c'
OIS = 'mindone/modules/ois_mindone/ois_mindone.c'
MODE_FIELDS = ('pclk', 'linelength', 'framelength', 'grabwindow_width', 'grabwindow_height',
               'mipi_data_lp2hs_settle_dc', 'max_framerate', 'mipi_pixel_rate')
SCENARIOS = (
    ('pre', 'pre_delay_frame', 'preview_setting'),
    ('cap', 'cap_delay_frame', 'capture_setting'),
    ('normal_video', 'video_delay_frame', 'normal_video_setting'),
    ('hs_video', 'hs_video_delay_frame', 'hs_video_setting'),
    ('slim_video', 'slim_video_delay_frame', 'slim_video_setting'),
    ('custom1', 'custom1_delay_frame', 'custom1_setting'),
    ('custom2', 'custom2_delay_frame', 'custom2_setting'),
    ('custom3', 'custom3_delay_frame', 'custom3_setting'),
)
EXPECTED = {
    'pre': 2,
    'cap': 2,
    'normal_video': 3,
    'hs_video': 3,
    'slim_video': 2,
    'custom1': 2,
    'custom2': 2,
    'custom3': 2,
}
OIS_FLOOR_MS = 500
MUTANTS = (
    ('preview-back-to-three', ('.pre_delay_frame = 2,', '.pre_delay_frame = 3,')),
    ('custom3-up-to-three', ('.custom3_delay_frame = 2,', '.custom3_delay_frame = 3,')),
    ('slim-back-to-three', ('.slim_video_delay_frame = 2,', '.slim_video_delay_frame = 3,')),
    ('below-ae-latency', ('.custom1_delay_frame = 2,', '.custom1_delay_frame = 1,')),
    ('shutter-gain-skew', ('.ae_sensor_gain_delay_frame = 0,', '.ae_sensor_gain_delay_frame = 1,')),
    ('isp-gain-off-latency', ('.ae_ispGain_delay_frame = 2,', '.ae_ispGain_delay_frame = 1,')),
    ('normal-video-guessed-down', ('.video_delay_frame = 3,', '.video_delay_frame = 2,')),
)


class Failed(Exception):
    pass


def fail(message):
    raise Failed(message)


def closing(text, start):
    depth = 0
    for index in range(text.index('{', start), len(text)):
        if text[index] == '{':
            depth += 1
        elif text[index] == '}':
            depth -= 1
            if depth == 0:
                return index + 1
    fail('unbalanced braces')


def scalar(text, name):
    found = re.findall(r'^\t\.' + re.escape(name) + r'\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*,', text, re.M)
    if len(found) != 1:
        fail(f'{name} has {len(found)} assignments')
    return int(found[0], 0)


def imgsensor_scalar(text, name):
    found = re.findall(r'^\t\.' + re.escape(name) + r'\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*,', text, re.M)
    if len(found) != 1:
        fail(f'imgsensor.{name} has {len(found)} assignments')
    return int(found[0], 0)


def mode_signature(text, name):
    found = list(re.finditer(r'^\t\.' + re.escape(name) + r' = \{', text, re.M))
    if len(found) != 1:
        fail(f'imgsensor_info.{name} has {len(found)} initialisers')
    body = text[found[0].start():closing(text, found[0].start())]
    values = []
    for field in MODE_FIELDS:
        got = re.findall(r'\.' + field + r'\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*,', body)
        if len(got) != 1:
            fail(f'imgsensor_info.{name}.{field} has {len(got)} assignments')
        values.append(int(got[0], 0))
    return tuple(values)


def function_body(text, name):
    found = list(re.finditer(r'^static int ' + re.escape(name) + r'\([^;{}]*\)\s*\{', text, re.M))
    if len(found) != 1:
        fail(f'{name} has {len(found)} definitions')
    start = text.index('{', found[0].start())
    return text[start + 1:closing(text, found[0].start()) - 1]


def shape_of(body, table):
    text = re.sub(r'/\*.*?\*/', ' ', body, flags=re.S)
    text = re.sub(r'LOG_INF\([^;]*\);', ' ', text, flags=re.S)
    text = text.replace(table, 'TABLE')
    return re.sub(r'\s+', ' ', text).strip()


def program(text, name, seen=()):
    if name in seen:
        fail(f'{name} delegates in a cycle')
    body = function_body(text, name)
    tables = re.findall(r'imx766_seq_write_cmos_sensor\(\s*(imx766_\w+),', body)
    delegate = re.findall(r'return\s+(\w+_setting)\(\)\s*;', body)
    if tables and delegate:
        fail(f'{name} both writes a table and delegates')
    if delegate:
        if len(delegate) != 1:
            fail(f'{name} delegates {len(delegate)} times')
        return program(text, delegate[0], seen + (name,))
    if len(tables) != 1:
        fail(f'{name} writes {len(tables)} register tables')
    return tables[0], shape_of(body, tables[0])


def table_values(text, name):
    start = text.index('static kal_uint16 ' + name + '[] = {')
    body = text[text.index('{', start) + 1:text.index('\n};', start)]
    return tuple(int(token, 0) for token in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', body))


def check(text, ois_text):
    effective = imgsensor_scalar(text, 'current_ae_effective_frame')
    if effective < 1:
        fail('current_ae_effective_frame must be at least 1')
    for name in ('ae_shut_delay_frame', 'ae_sensor_gain_delay_frame'):
        if scalar(text, name) != 0:
            fail(f'{name} must stay 0 so shutter and gain land on the same frame')
    if scalar(text, 'ae_ispGain_delay_frame') != effective:
        fail('ae_ispGain_delay_frame must equal current_ae_effective_frame')
    if scalar(text, 'frame_time_delay_frame') != effective:
        fail('frame_time_delay_frame must equal current_ae_effective_frame')

    groups = {}
    for mode, field, setting in SCENARIOS:
        delay = scalar(text, field)
        if delay != EXPECTED[mode]:
            fail(f'{field} is {delay}, expected {EXPECTED[mode]}')
        if delay < effective:
            fail(f'{field} is {delay}, below the {effective} frame sensor AE latency')
        table, shape = program(text, setting)
        signature = (table_values(text, table), shape, mode_signature(text, mode))
        groups.setdefault(signature, []).append((mode, field, delay))

    shared = 0
    for members in groups.values():
        delays = {delay for _, _, delay in members}
        if len(delays) != 1:
            names = ', '.join(f'{field}={delay}' for _, field, delay in members)
            fail('scenarios with an identical register program disagree: ' + names)
        if len(members) > 1:
            shared += 1

    if not shared:
        fail('no scenario shares a register program, the grouping rule proves nothing')

    boot = re.findall(r'^static unsigned int boot_delay_ms = (\d+);', ois_text, re.M)
    if len(boot) != 1:
        fail(f'ois_mindone boot_delay_ms has {len(boot)} definitions')
    if int(boot[0]) < OIS_FLOOR_MS:
        fail(f'ois_mindone boot_delay_ms {boot[0]} is below the {OIS_FLOOR_MS} ms '
             'measured 0x5a30 readiness floor')
    return len(groups), shared


def main():
    parser = argparse.ArgumentParser(
        description='Check that IMX766 scenarios running an identical register program declare the same '
                    'mode-entry delay_frame, that no delay_frame drops below the sensor AE latency, and '
                    'that the OIS cold-boot delay stays above its measured readiness floor')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    tree = args.tree.resolve()
    text = (tree / SOURCE).read_text(encoding='utf-8')
    ois_text = (tree / OIS).read_text(encoding='utf-8')
    try:
        groups, shared = check(text, ois_text)
    except Failed as error:
        raise SystemExit(f'{CHECK}: FAIL: {error}')
    for label, (old, new) in MUTANTS:
        target, other = (text, ois_text)
        if old not in target:
            raise SystemExit(f'{CHECK}: mutant {label} anchor missing')
        if target.count(old) != 1:
            raise SystemExit(f'{CHECK}: mutant {label} anchor matched {target.count(old)} times')
        try:
            check(target.replace(old, new, 1), other)
        except Failed:
            continue
        raise SystemExit(f'{CHECK}: mutant {label} survived')
    print('PASS %s: %d register programs over %d scenarios, %d shared program group(s) agree, '
          'AE latency floor held, OIS boot floor held, %d mutants caught'
          % (CHECK, groups, len(SCENARIOS), shared, len(MUTANTS)))


if __name__ == '__main__':
    main()

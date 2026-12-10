# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re

CHECK = 'lvts-trip-wiring'
SOURCES = {
    'base': 'mindone/dts/mindone.dts',
    'overlay': 'mindone/dts/mindone-overlay.dtso',
    'soc': 'mindone/dts/mt6789-security.dtsi',
    'cpu': 'mindone/dts/mt6789.dtsi',
    'gpu': 'mindone/dts/mt6789-gpu.dtsi',
    'driver': 'mindone/modules/mtk_lvts_thermal_ack/lvts_thermal.c',
    'gpufreq': 'mindone/modules/mtk_gpufreq_mt6789/gpufreq_mt6789.c',
}
SENSOR_SLOTS = 4
AGGREGATE_SENSOR = 0
IPA_ZONE = 'ap_ntc'
IPA_ACTORS = ('cpu0', 'cpu6', 'gpufreq')
IPA_PASSIVE_TRIPS = 2
POWER_ACTOR_OPS = ('get_requested_power', 'state2power', 'power2state')
GOVERNED_TYPES = ('passive', 'active')
MUTANTS = (
    ('aggregate-zone-loses-its-polling', 'base',
     ('soc_max {\n\t\t\tpolling-delay = <1000>;', 'soc_max {\n\t\t\tpolling-delay = <0>;')),
    ('cpu-big1-loses-passive-polling', 'base',
     ('cpu_big1 {\n\t\t\tpolling-delay = <0>;\n\t\t\tpolling-delay-passive = <250>;',
      'cpu_big1 {\n\t\t\tpolling-delay = <0>;\n\t\t\tpolling-delay-passive = <0>;')),
    ('cpu-big1-trip-above-its-siblings', 'base',
     ('cpu_big1_passive: trip-point@0 {\n\t\t\t\t\ttemperature = <80000>;',
      'cpu_big1_passive: trip-point@0 {\n\t\t\t\t\ttemperature = <84000>;')),
    ('throttling-trip-stops-being-passive', 'base',
     ('cpu_big1_passive: trip-point@0 {\n\t\t\t\t\ttemperature = <80000>;\n'
      '\t\t\t\t\thysteresis = <5000>;\n\t\t\t\t\ttype = "passive";',
      'cpu_big1_passive: trip-point@0 {\n\t\t\t\t\ttemperature = <80000>;\n'
      '\t\t\t\t\thysteresis = <5000>;\n\t\t\t\t\ttype = "hot";')),
    ('critical-above-the-silicon-reboot', 'base',
     ('soc_max_crit: trip-point@1 {\n\t\t\t\t\ttemperature = <0x1bb5c>;',
      'soc_max_crit: trip-point@1 {\n\t\t\t\t\ttemperature = <0x1d4c0>;')),
    ('second-critical-trip', 'base',
     ('cpu_big1_hot: trip-point@1 {\n\t\t\t\t\ttemperature = <105000>;\n'
      '\t\t\t\t\thysteresis = <2000>;\n\t\t\t\t\ttype = "hot";',
      'cpu_big1_hot: trip-point@1 {\n\t\t\t\t\ttemperature = <105000>;\n'
      '\t\t\t\t\thysteresis = <2000>;\n\t\t\t\t\ttype = "critical";')),
    ('lvts-node-loses-its-irq', 'soc',
     ('\t\tinterrupts = <GIC_SPI 201 IRQ_TYPE_LEVEL_HIGH 0>;\n', '')),
    ('set-trips-removed-from-ops', 'driver',
     ('\t.set_trips = lvts_set_trips,\n', '')),
    ('set-trips-added-to-aggregate-ops', 'driver',
     ('static const struct thermal_zone_device_ops lvts_soc_max_ops = {\n'
      '\t.get_temp = lvts_soc_max_get_temp,',
      'static const struct thermal_zone_device_ops lvts_soc_max_ops = {\n'
      '\t.set_trips = lvts_set_trips,\n'
      '\t.get_temp = lvts_soc_max_get_temp,')),
    ('window-widened-to-loosest-sibling', 'driver',
     ('if (lvts_ctrl->sensors[i].high_thresh < high)', 'if (lvts_ctrl->sensors[i].high_thresh > high)')),
    ('unconfigured-sensor-joins-the-window', 'driver',
     ('\t\tif (lvts_ctrl->sensors[i].high_thresh == INT_MIN)\n\t\t\tcontinue;\n', '')),
    ('resume-forgets-the-irq-mask', 'driver',
     ('\t\t\t\twritel(min_t(u32, raw_high, 0x7FFF), LVTS_OFFSETH(ctrl->base));\n'
      '\t\t\t\tlvts_update_irq_mask(ctrl);\n',
      '\t\t\t\twritel(min_t(u32, raw_high, 0x7FFF), LVTS_OFFSETH(ctrl->base));\n')),
    ('silicon-reboot-disarmed', 'driver',
     ('\t.hw_reboot_trip_point = LVTS_MT6789_HW_REBOOT_TEMP,\n', '')),
    ('fifth-sensor-in-one-controller', 'driver',
     ('\t\t\t{ .dt_id = 13, .cal_offsets = { 28, 29, 0 } },\n\t\t},\n\t\tVALID_SENSOR_MAP(1, 0, 0, 0),',
      '\t\t\t{ .dt_id = 13, .cal_offsets = { 28, 29, 0 } },\n\t\t},\n\t\tVALID_SENSOR_MAP(1, 1, 1, 1),')),
    ('ipa-loses-sustainable-power', 'base',
     ('\t\t\tsustainable-power = <1200>;\n', '')),
    ('ipa-switch-on-above-target', 'base',
     ('ap_ntc_switch_on: trip-point@1 {\n\t\t\t\t\ttemperature = <48000>;',
      'ap_ntc_switch_on: trip-point@1 {\n\t\t\t\t\ttemperature = <58000>;')),
    ('ipa-hal-trip-becomes-a-third-passive', 'base',
     ('\t\t\t\thot {\n\t\t\t\t\ttemperature = <46000>;\n\t\t\t\t\thysteresis = <1000>;\n'
      '\t\t\t\t\ttype = "hot";',
      '\t\t\t\thot {\n\t\t\t\t\ttemperature = <46000>;\n\t\t\t\t\thysteresis = <1000>;\n'
      '\t\t\t\t\ttype = "passive";')),
    ('ipa-zone-stops-polling', 'base',
     ('ap_ntc: ap_ntc {\n\t\t\tpolling-delay = <1000>;', 'ap_ntc: ap_ntc {\n\t\t\tpolling-delay = <0>;')),
    ('gpu-actor-loses-state2power', 'gpufreq',
     ('\t.state2power = __gpufreq_cooling_state2power,\n', '')),
)


def fail(message):
    raise SystemExit(f'{CHECK}: {message}')


def split_node(body):
    properties, children = {}, {}
    index, length = 0, len(body)
    while index < length:
        if body[index] in ' \t\r\n;':
            index += 1
            continue
        if body.startswith('/*', index):
            index = body.index('*/', index) + 2
            continue
        if body.startswith('//', index):
            index = body.find('\n', index)
            if index < 0:
                break
            continue
        end, depth = index, 0
        while end < length:
            if body[end] == '"':
                end = body.index('"', end + 1)
            elif body[end] == '{':
                depth += 1
            elif body[end] == '}':
                depth -= 1
                if depth == 0:
                    end += 1
                    break
            elif body[end] == ';' and depth == 0:
                break
            end += 1
        chunk = body[index:end].strip()
        index = end + 1
        if not chunk:
            continue
        if chunk.endswith('}'):
            head, _, inner = chunk.partition('{')
            label, _, plain = head.strip().rpartition(':')
            children[(label or plain).strip()] = inner[:inner.rindex('}')]
        elif '=' in chunk:
            name, _, value = chunk.partition('=')
            properties[name.strip()] = value.strip()
        else:
            properties[chunk] = ''
    return properties, children


def node_body(text, header):
    found = list(re.finditer(header, text))
    if len(found) != 1:
        fail(f'{len(found)} matches for node header {header!r}')
    start = text.index('{', found[0].start())
    depth = 0
    for index in range(start, len(text)):
        if text[index] == '{':
            depth += 1
        elif text[index] == '}':
            depth -= 1
            if depth == 0:
                return text[start + 1:index]
    fail(f'unbalanced braces in node {header!r}')


def cells(value):
    if value is None:
        return []
    return [int(token, 0) for token in re.findall(r'(?<![\w$])(0x[0-9a-fA-F]+|\d+)', value)]


def one_cell(properties, name, owner):
    got = cells(properties.get(name))
    if len(got) != 1:
        fail(f'{owner} has {len(got)} cells in {name}, expected one')
    return got[0]


def read_zone(body):
    properties, children = split_node(body)
    zone = {'props': properties, 'trips': {}, 'maps': []}
    add_trips(zone, children.get('trips'))
    add_maps(zone, children.get('cooling-maps'))
    return zone


def add_trips(zone, trips_body):
    if trips_body is None:
        return
    for name, body in split_node(trips_body)[1].items():
        properties = split_node(body)[0]
        if name in zone['trips']:
            fail(f'trip {name} declared twice')
        zone['trips'][name] = {
            'name': name,
            'type': properties.get('type', '').strip('"'),
            'temperature': one_cell(properties, 'temperature', f'trip {name}'),
            'hysteresis': one_cell(properties, 'hysteresis', f'trip {name}'),
        }


def add_maps(zone, maps_body):
    if maps_body is None:
        return
    for name, body in split_node(maps_body)[1].items():
        properties = split_node(body)[0]
        target = re.findall(r'&([a-zA-Z0-9_]+)', properties.get('trip') or '')
        actors = re.findall(r'&([a-zA-Z0-9_]+)', properties.get('cooling-device') or '')
        if len(target) != 1:
            fail(f'cooling map {name} names {len(target)} trips')
        zone['maps'].append({'trip': target[0], 'actors': actors})


def zones_of(sources):
    zones = {name: read_zone(body) for name, body in
             split_node(node_body(sources['base'], r'thermal_zones:\s*thermal-zones\s*\{'))[1].items()}
    for name, body in split_node(node_body(sources['overlay'], r'&thermal_zones\s*\{'))[1].items():
        properties, children = split_node(body)
        if name not in zones:
            zones[name] = read_zone(body)
            continue
        if set(properties) - {'status'}:
            fail(f'the overlay rewrites properties of zone {name}: {sorted(properties)}')
        if set(children) - {'trips', 'cooling-maps'}:
            fail(f'the overlay adds unexpected children to zone {name}: {sorted(children)}')
        add_trips(zones[name], children.get('trips'))
        add_maps(zones[name], children.get('cooling-maps'))
    return zones


def controllers(driver):
    table = node_body(driver, r'static const struct lvts_ctrl_data mt6789_lvts_data_ctrl\[\]\s*=\s*')
    out = []
    for entry in re.finditer(r'\{\s*\.lvts_sensor = \{(.*?)\},\s*VALID_SENSOR_MAP\(([^)]*)\)', table, re.S):
        ids = [int(token) for token in re.findall(r'\.dt_id\s*=\s*(\d+)', entry.group(1))]
        valid = [token.strip() for token in entry.group(2).split(',')]
        if len(valid) != SENSOR_SLOTS:
            fail(f'controller {len(out)} declares {len(valid)} sensor slots, hardware has {SENSOR_SLOTS}')
        slots = {}
        for slot, flag in enumerate(valid):
            if flag == '0':
                continue
            if slot >= len(ids):
                fail(f'controller {len(out)} marks slot {slot} valid but lists only {len(ids)} sensors')
            slots[ids[slot]] = slot
        out.append(slots)
    if not out:
        fail('no mt6789 LVTS controller table found')
    return out


def check_driver(driver):
    ops = node_body(driver, r'static const struct thermal_zone_device_ops lvts_ops\s*=\s*')
    aggregate = node_body(driver, r'static const struct thermal_zone_device_ops lvts_soc_max_ops\s*=\s*')
    if '.set_trips' not in ops:
        fail('lvts_ops lost .set_trips, so every polling-delay = <0> zone would stop updating')
    if '.set_trips' in aggregate:
        fail('lvts_soc_max_ops gained .set_trips, but the aggregate zone has no threshold registers')
    if 'high_thresh < high' not in driver or 'low_thresh > low' not in driver:
        fail('lvts_recalc_thresh no longer narrows the shared window to the tightest sibling')
    if 'high_thresh == INT_MIN' not in driver:
        fail('lvts_recalc_thresh no longer skips sensors that have no configured trip')
    if 'lvts_update_irq_mask(ctrl)' not in driver:
        fail('lvts_resume no longer restores the interrupt mask that lvts_irq_init cleared')
    reboot = re.findall(r'#define LVTS_MT6789_HW_REBOOT_TEMP\s+(\d+)', driver)
    if len(reboot) != 1 or '.hw_reboot_trip_point = LVTS_MT6789_HW_REBOOT_TEMP,' not in driver:
        fail('the MT6789 silicon reboot trip point is no longer armed')
    return int(reboot[0])


def governed(zone):
    acting = {name for entry in zone['maps'] for name in [entry['trip']] if entry['actors']}
    out = [trip for trip in zone['trips'].values()
           if trip['name'] in acting or trip['type'] == 'critical']
    return sorted(out, key=lambda trip: trip['temperature'])


def audit(sources):
    lines = []
    lvts = split_node(node_body(sources['soc'], r'lvts:\s*lvts@1100[Bb]000\s*\{'))[0]
    if not cells(lvts.get('interrupts')):
        fail('the LVTS node has no interrupts property, so no zone can be interrupt-driven')
    if cells(lvts.get('#thermal-sensor-cells')) != [1]:
        fail('the LVTS node must keep #thermal-sensor-cells = <1>')

    silicon = check_driver(sources['driver'])
    slots = controllers(sources['driver'])
    zones = zones_of(sources)
    owners, critical = {}, []

    for name, zone in sorted(zones.items()):
        reference = zone['props'].get('thermal-sensors') or ''
        if 'lvts' not in reference:
            continue
        sensor = one_cell(zone['props'], 'thermal-sensors', f'zone {name}')
        delay = one_cell(zone['props'], 'polling-delay', f'zone {name}')
        passive_delay = one_cell(zone['props'], 'polling-delay-passive', f'zone {name}')
        acts = governed(zone)
        critical += [trip for trip in zone['trips'].values() if trip['type'] == 'critical']
        shown = ', '.join(f"{trip['type']}@{trip['temperature']}"
                          for trip in sorted(zone['trips'].values(), key=lambda t: t['temperature']))

        if sensor == AGGREGATE_SENSOR:
            if delay <= 0:
                fail(f'zone {name} reads the aggregate sensor, whose ops cannot program a window; '
                     'it must keep a non-zero polling-delay')
            if not any(trip['type'] == 'critical' for trip in zone['trips'].values()):
                fail(f'zone {name} must own the critical trip that shuts the device down')
            lines.append(f'{name:12s} sensor {sensor:2d} aggregate     polled {delay} ms   {shown}')
            continue

        found = [(index, ctrl[sensor]) for index, ctrl in enumerate(slots) if sensor in ctrl]
        if len(found) != 1:
            fail(f'zone {name} uses LVTS sensor {sensor}, which {len(found)} controllers claim')
        controller, slot = found[0]
        if not 0 <= slot < SENSOR_SLOTS:
            fail(f'zone {name} sits in controller slot {slot}, which has no OFFSETH interrupt-enable bit')

        if acts and delay == 0:
            if acts[0]['type'] not in GOVERNED_TYPES:
                fail(f'zone {name} has no polling and its lowest acting trip is {acts[0]["type"]!r}; '
                     'only a passive or active trip arms the passive poll that a governor needs to ramp')
            if passive_delay <= 0:
                fail(f'zone {name} has no polling and no passive polling, so its governor would see '
                     f'{acts[0]["type"]}@{acts[0]["temperature"]} once and never ramp or release it')
        if acts:
            owners.setdefault(controller, []).append((name, acts[0]['temperature']))
        lines.append(f'{name:12s} sensor {sensor:2d} ctrl {controller} slot {slot}   '
                     f'polled {delay} ms, passive {passive_delay} ms   {shown}')

    if len(critical) != 1:
        fail(f'{len(critical)} critical trips across the LVTS zones; exactly one must gate shutdown')
    if critical[0]['temperature'] > silicon:
        fail(f'the critical trip at {critical[0]["temperature"]} is above the silicon reboot point '
             f'{silicon}, so the hardware resets before software can shut down')

    for controller, members in sorted(owners.items()):
        if len({temperature for _, temperature in members}) > 1:
            fail(f'controller {controller} shares one OFFSETH across '
                 + ', '.join(f'{name}@{temperature}' for name, temperature in members)
                 + '; the looser sibling would stay interrupt-masked until the tighter one trips')
        lines.append(f'ctrl {controller} arms {len(members)} zone(s) at '
                     f'{members[0][1]} mC: ' + ', '.join(name for name, _ in members))

    audit_ipa(sources, zones, lines)
    return lines


def audit_ipa(sources, zones, lines):
    if IPA_ZONE not in zones:
        fail(f'the {IPA_ZONE} skin zone is gone; nothing drives the power allocator')
    zone = zones[IPA_ZONE]
    power = cells(zone['props'].get('sustainable-power'))
    if len(power) != 1:
        fail(f'{IPA_ZONE} lost sustainable-power; the power allocator would have to estimate it')
    if one_cell(zone['props'], 'polling-delay', f'zone {IPA_ZONE}') <= 0:
        fail(f'{IPA_ZONE} must stay polled; its thermistor sensor has no set_trips')
    passive = sorted((trip for trip in zone['trips'].values() if trip['type'] in GOVERNED_TYPES),
                     key=lambda trip: trip['temperature'])
    if len(passive) != IPA_PASSIVE_TRIPS:
        fail(f'{IPA_ZONE} has {len(passive)} passive trips, expected {IPA_PASSIVE_TRIPS}: the power '
             'allocator takes the lowest as switch-on and the highest as its control temperature')
    acting = [entry for entry in zone['maps'] if entry['actors']]
    if len(acting) != 1:
        fail(f'{IPA_ZONE} has {len(acting)} cooling maps with actors, expected one on the control trip')
    if acting[0]['trip'] != passive[-1]['name']:
        fail(f'{IPA_ZONE} binds its actors to {acting[0]["trip"]} but the power allocator controls on '
             f'{passive[-1]["name"]}, the highest passive trip, and allocates power only to actors '
             'bound there')
    if passive[0]['temperature'] >= passive[-1]['temperature']:
        fail(f'{IPA_ZONE} switch-on trip {passive[0]["temperature"]} is not below the control '
             f'temperature {passive[-1]["temperature"]}')
    if sorted(acting[0]['actors']) != sorted(IPA_ACTORS):
        fail(f'{IPA_ZONE} control trip binds {sorted(acting[0]["actors"])}, expected '
             f'{sorted(IPA_ACTORS)}; power_allocator_bind refuses a non-power actor there')

    cooling = node_body(sources['gpufreq'],
                        r'static const struct thermal_cooling_device_ops g_cooling_ops\s*=\s*')
    for op in POWER_ACTOR_OPS:
        if f'.{op} =' not in cooling:
            fail(f'the gpufreq cooling device lost .{op}; power_allocator_bind would fail with -EINVAL')
    for actor in ('cpu0', 'cpu6'):
        node = split_node(node_body(sources['cpu'], actor + r':\s*cpu@[0-9a-f]+\s*\{'))[0]
        if cells(node.get('#cooling-cells')) != [2]:
            fail(f'{actor} is not a two-cell cooling device any more')
        if 'performance' not in (node.get('performance-domains') or ''):
            fail(f'{actor} lost its performance domain, so mediatek-cpufreq-hw registers no energy '
                 'model and cpufreq cooling stops reporting power')
    gpu = split_node(node_body(sources['gpu'], r'gpufreq:\s*gpufreq\s*\{'))[0]
    if cells(gpu.get('#cooling-cells')) != [2]:
        fail('the gpufreq node is not a two-cell cooling device any more')
    lines.append(f'{IPA_ZONE:12s} thermistor      polled '
                 f'{one_cell(zone["props"], "polling-delay", IPA_ZONE)} ms   '
                 f'sustainable {power[0]} mW   switch-on@{passive[0]["temperature"]} '
                 f'control@{passive[-1]["temperature"]}   ' + ', '.join(sorted(acting[0]['actors'])))


def main():
    parser = argparse.ArgumentParser(
        description='Prove every MT6789 LVTS zone that gave up polling still has a hardware interrupt '
                    'that can reach the trips which actually throttle or shut down, and that the '
                    'polled shutdown and power-allocator paths behind it stay wired')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    tree = args.tree.resolve()
    sources = {key: (tree / path).read_text(encoding='utf-8') for key, path in SOURCES.items()}
    report = audit(sources)
    for index, (label, key, (old, new)) in enumerate(MUTANTS):
        if sources[key].count(old) != 1:
            fail(f'mutant {label} anchor matched {sources[key].count(old)} times in {SOURCES[key]}')
        mutated = dict(sources)
        mutated[key] = sources[key].replace(old, new, 1)
        try:
            audit(mutated)
        except SystemExit:
            continue
        fail(f'mutant {label} survived')
    for line in report:
        print(line)
    print('PASS %s: %d zones and controllers mapped, %d mutants caught'
          % (CHECK, len(report), len(MUTANTS)))


if __name__ == '__main__':
    main()

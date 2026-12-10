# SPDX-License-Identifier: GPL-2.0
# SPDX-FileCopyrightText: 2026 The LineageOS Project
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

CHECK = 'eta-sec-pinctrl'
SOURCE = 'mindone/modules/eta6965_charger/eta6965_charger.c'
DTS = 'mindone/dts/mindone.dts'
DTSO = 'mindone/dts/mindone-overlay.dtso'
FLAGS = ['cc', '-std=gnu11', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
         '-Wno-unused-parameter', '-Wno-sign-compare',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all']

STUBS = r'''
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define EPROBE_DEFER 517
#define GFP_KERNEL 0
#define DL_DEV_DRIVER_BOUND 2
#define DL_FLAG_AUTOREMOVE_CONSUMER 1
#define MAX_ERRNO 4095
#define IS_ERR_VALUE(x) ((unsigned long)(void *)(x) >= (unsigned long)-MAX_ERRNO)
#define ERR_PTR(err) ((void *)(long)(err))
#define PTR_ERR(ptr) ((long)(ptr))
#define IS_ERR(ptr) IS_ERR_VALUE((unsigned long)(ptr))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define READ_ONCE(x) (x)
#define MODULE_DEVICE_TABLE(t, n)
#define dev_err(d, ...) ((void)(d))
#define dev_warn(d, ...) ((void)(d))
#define dev_info(d, ...) ((void)(d))
#define DEFINE_MUTEX(name) struct mutex name = { 0 }

struct mutex { int locked; };
static void mutex_lock(struct mutex *m) { assert(!m->locked); m->locked = 1; }
static void mutex_unlock(struct mutex *m) { assert(m->locked); m->locked = 0; }

struct dev_links_info { int status; };
struct device {
	void *drvdata;
	const void *match_data;
	bool bound;
	int refcount;
	int locked;
	struct dev_links_info links;
};
struct platform_device { struct device dev; };
struct i2c_client { void *data; };
struct delayed_work { int dummy; };
struct wakeup_source { int dummy; };
struct pinctrl { int id; };
struct pinctrl_state { const char *name; };
struct regulator_dev { int id; };
struct power_supply { int id; };
struct power_supply_desc { int id; };
struct regulator_desc { int id; };
struct power_supply_config {
	void *fwnode;
	char **supplied_to;
	size_t num_supplicants;
	void *drv_data;
};
struct regulator_config { struct device *dev; };
struct of_device_id { const char *compatible; const void *data; };
struct charger_device { void *drvdata; };
struct charger_ops {
	int (*enable)(struct charger_device *, bool);
	int (*enable_chip)(struct charger_device *, bool);
	int (*send_ta_current_pattern)(struct charger_device *, bool);
	int (*is_enabled)(struct charger_device *, bool *);
	int (*is_chip_enabled)(struct charger_device *, bool *);
	int (*is_charging_done)(struct charger_device *, bool *);
	int (*plug_in)(struct charger_device *);
	int (*plug_out)(struct charger_device *);
	int (*get_charging_current)(struct charger_device *, u32 *);
	int (*set_charging_current)(struct charger_device *, u32);
	int (*get_constant_voltage)(struct charger_device *, u32 *);
	int (*set_constant_voltage)(struct charger_device *, u32);
	int (*get_input_current)(struct charger_device *, u32 *);
	int (*set_input_current)(struct charger_device *, u32);
	int (*get_eoc_current)(struct charger_device *, u32 *);
	int (*set_eoc_current)(struct charger_device *, u32);
	int (*set_mivr)(struct charger_device *, u32);
	int (*get_mivr)(struct charger_device *, u32 *);
	int (*run_aicl)(struct charger_device *, u32 *);
	int (*kick_wdt)(struct charger_device *);
	int (*enable_termination)(struct charger_device *, bool);
	int (*enable_safety_timer)(struct charger_device *, bool);
	int (*is_safety_timer_enabled)(struct charger_device *, bool *);
	int (*enable_otg)(struct charger_device *, bool);
	int (*set_boost_current_limit)(struct charger_device *, u32);
	int (*dump_registers)(struct charger_device *);
	int (*event)(struct charger_device *, u32, u32);
};

enum { ETA_OP_ENABLE = 1, ETA_OP_IS_ENABLED = 2 };

static struct power_supply_desc eta6965_psy_desc;
static struct regulator_desc eta6965_otg_vbus_desc;
static char *eta6965_supplied_to[] = { "mtk-master-charger" };

static int eta_op_send_ta_current_pattern(struct charger_device *d, bool b) { (void)d; (void)b; return 0; }
static int eta_op_is_charging_done(struct charger_device *d, bool *b) { (void)d; *b = false; return 0; }
static int eta_op_plug_in(struct charger_device *d) { (void)d; return 0; }
static int eta_op_plug_out(struct charger_device *d) { (void)d; return 0; }
static int eta_op_get_ichg(struct charger_device *d, u32 *v) { (void)d; *v = 0; return 0; }
static int eta_op_set_ichg(struct charger_device *d, u32 v) { (void)d; (void)v; return 0; }
static int eta_op_get_cv(struct charger_device *d, u32 *v) { (void)d; *v = 0; return 0; }
static int eta_op_set_cv(struct charger_device *d, u32 v) { (void)d; (void)v; return 0; }
static int eta_op_get_iinlim(struct charger_device *d, u32 *v) { (void)d; *v = 0; return 0; }
static int eta_op_set_iinlim(struct charger_device *d, u32 v) { (void)d; (void)v; return 0; }
static int eta_op_get_eoc_current(struct charger_device *d, u32 *v) { (void)d; *v = 0; return 0; }
static int eta_op_set_eoc_current(struct charger_device *d, u32 v) { (void)d; (void)v; return 0; }
static int eta_op_set_mivr(struct charger_device *d, u32 v) { (void)d; (void)v; return 0; }
static int eta_op_get_mivr(struct charger_device *d, u32 *v) { (void)d; *v = 0; return 0; }
static int eta_op_run_aicl(struct charger_device *d, u32 *v) { (void)d; *v = 0; return 0; }
static int eta_op_kick_wdt(struct charger_device *d) { (void)d; return 0; }
static int eta_op_enable_term(struct charger_device *d, bool b) { (void)d; (void)b; return 0; }
static int eta_op_enable_safety_timer(struct charger_device *d, bool b) { (void)d; (void)b; return 0; }
static int eta_op_is_safety_timer_enabled(struct charger_device *d, bool *b) { (void)d; *b = false; return 0; }
static int eta_op_enable_otg(struct charger_device *d, bool b) { (void)d; (void)b; return 0; }
static int eta_op_set_boost_ilim(struct charger_device *d, u32 v) { (void)d; (void)v; return 0; }
static int eta_op_dump_registers(struct charger_device *d) { (void)d; return 0; }
static int eta_op_event(struct charger_device *d, u32 e, u32 a) { (void)d; (void)e; (void)a; return 0; }

static struct pinctrl mock_pinctrl = { 1 };
static struct pinctrl_state mock_low = { "psc_chg_en_low" };
static struct pinctrl_state mock_high = { "psc_chg_en_high" };
static struct power_supply mock_psy = { 1 };
static struct regulator_dev mock_rdev = { 1 };

static int mock_pinctrl_err;
static int mock_low_err;
static int mock_high_err;
static const char *mock_last_pin;
static int mock_pin_select_count;
static int mock_psy_reg_count;
static int mock_reg_reg_count;
static bool mock_reg01_en[2];
static int mock_select_err;
static int mock_logic_err;

static void *charger_get_data(struct charger_device *d) { return d->drvdata; }
static void *i2c_get_clientdata(struct i2c_client *c) { return c->data; }
static void *dev_get_drvdata(struct device *d) { return d->drvdata; }
static const void *device_get_match_data(struct device *d) { return d->match_data; }
static void *dev_fwnode(struct device *d) { return d; }
static struct device *get_device(struct device *d) { d->refcount++; return d; }
static void put_device(struct device *d) { assert(d->refcount > 0); d->refcount--; }
static bool device_trylock(struct device *d) { if (d->locked) return false; d->locked = 1; return true; }
static void device_unlock(struct device *d) { assert(d->locked); d->locked = 0; }
static bool device_is_bound(struct device *d) { return d->bound; }
static int device_link_add(struct device *c, struct device *s, u32 f) { (void)c; (void)s; (void)f; return 1; }
static void *kzalloc(size_t sz, int f) { (void)f; return calloc(1, sz); }
static void kfree(void *p) { free(p); }
static void platform_set_drvdata(struct platform_device *p, void *d) { p->dev.drvdata = d; }
static void *platform_get_drvdata(struct platform_device *p) { return p->dev.drvdata; }

static struct pinctrl *devm_pinctrl_get(struct device *d)
{
	(void)d;
	if (mock_pinctrl_err)
		return ERR_PTR(mock_pinctrl_err);
	return &mock_pinctrl;
}

static struct pinctrl_state *pinctrl_lookup_state(struct pinctrl *p, const char *name)
{
	(void)p;
	if (!strcmp(name, "psc_chg_en_low"))
		return mock_low_err ? ERR_PTR(mock_low_err) : &mock_low;
	if (!strcmp(name, "psc_chg_en_high"))
		return mock_high_err ? ERR_PTR(mock_high_err) : &mock_high;
	return ERR_PTR(-ENOENT);
}

static int pinctrl_select_state(struct pinctrl *p, struct pinctrl_state *s)
{
	assert(p != NULL && s != NULL);
	if (mock_select_err)
		return mock_select_err;
	mock_last_pin = s->name;
	mock_pin_select_count++;
	return 0;
}

static struct power_supply *power_supply_register(struct device *d, const struct power_supply_desc *desc,
						  const struct power_supply_config *cfg)
{
	(void)d; (void)desc; (void)cfg;
	mock_psy_reg_count++;
	return &mock_psy;
}
static void power_supply_unregister(struct power_supply *p) { (void)p; }
static void power_supply_changed(struct power_supply *p) { (void)p; }

static struct regulator_dev *regulator_register(struct device *d, const struct regulator_desc *desc,
						const struct regulator_config *cfg)
{
	(void)d; (void)desc; (void)cfg;
	mock_reg_reg_count++;
	return &mock_rdev;
}
static void regulator_unregister(struct regulator_dev *r) { (void)r; }

int mindone_eta_io_pin(void *context, u8 enabled);
struct eta6965_device;
static int eta6965_logic(struct eta6965_device *eta, u32 op, u32 arg, u32 *out);
'''

LOGIC_IMPL = r'''
static int eta6965_logic(struct eta6965_device *eta, u32 op, u32 arg, u32 *out)
{
	int idx = eta->is_secondary ? 1 : 0;

	if (op == ETA_OP_ENABLE) {
		if (mock_logic_err)
			return mock_logic_err;
		mutex_lock(&eta->lock);
		mock_reg01_en[idx] = arg != 0;
		mindone_eta_io_pin(eta, arg ? 1 : 0);
		mutex_unlock(&eta->lock);
		return 0;
	}
	if (op == ETA_OP_IS_ENABLED) {
		*out = mock_reg01_en[idx] ? 1 : 0;
		return 0;
	}
	return -EINVAL;
}
'''

TESTS = r'''
static const void *match_compat(const char *compat)
{
	const struct of_device_id *id;

	for (id = eta6965_plat_of_match; id->compatible; id++) {
		if (!strcmp(id->compatible, compat))
			return id->data;
	}
	return ERR_PTR(-ENOENT);
}

static void reset_mocks(void)
{
	mock_pinctrl_err = 0;
	mock_low_err = 0;
	mock_high_err = 0;
	mock_last_pin = NULL;
	mock_pin_select_count = 0;
	mock_psy_reg_count = 0;
	mock_reg_reg_count = 0;
	mock_reg01_en[0] = false;
	mock_reg01_en[1] = false;
	mock_select_err = 0;
	mock_logic_err = 0;
	g_eta6965 = NULL;
	g_eta6965_sec = NULL;
	eta6965_otg_binding = NULL;
	eta6965_sec_binding = NULL;
}

int main(void)
{
	struct device pri_dev = { .bound = true, .links = { .status = DL_DEV_DRIVER_BOUND } };
	struct device sec_dev = { .bound = true, .links = { .status = DL_DEV_DRIVER_BOUND } };
	struct eta6965_device pri = { .dev = &pri_dev, .is_secondary = false };
	struct eta6965_device sec = { .dev = &sec_dev, .is_secondary = true };
	struct charger_device sec_chg = { .drvdata = &sec };
	struct platform_device sec_pdev = { 0 };
	struct i2c_client pri_client = { .data = &pri };
	struct i2c_client sec_client = { .data = &sec };
	const void *mdata;
	int pin_selects;
	bool en = true;

	reset_mocks();
	pri_dev.drvdata = &pri;
	sec_dev.drvdata = &sec;

	mdata = match_compat("mediatek,eta6965_chg_sec");
	assert(!IS_ERR(mdata));
	assert((uintptr_t)mdata == 1);
	sec_pdev.dev.match_data = mdata;

	assert(eta6965_chg_ops.enable_chip == eta_op_enable_chip);
	assert(eta6965_chg_ops.is_chip_enabled == eta_op_is_chip_enabled);

	assert(eta6965_plat_probe(&sec_pdev) == -EPROBE_DEFER);

	g_eta6965 = &pri;
	g_eta6965_sec = &sec;

	assert(eta6965_chg_ops.is_chip_enabled(&sec_chg, &en) == 0 && !en);
	assert(eta6965_chg_ops.enable_chip(&sec_chg, true) == -ENODEV);

	mock_pinctrl_err = -EPROBE_DEFER;
	assert(eta6965_plat_probe(&sec_pdev) == -EPROBE_DEFER);
	assert(eta6965_sec_binding == NULL);

	mock_pinctrl_err = -ENOENT;
	assert(eta6965_plat_probe(&sec_pdev) == -ENODEV);
	assert(eta6965_sec_binding == NULL);

	mock_pinctrl_err = 0;
	mock_select_err = -EIO;
	assert(eta6965_plat_probe(&sec_pdev) == -EIO);
	assert(eta6965_sec_binding == NULL);
	assert(sec.pinctrl == NULL && sec.ce_high == NULL);
	assert(sec_dev.refcount == 0);

	mock_select_err = 0;
	assert(eta6965_plat_probe(&sec_pdev) == 0);
	assert(eta6965_sec_binding != NULL && eta6965_sec_binding->active);
	assert(eta6965_otg_binding == NULL);
	assert(mock_psy_reg_count == 0 && mock_reg_reg_count == 0);
	assert(pri.pinctrl == NULL && sec.pinctrl == &mock_pinctrl);
	assert(mock_pin_select_count == 1 && !strcmp(mock_last_pin, "psc_chg_en_high"));

	assert(eta6965_chg_ops.is_chip_enabled(&sec_chg, &en) == 0 && !en);
	assert(eta6965_chg_ops.enable_chip(&sec_chg, true) == 0);
	assert(mock_reg01_en[1] && !strcmp(mock_last_pin, "psc_chg_en_low"));
	assert(eta6965_chg_ops.is_chip_enabled(&sec_chg, &en) == 0 && en);

	assert(eta6965_chg_ops.enable_chip(&sec_chg, false) == 0);
	assert(!mock_reg01_en[1] && !strcmp(mock_last_pin, "psc_chg_en_high"));
	assert(eta6965_chg_ops.is_chip_enabled(&sec_chg, &en) == 0 && !en);

	assert(eta6965_chg_ops.enable_chip(&sec_chg, true) == 0);
	assert(!strcmp(mock_last_pin, "psc_chg_en_low"));

	pin_selects = mock_pin_select_count;
	eta6965_shutdown(&pri_client);
	assert(mock_pin_select_count == pin_selects);
	assert(mock_reg01_en[0] == false);
	assert(mock_reg01_en[1] && !strcmp(mock_last_pin, "psc_chg_en_low"));

	eta6965_shutdown(&sec_client);
	assert(!mock_reg01_en[1] && !strcmp(mock_last_pin, "psc_chg_en_high"));
	assert(sec.pinctrl == &mock_pinctrl);

	assert(eta6965_chg_ops.enable_chip(&sec_chg, true) == 0);
	assert(!strcmp(mock_last_pin, "psc_chg_en_low"));
	mock_logic_err = -ENODEV;
	eta6965_shutdown(&sec_client);
	mock_logic_err = 0;
	assert(mock_reg01_en[1] && !strcmp(mock_last_pin, "psc_chg_en_high"));

	eta6965_plat_remove(&sec_pdev);
	assert(!strcmp(mock_last_pin, "psc_chg_en_high"));
	assert(sec.pinctrl == NULL && eta6965_sec_binding == NULL);
	assert(sec_dev.refcount == 0);

	return 0;
}
'''

MUTATIONS = [
    ('drop sec compatible', '{ .compatible = "mediatek,eta6965_chg_sec", .data = (const void *)1 },', ''),
    ('drop is_chip_enabled op', '\t.is_chip_enabled\t= eta_op_is_chip_enabled,\n', ''),
    ('drop EPROBE_DEFER propagation', 'if (PTR_ERR(pinctrl) == -EPROBE_DEFER) {', 'if (0) {'),
    ('drop initial ce_high on sec bind',
     '\t\t\tif (is_sec) {\n\t\t\t\tret = pinctrl_select_state(pinctrl, high);\n',
     '\t\t\tif (0) {\n\t\t\t\tret = pinctrl_select_state(pinctrl, high);\n'),
    ('ignore ce_high select error', '\t\t\t\tif (ret) {\n', '\t\t\t\tif (0) {\n'),
    ('shutdown skips the secondary', 'if (!eta || !eta->is_secondary)', 'if (!eta || eta->is_secondary)'),
    ('shutdown drops the CE fallback', '\tret = mindone_eta_io_pin(eta, 0);\n', '\tret = 0;\n'),
]
DRIVER_REQUIRED = '\t.shutdown = eta6965_shutdown,\n'


def extract_block(text, start_pat, end_pat):
    s = text.index(start_pat)
    e = text.index(end_pat, s) + len(end_pat)
    return text[s:e]


def build_and_run(source, work, tag):
    structs = extract_block(source, 'struct eta6965_device {', 'static struct eta6965_platform *eta6965_sec_binding;')
    io_pin = extract_block(source, 'int mindone_eta_io_pin(', '\n}\n')
    en_ops = extract_block(source, 'static int eta_op_enable(', 'static int eta_op_plug_in(')
    en_ops = en_ops[:en_ops.rindex('static int eta_op_plug_in(')]
    en_ops = re.sub(r'static int eta_op_send_ta_current_pattern.*?^\}\n', '', en_ops, flags=re.S | re.M)
    chg_ops = extract_block(source, 'static const struct charger_ops eta6965_chg_ops = {', '\n};\n')
    shutdown = extract_block(source, 'static void eta6965_shutdown(', '\n}\n')
    plat = extract_block(source, 'static void eta6965_platform_release(', 'MODULE_DEVICE_TABLE(of, eta6965_plat_of_match);')
    c_src = '\n'.join([STUBS, structs, io_pin, LOGIC_IMPL, en_ops, chg_ops, shutdown, plat, TESTS])
    c_path = work / (tag + '.c')
    bin_path = work / tag
    c_path.write_text(c_src)
    comp = subprocess.run(FLAGS + [str(c_path), '-o', str(bin_path)], capture_output=True, text=True)
    if comp.returncode:
        return False, 'compile: ' + comp.stderr.strip().splitlines()[0]
    run = subprocess.run([str(bin_path)], capture_output=True, text=True)
    if run.returncode:
        return False, 'run: ' + (run.stderr.strip().splitlines()[-1] if run.stderr.strip() else str(run.returncode))
    return True, 'ok'


def check_dt(tree):
    dts = (tree / DTS).read_text()
    m = re.search(r'eta6965_chg_sec:\s*eta6965_chg_sec\s*\{(.*?)\n\t\};', dts, re.S)
    if not m:
        raise SystemExit(CHECK + ': eta6965_chg_sec node missing in ' + DTS)
    body = m.group(1)
    for req in ('compatible = "mediatek,eta6965_chg_sec";', 'charger_name = "secondary_chg";'):
        if req not in body:
            raise SystemExit(CHECK + ': missing DT prop in eta6965_chg_sec: ' + req)
    if 'usb-otg-vbus' in body:
        raise SystemExit(CHECK + ': secondary charger must not declare usb-otg-vbus')

    dtso = (tree / DTSO).read_text()
    mo = re.search(r'&eta6965_chg_sec\s*\{(.*?)\n\};', dtso, re.S)
    if not mo:
        raise SystemExit(CHECK + ': &eta6965_chg_sec overlay missing in ' + DTSO)
    ob = mo.group(1)
    for req in ('pinctrl-names = "psc_chg_en_low", "psc_chg_en_high";',
                'pinctrl-0 = <&chg_sec_en_low>;', 'pinctrl-1 = <&chg_sec_en_high>;'):
        if req not in ob:
            raise SystemExit(CHECK + ': &eta6965_chg_sec missing: ' + req)
    if '"default"' in ob:
        raise SystemExit(CHECK + ': &eta6965_chg_sec must not auto-select default pinctrl')
    m_low = re.search(r'chg_sec_en_low:\s*chg_sec_en_low\s*\{(.*?)\n\t\};', dtso, re.S)
    m_high = re.search(r'chg_sec_en_high:\s*chg_sec_en_high\s*\{(.*?)\n\t\};', dtso, re.S)
    if not m_low or 'pinmux = <0x9e00>;' not in m_low.group(1) or 'output-high;' not in m_low.group(1):
        raise SystemExit(CHECK + ': chg_sec_en_low missing GPIO158 output-high')
    if not m_high or 'pinmux = <0x9e00>;' not in m_high.group(1) or 'output-low;' not in m_high.group(1):
        raise SystemExit(CHECK + ': chg_sec_en_high missing GPIO158 output-low')


def main():
    parser = argparse.ArgumentParser(description='Verify eta6965_chg_sec GPIO158 pinctrl binding and chip enable ops.')
    parser.add_argument('tree', type=Path)
    args = parser.parse_args()
    tree = args.tree.resolve()
    check_dt(tree)
    source = (tree / SOURCE).read_text()
    driver = extract_block(source, 'static struct i2c_driver eta6965_driver = {', '\n};\n')
    if DRIVER_REQUIRED not in driver:
        raise SystemExit(CHECK + ': i2c_driver eta6965_driver must set .shutdown = eta6965_shutdown')
    with tempfile.TemporaryDirectory(prefix='eta-sec-') as d:
        work = Path(d)
        ok, msg = build_and_run(source, work, 'real')
        if not ok:
            raise SystemExit(CHECK + ': real driver failed: ' + msg)
        for idx, (label, old, new) in enumerate(MUTATIONS):
            if source.count(old) != 1:
                raise SystemExit(CHECK + ': mutation does not match once: ' + label)
            ok, _ = build_and_run(source.replace(old, new, 1), work, 'mut%d' % idx)
            if ok:
                raise SystemExit(CHECK + ': mutation survived: ' + label)
    print('PASS %s: DT + secondary pinctrl lifecycle + chip-enable ops + shutdown + %d mutations caught'
          % (CHECK, len(MUTATIONS)))


if __name__ == '__main__':
    main()

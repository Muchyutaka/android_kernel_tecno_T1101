// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

/*
 *
 * Filename:
 * ---------
 *    mtk_charger.c
 *
 * Project:
 * --------
 *   Android_Software
 *
 * Description:
 * ------------
 *   This Module defines functions of Battery charging
 *
 * Author:
 * -------
 * Wy Chuang
 *
 */
#include <linux/init.h>		/* For init/exit macros */
#include <linux/module.h>	/* For MODULE_ marcros  */
#include <linux/fs.h>
#include <mindone/compat-power-supply.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/spinlock.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/kdev_t.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/limits.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/wait.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/sched.h>
#include <linux/poll.h>
#include <linux/power_supply.h>
#include <linux/pm_wakeup.h>
#include <linux/time.h>
#include <linux/mutex.h>
#include <linux/kthread.h>
#include <linux/proc_fs.h>
#include <linux/platform_device.h>
#include <linux/seq_file.h>
#include <linux/scatterlist.h>
#include <linux/suspend.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/reboot.h>
#include "linux/mfd/mt6397/core.h"/* PMIC MFD core header */
#include <linux/regmap.h>
#include <linux/of_platform.h>

#include "mtk_charger.h"

int get_uisoc(struct mtk_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret;
//prize begin
#if 1
	struct power_supply *bms_psy = NULL;
	bms_psy = power_supply_get_by_name("bms");
	if (IS_ERR_OR_NULL(bms_psy)) {
		pr_debug("%s: no bms psy\n", __func__);
	}
	else{
		ret = power_supply_get_property(bms_psy,POWER_SUPPLY_PROP_CAPACITY, &prop);
		power_supply_put(bms_psy);
		ret = prop.intval;
		chr_debug("%s:%d\n", __func__,ret);
		return ret;
	}
#endif
//prize end
	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 50;
	} else {
		ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_CAPACITY, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_battery_voltage(struct mtk_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret;
//prize begin
#if 1
	struct power_supply *bms_psy = NULL;
	bms_psy = power_supply_get_by_name("bms");
	if (IS_ERR_OR_NULL(bms_psy)) {
		pr_debug("%s: no bms psy\n", __func__);
	}
	else{
		ret = power_supply_get_property(bms_psy,POWER_SUPPLY_PROP_VOLTAGE_NOW, &prop);
		power_supply_put(bms_psy);
		ret = prop.intval / 1000;
		chr_debug("%s:%d\n", __func__,ret);
		return ret;
	}
#endif
//prize end
	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 3999;
	} else {
		ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_VOLTAGE_NOW, &prop);
		ret = prop.intval / 1000;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_battery_temperature(struct mtk_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret = 0;
	int tmp_ret = 0;
	//drv huangjiwu 20231124 for cw2217  start
#if IS_ENABLED(CONFIG_BATTERY_CW2217)
	struct power_supply *bms_psy = NULL;
	bms_psy = power_supply_get_by_name("cw-bat");
	if (IS_ERR_OR_NULL(bms_psy)) {
		pr_debug("%s: no bms psy\n", __func__);
	}
	else{
		ret = power_supply_get_property(bms_psy,POWER_SUPPLY_PROP_TEMP, &prop);
		power_supply_put(bms_psy);
		if (!ret) {
			ret = prop.intval / 10;
			chr_debug("%s (cw-bat): %d\n", __func__, ret);
			return ret;
		}
	}
#endif
	//drv huangjiwu 20231124 for cw2217  end
	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 27;
	} else {
		tmp_ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_TEMP, &prop);
		if (tmp_ret) {
			chr_err("%s gauge TEMP read failed:%d\n",
				__func__, tmp_ret);
			ret = 27;
		} else
			ret = prop.intval / 10;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_battery_current(struct mtk_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret = 0;
	int tmp_ret = 0;
//prize begin
#if 1
	struct power_supply *bms_psy = NULL;
	bms_psy = power_supply_get_by_name("bms");
	if (IS_ERR_OR_NULL(bms_psy)) {
		pr_debug("%s: no bms psy\n", __func__);
	}
	else{
		ret = power_supply_get_property(bms_psy,POWER_SUPPLY_PROP_CURRENT_NOW, &prop);
		power_supply_put(bms_psy);
		ret = prop.intval / 1000;
		chr_debug("%s:%d\n", __func__,ret);
		return ret;
	}
#endif
//prize end

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 0;
	} else {
		tmp_ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_CURRENT_NOW, &prop);
		ret = prop.intval / 1000;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

static int get_pmic_vbus(struct mtk_charger *info, int *vchr)
{
	union power_supply_propval prop;
	static struct power_supply *chg_psy;
	int ret;


	//drv huangjiwu for pimc vbus start
#if IS_ENABLED(CONFIG_READ_PMIC_VBUS)
	static struct power_supply *batt_psy;

	if(batt_psy == NULL)
		batt_psy = power_supply_get_by_name("battery");

	if (IS_ERR_OR_NULL(batt_psy)) {
		pr_err("%s Couldn't get batt_psy\n", __func__);
	} else {
		ret = power_supply_get_property(batt_psy,
			POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT, &prop);
		if (ret < 0)
			return ret;
		if (prop.intval < 0)
			return -ERANGE;
		*vchr = prop.intval;
		chr_err("vbus:%s:%d\n", __func__, *vchr);

		return ret;
	}
#endif
	//drv huangjiwu for pimc vbus end

	if (chg_psy == NULL)
		chg_psy = power_supply_get_by_name("mtk_charger_type");
	if (IS_ERR_OR_NULL(chg_psy)) {
		chr_err("%s Couldn't get chg_psy\n", __func__);
		ret = chg_psy ? PTR_ERR(chg_psy) : -ENODEV;
	} else {
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_VOLTAGE_NOW, &prop);
	}
	if (ret < 0)
		return ret;
	if (prop.intval < 0)
		return -ERANGE;
	*vchr = prop.intval;

	chr_debug("%s vbus:%d\n", __func__,
		prop.intval);
	return ret;
}

int get_vbus(struct mtk_charger *info, int *vchr)
{
	int ret;
	int value;
	u32 primary;

	if (!info || !vchr)
		return -EINVAL;
	ret = charger_dev_get_vbus(info->chg1_dev, &primary);
	if (ret < 0) {
		ret = get_pmic_vbus(info, &value);
		if (ret < 0)
			return ret;
	} else {
		value = primary / 1000;
	}
	*vchr = value;
	return 0;
}
//prize begin
int get_ibat(struct mtk_charger *info)
{
	int ret = 0;
	//int ibat = 0;

	if (info == NULL)
		return -EINVAL;
	//ret = charger_dev_get_ibat(info->chg1_dev, &ibat);
	ret = get_battery_current(info);
	if (ret < 0){
		//chr_err("%s: get ibat failed: %d\n", __func__, ret);
	}
	
	return ret;
	
/*

    union power_supply_propval val = {0,};

    if (!pdpm->bms_psy) {
        pdpm->bms_psy = power_supply_get_by_name("bms");
        if (!pdpm->bms_psy) {
            return -ENODEV;
        }
    }

    ret = power_supply_get_property(pdpm->bms_psy, 
            POWER_SUPPLY_PROP_CURRENT_NOW, &val);
    if (!ret){
	
        pdpm->sw.ibat_curr= (int)(val.intval/1000);
	}


	return ibat / 1000;
*/	
}
//prize end

int get_ibus(struct mtk_charger *info)
{
	int ret = 0;
	int ibus = 0;

	if (info == NULL)
		return -EINVAL;
	ret = charger_dev_get_ibus(info->chg1_dev, &ibus);
	if (ret < 0) {
		static bool ibus_unsupported_logged;

		if (!ibus_unsupported_logged) {
			ibus_unsupported_logged = true;
			chr_err("%s: get ibus failed: %d (no input-current ADC on this board; not logged again)\n",
				__func__, ret);
		}
	}

	return ibus / 1000;
}

bool is_battery_exist(struct mtk_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret = 0;
	int tmp_ret = 0;

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 1;
	} else {
		tmp_ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_PRESENT, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

bool is_charger_exist(struct mtk_charger *info)
{
	union power_supply_propval prop;
	static struct power_supply *chg_psy;
	int ret;
	int tmp_ret = 0;

	chg_psy = info->chg_psy;

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s retry to get chg_psy\n", __func__);
		chg_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "charger");
		info->chg_psy = chg_psy;
	}

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		pr_notice("%s Couldn't get chg_psy\n", __func__);
		ret = 0;
	} else {
		tmp_ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_ONLINE, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_charger_type(struct mtk_charger *info)
{
	union power_supply_propval prop = {0};
	union power_supply_propval prop2 = {0};
	union power_supply_propval prop3 = {0};
	static struct power_supply *chg_psy;
	int ret;

	chg_psy = info->chg_psy;

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s retry to get chg_psy\n", __func__);
		chg_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev, "charger");
		info->chg_psy = chg_psy;
	}

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s Couldn't get chg_psy\n", __func__);
	} else {
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_ONLINE, &prop);

		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_TYPE, &prop2);

		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_USB_TYPE, &prop3);

		if (prop.intval == 0 ||
		    (prop2.intval == POWER_SUPPLY_TYPE_USB &&
		    prop3.intval == POWER_SUPPLY_USB_TYPE_UNKNOWN))
			prop2.intval = POWER_SUPPLY_TYPE_UNKNOWN;
	}

	chr_debug("%s online:%d type:%d usb_type:%d\n", __func__,
		prop.intval,
		prop2.intval,
		prop3.intval);

	return prop2.intval;
}

int get_usb_type(struct mtk_charger *info)
{
	union power_supply_propval prop = {0};
	union power_supply_propval prop2 = {0};
	static struct power_supply *chg_psy;
	int ret;

	chg_psy = info->chg_psy;

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s retry to get chg_psy\n", __func__);
		chg_psy = mindone_devm_power_supply_get_by_reference(&info->pdev->dev,
						       "charger");
		info->chg_psy = chg_psy;
	}
	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s Couldn't get chg_psy\n", __func__);
	} else {
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_ONLINE, &prop);
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_USB_TYPE, &prop2);
	}
	chr_debug("%s online:%d usb_type:%d\n", __func__,
		prop.intval,
		prop2.intval);
	return prop2.intval;
}

int get_charger_temperature(struct mtk_charger *info,
	struct charger_device *chg, int *temperature)
{
	int ret, tchg_min = 0, tchg_max = 0;

	if (!info || !temperature)
		return -EINVAL;
	if (IS_ERR_OR_NULL(chg))
		return chg ? PTR_ERR(chg) : -ENODATA;
	ret = charger_dev_get_temperature(chg, &tchg_min, &tchg_max);
	if (ret)
		return ret < 0 ? ret : -EIO;
	if (tchg_min > tchg_max)
		return -ERANGE;
	*temperature = ((s64)tchg_min + tchg_max) / 2;
	return 0;
}

int get_charger_charging_current(struct mtk_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int olduA = 0;

	if (info == NULL)
		return 0;
	ret = charger_dev_get_charging_current(chg, &olduA);
	if (ret < 0)
		chr_err("%s: get charging current failed: %d\n", __func__, ret);
	else
		ret = olduA;

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_charger_input_current(struct mtk_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int olduA = 0;

	if (info == NULL)
		return 0;
	ret = charger_dev_get_input_current(chg, &olduA);
	if (ret < 0)
		chr_err("%s: get input current failed: %d\n", __func__, ret);
	else
		ret = olduA;

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_charger_zcv(struct mtk_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int zcv = 0;

	if (info == NULL)
		return 0;

	ret = charger_dev_get_zcv(chg, &zcv);
	if (ret < 0)
		chr_err("%s: get charger zcv failed: %d\n", __func__, ret);
	else
		ret = zcv;
	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

#define PMIC_RG_VCDT_HV_EN_ADDR		0xb88
#define PMIC_RG_VCDT_HV_EN_MASK		0x1
#define PMIC_RG_VCDT_HV_EN_SHIFT	11

static void pmic_set_register_value(struct regmap *map,
	unsigned int addr,
	unsigned int mask,
	unsigned int shift,
	unsigned int val)
{
	regmap_update_bits(map,
		addr,
		mask << shift,
		val << shift);
}

unsigned int pmic_get_register_value(struct regmap *map,
	unsigned int addr,
	unsigned int mask,
	unsigned int shift)
{
	unsigned int value = 0;

	regmap_read(map, addr, &value);
	value =
		(value &
		(mask << shift))
		>> shift;
	return value;
}

int disable_hw_ovp(struct mtk_charger *info, int en)
{
	struct device_node *pmic_node;
	struct platform_device *pmic_pdev;
	struct mt6397_chip *chip;
	struct regmap *regmap;

	pmic_node = of_parse_phandle(info->pdev->dev.of_node, "pmic", 0);
	if (!pmic_node)
		return -EOPNOTSUPP;

	if (!of_device_is_compatible(pmic_node, "mediatek,mt6357")) {
		of_node_put(pmic_node);
		return -EOPNOTSUPP;
	}

	pmic_pdev = of_find_device_by_node(pmic_node);
	of_node_put(pmic_node);
	if (!pmic_pdev) {
		chr_err("get pmic_pdev fail\n");
		return -1;
	}
	chip = dev_get_drvdata(&pmic_pdev->dev);

	if (!chip || !chip->regmap) {
		chr_err("get chip fail\n");
		put_device(&pmic_pdev->dev);
		return -1;
	}

	regmap = chip->regmap;
	pmic_set_register_value(regmap,
		PMIC_RG_VCDT_HV_EN_ADDR,
		PMIC_RG_VCDT_HV_EN_MASK,
		PMIC_RG_VCDT_HV_EN_SHIFT,
		en);
	put_device(&pmic_pdev->dev);

	return 0;
}

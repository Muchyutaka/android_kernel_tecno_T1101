// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 * Author: Samuel Hsieh <samuel.hsieh@mediatek.com>
 */

#include <linux/cpufreq.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_qos.h>
#include <linux/slab.h>

#include "mtk_battery_oc_throttling.h"
#include "mtk_low_battery_throttling.h"
#include "mtk_bp_thl.h"
#include "mtk_cpu_power_throttling.h"

#define CPU_LIMIT_FREQ 900000
#define CLUSTER_NUM 3
struct cpu_pt_priv {
	char max_lv_name[32];
	char limit_name[32];
	u32 max_lv;
	u32 *freq_limit;
};
static struct cpu_pt_priv cpu_pt_info[POWER_THROTTLING_TYPE_MAX] = {
	[LBAT_POWER_THROTTLING] = {
		.max_lv_name = "lbat-max-level",
		.limit_name = "lbat-limit-freq-lv",
		.max_lv = LOW_BATTERY_LEVEL_NUM - 1,
	},
	[OC_POWER_THROTTLING] = {
		.max_lv_name = "oc-max-level",
		.limit_name = "oc-limit-freq-lv",
		.max_lv = BATTERY_OC_LEVEL_NUM - 1,
	},
	[SOC_POWER_THROTTLING] = {
		.max_lv_name = "soc-max-level",
		.limit_name = "soc-limit-freq-lv",
		.max_lv = BATTERY_PERCENT_LEVEL_NUM - 1,
	}
};
static LIST_HEAD(pt_policy_list);
static DEFINE_MUTEX(cpu_pt_lock);
#if IS_ENABLED(CONFIG_MTK_LOW_BATTERY_POWER_THROTTLING)
static bool lbat_cb_registered;
#endif

static u32 cpu_pt_max_lv_limit(enum cpu_pt_type type)
{
	switch (type) {
	case LBAT_POWER_THROTTLING:
		return LOW_BATTERY_LEVEL_NUM - 1;
	case OC_POWER_THROTTLING:
		return BATTERY_OC_LEVEL_NUM - 1;
	case SOC_POWER_THROTTLING:
		return BATTERY_PERCENT_LEVEL_NUM - 1;
	default:
		return 0;
	}
}

static bool cpu_pt_policies_ready(void)
{
	int cpu;
	bool found = false;

	for_each_online_cpu(cpu) {
		struct cpufreq_policy *policy = cpufreq_cpu_get(cpu);

		if (!policy)
			return false;
		cpufreq_cpu_put(policy);
		found = true;
	}
	return found;
}

static void cpu_pt_cleanup_policies_locked(void)
{
	struct cpu_pt_policy *pt_policy, *pt_policy_t;

	list_for_each_entry_safe(pt_policy, pt_policy_t, &pt_policy_list, cpu_pt_list) {
		freq_qos_remove_request(&pt_policy->qos_req);
		cpufreq_cpu_put(pt_policy->policy);
		list_del(&pt_policy->cpu_pt_list);
		kfree(pt_policy->cpu_limit);
		kfree(pt_policy);
	}
}

static void cpu_pt_cleanup_policies(void)
{
	mutex_lock(&cpu_pt_lock);
	cpu_pt_cleanup_policies_locked();
	mutex_unlock(&cpu_pt_lock);
}

#if IS_ENABLED(CONFIG_MTK_LOW_BATTERY_POWER_THROTTLING)
static void cpu_pt_low_battery_cb(enum LOW_BATTERY_LEVEL_TAG level)
{
	struct cpu_pt_policy *pt_policy;
	s32 freq_limit;

	mutex_lock(&cpu_pt_lock);
	if (level > cpu_pt_info[LBAT_POWER_THROTTLING].max_lv) {
		mutex_unlock(&cpu_pt_lock);
		return;
	}
	list_for_each_entry(pt_policy, &pt_policy_list, cpu_pt_list) {
		if (pt_policy->pt_type == LBAT_POWER_THROTTLING) {
			if (!pt_policy->cpu_limit || level > pt_policy->pt_max_lv)
				continue;
			if (level != LOW_BATTERY_LEVEL_0)
				freq_limit = pt_policy->cpu_limit[level - 1];
			else
				freq_limit = FREQ_QOS_MAX_DEFAULT_VALUE;

			freq_qos_update_request(&pt_policy->qos_req, freq_limit);
		}
	}
	mutex_unlock(&cpu_pt_lock);
}
#endif

#if IS_ENABLED(CONFIG_MTK_BATTERY_OC_POWER_THROTTLING)
static void cpu_pt_over_current_cb(enum BATTERY_OC_LEVEL_TAG level)
{
	struct cpu_pt_policy *pt_policy;
	s32 freq_limit;

	mutex_lock(&cpu_pt_lock);
	if (level > cpu_pt_info[OC_POWER_THROTTLING].max_lv) {
		mutex_unlock(&cpu_pt_lock);
		return;
	}
	list_for_each_entry(pt_policy, &pt_policy_list, cpu_pt_list) {
		if (pt_policy->pt_type == OC_POWER_THROTTLING) {
			if (!pt_policy->cpu_limit || level > pt_policy->pt_max_lv)
				continue;
			if (level != BATTERY_OC_LEVEL_0)
				freq_limit = pt_policy->cpu_limit[level - 1];
			else
				freq_limit = FREQ_QOS_MAX_DEFAULT_VALUE;

			freq_qos_update_request(&pt_policy->qos_req, freq_limit);
		}
	}
	mutex_unlock(&cpu_pt_lock);
}
#endif
#if IS_ENABLED(CONFIG_MTK_BATTERY_PERCENT_THROTTLING)
static void cpu_pt_battery_percent_cb(enum BATTERY_PERCENT_LEVEL_TAG level)
{
	struct cpu_pt_policy *pt_policy;
	s32 freq_limit;

	mutex_lock(&cpu_pt_lock);
	if (level > cpu_pt_info[SOC_POWER_THROTTLING].max_lv) {
		mutex_unlock(&cpu_pt_lock);
		return;
	}
	list_for_each_entry(pt_policy, &pt_policy_list, cpu_pt_list) {
		if (pt_policy->pt_type == SOC_POWER_THROTTLING) {
			if (!pt_policy->cpu_limit || level > pt_policy->pt_max_lv)
				continue;
			if (level != BATTERY_PERCENT_LEVEL_0)
				freq_limit = pt_policy->cpu_limit[level - 1];
			else
				freq_limit = FREQ_QOS_MAX_DEFAULT_VALUE;
			freq_qos_update_request(&pt_policy->qos_req, freq_limit);
		}
	}
	mutex_unlock(&cpu_pt_lock);
}
#endif
static int cpu_limit_default_setting(struct device *dev, enum cpu_pt_type type)
{
	struct device_node *np = dev->of_node;
	int i, max_lv, ret;
	struct cpu_pt_priv *pt_info_p;

	pt_info_p = &cpu_pt_info[type];
	if (type == LBAT_POWER_THROTTLING)
		max_lv = 2;
	else if (type == OC_POWER_THROTTLING)
		max_lv = 1;
	else
		max_lv = 0;
	pt_info_p->max_lv = max_lv;
	if (!pt_info_p->max_lv)
		return 0;
	pt_info_p->freq_limit = devm_kcalloc(dev, pt_info_p->max_lv * CLUSTER_NUM,
		sizeof(u32), GFP_KERNEL);
	if (!pt_info_p->freq_limit) {
		pt_info_p->max_lv = 0;
		return -ENOMEM;
	}
	for (i = 0; i < CLUSTER_NUM; i++)
		pt_info_p->freq_limit[i] = CPU_LIMIT_FREQ;
	if (type == LBAT_POWER_THROTTLING) {
		ret = of_property_read_u32_array(np, "lbat_cpu_limit",
			&pt_info_p->freq_limit[0], 3);
		if (ret < 0)
			pr_notice("%s: get lbat cpu limit fail %d\n", __func__, ret);
	} else if (type == OC_POWER_THROTTLING) {
		ret = of_property_read_u32_array(np, "oc_cpu_limit",
			&pt_info_p->freq_limit[0], 3);
		if (ret < 0)
			pr_notice("%s: get oc cpu limit fail %d\n", __func__, ret);
	}
	for (i = 1; i < pt_info_p->max_lv; i++) {
		memcpy(&pt_info_p->freq_limit[i * CLUSTER_NUM], &pt_info_p->freq_limit[0],
			sizeof(u32) * CLUSTER_NUM);
	}
	return 0;
}
static int parse_cpu_limit_table(struct device *dev)
{
	struct device_node *np = dev->of_node;
	int i, k, ret;
	u32 j, num = 0;
	struct cpu_pt_priv *pt_info_p;
	char buf[32];

	for (i = 0; i < POWER_THROTTLING_TYPE_MAX; i++) {
		pt_info_p = &cpu_pt_info[i];
		pt_info_p->max_lv = cpu_pt_max_lv_limit(i);
		pt_info_p->freq_limit = NULL;
		ret = of_property_read_u32(np, pt_info_p->max_lv_name, &num);
		if (ret < 0) {
			ret = cpu_limit_default_setting(dev, i);
			if (ret)
				return ret;
			continue;
		} else if (num == 0 || num > pt_info_p->max_lv) {
			pt_info_p->max_lv = 0;
			continue;
		}
		pt_info_p->max_lv = num;
		pt_info_p->freq_limit = devm_kcalloc(dev, pt_info_p->max_lv * CLUSTER_NUM,
			sizeof(u32), GFP_KERNEL);
		if (!pt_info_p->freq_limit) {
			pt_info_p->max_lv = 0;
			return -ENOMEM;
		}
		for (j = 0; j < pt_info_p->max_lv; j++) {
			memset(buf, 0, sizeof(buf));
			ret = snprintf(buf, sizeof(buf), "%s%u", pt_info_p->limit_name, j + 1);
			if (ret < 0)
				pr_notice("can't merge %s %u\n", pt_info_p->limit_name, j + 1);
			ret = of_property_read_u32_array(np, buf,
				&pt_info_p->freq_limit[j * CLUSTER_NUM], CLUSTER_NUM);
			if (ret < 0) {
				pr_notice("%s: get %s fail %d\n", __func__, buf, ret);
				for (k = 0; k < CLUSTER_NUM; k++)
					pt_info_p->freq_limit[j * CLUSTER_NUM + k] =
						FREQ_QOS_MAX_DEFAULT_VALUE;
			}
		}
	}
	return 0;
}
static int mtk_cpu_power_throttling_probe(struct platform_device *pdev)
{
	struct cpufreq_policy *policy;
	struct cpu_pt_policy *pt_policy;
	unsigned int i = 0, j = 0, k = 0;
	int cpu, ret;
	u32 max_lv;
	s32 *limit_t;

	if (!cpu_pt_policies_ready())
		return dev_err_probe(&pdev->dev, -EPROBE_DEFER,
				     "waiting for cpufreq policies\n");

	mutex_lock(&cpu_pt_lock);
	ret = parse_cpu_limit_table(&pdev->dev);
	if (ret != 0) {
		mutex_unlock(&cpu_pt_lock);
		return ret;
	}

	for_each_possible_cpu(cpu) {
		policy = cpufreq_cpu_get(cpu);
		if (!policy)
			continue;

		if (policy->cpu != cpu || k >= CLUSTER_NUM) {
			cpufreq_cpu_put(policy);
			continue;
		}

		for (i = 0; i < POWER_THROTTLING_TYPE_MAX; i++) {
			pt_policy = kzalloc(sizeof(*pt_policy), GFP_KERNEL);
			if (!pt_policy) {
				ret = -ENOMEM;
				goto err_put_policy;
			}
			max_lv = (cpu_pt_info[i].max_lv > 1) ? cpu_pt_info[i].max_lv : 1;
			limit_t = kcalloc(max_lv, sizeof(u32), GFP_KERNEL);
			if (!limit_t) {
				kfree(pt_policy);
				ret = -ENOMEM;
				goto err_put_policy;
			}
			if (cpu_pt_info[i].max_lv > 0 && cpu_pt_info[i].freq_limit) {
				for (j = 0; j < cpu_pt_info[i].max_lv; j++)
					limit_t[j] = cpu_pt_info[i].freq_limit[j * CLUSTER_NUM + k];
			} else {
				limit_t[0] = FREQ_QOS_MAX_DEFAULT_VALUE;
			}
			pt_policy->policy = cpufreq_cpu_get(cpu);
			if (!pt_policy->policy) {
				kfree(limit_t);
				kfree(pt_policy);
				ret = -EPROBE_DEFER;
				goto err_put_policy;
			}
			pt_policy->pt_type = (enum cpu_pt_type)i;
			pt_policy->cpu = cpu;
			pt_policy->pt_max_lv = cpu_pt_info[i].max_lv;
			pt_policy->cpu_limit = limit_t;
			ret = freq_qos_add_request(&pt_policy->policy->constraints,
				&pt_policy->qos_req, FREQ_QOS_MAX,
				FREQ_QOS_MAX_DEFAULT_VALUE);
			if (ret < 0) {
				pr_notice("%s: Fail to add freq constraint (%d)\n",
					__func__, ret);
				cpufreq_cpu_put(pt_policy->policy);
				kfree(limit_t);
				kfree(pt_policy);
				goto err_put_policy;
			}
			list_add_tail(&pt_policy->cpu_pt_list, &pt_policy_list);
		}
		cpufreq_cpu_put(policy);
		k++;
	}

	if (list_empty(&pt_policy_list)) {
		mutex_unlock(&cpu_pt_lock);
		return dev_err_probe(&pdev->dev, -EPROBE_DEFER,
				     "no cpufreq clusters registered yet\n");
	}
	mutex_unlock(&cpu_pt_lock);

#if IS_ENABLED(CONFIG_MTK_LOW_BATTERY_POWER_THROTTLING)
	if (cpu_pt_info[LBAT_POWER_THROTTLING].max_lv > 0) {
		if (!lbat_cb_registered) {
			try_module_get(THIS_MODULE);
			lbat_cb_registered = true;
		}
		register_low_battery_notify(&cpu_pt_low_battery_cb, LOW_BATTERY_PRIO_CPU_B);
	}
#endif

#if IS_ENABLED(CONFIG_MTK_BATTERY_OC_POWER_THROTTLING)
	if (cpu_pt_info[OC_POWER_THROTTLING].max_lv > 0)
		register_battery_oc_notify(&cpu_pt_over_current_cb, BATTERY_OC_PRIO_CPU_B);
#endif
#if IS_ENABLED(CONFIG_MTK_BATTERY_PERCENT_THROTTLING)
	if (cpu_pt_info[SOC_POWER_THROTTLING].max_lv > 0)
		register_bp_thl_notify(&cpu_pt_battery_percent_cb, BATTERY_PERCENT_PRIO_CPU_B);
#endif

	pr_info("mtk_cpu_power_throttling: registered %u clusters (lbat=%u oc=%u soc=%u)\n",
		k, cpu_pt_info[LBAT_POWER_THROTTLING].max_lv,
		cpu_pt_info[OC_POWER_THROTTLING].max_lv,
		cpu_pt_info[SOC_POWER_THROTTLING].max_lv);

	return 0;

err_put_policy:
	cpufreq_cpu_put(policy);
	cpu_pt_cleanup_policies_locked();
	mutex_unlock(&cpu_pt_lock);
	return ret;
}

static void mtk_cpu_power_throttling_remove(struct platform_device *pdev)
{
#if IS_ENABLED(CONFIG_MTK_BATTERY_OC_POWER_THROTTLING)
	register_battery_oc_notify(NULL, BATTERY_OC_PRIO_CPU_B);
#endif
#if IS_ENABLED(CONFIG_MTK_BATTERY_PERCENT_THROTTLING)
	register_bp_thl_notify(NULL, BATTERY_PERCENT_PRIO_CPU_B);
#endif
	cpu_pt_cleanup_policies();
}

static const struct of_device_id cpu_power_throttling_of_match[] = {
	{ .compatible = "mediatek,cpu-power-throttling", },
	{},
};
MODULE_DEVICE_TABLE(of, cpu_power_throttling_of_match);

static struct platform_driver cpu_power_throttling_driver = {
	.probe = mtk_cpu_power_throttling_probe,
	.remove = mtk_cpu_power_throttling_remove,
	.driver = {
		.name = "mtk-cpu_power_throttling",
		.of_match_table = cpu_power_throttling_of_match,
	},
};
module_platform_driver(cpu_power_throttling_driver);

MODULE_AUTHOR("Samuel Hsieh");
MODULE_DESCRIPTION("MTK cpu power throttling driver");
MODULE_LICENSE("GPL");
MODULE_SOFTDEP("pre: mediatek_cpufreq_hw");

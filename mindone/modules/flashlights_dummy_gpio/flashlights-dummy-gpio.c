// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": %s: " fmt, __func__

#include <linux/types.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/hrtimer.h>
#include <mindone/compat-hrtimer.h>
#include <linux/ktime.h>
#include <linux/workqueue.h>
#include <linux/mutex.h>
#include <linux/atomic.h>
#include <linux/bitops.h>
#include <linux/of.h>
#include <linux/list.h>
#include <linux/delay.h>
#include <linux/pinctrl/consumer.h>

#include "flashlight-core.h"
#include "flashlight-dt.h"

/* define device tree */
/* TODO: modify temp device tree name */
#ifndef DUMMY_GPIO_DTNAME
#define DUMMY_GPIO_DTNAME "mediatek,flashlights_dummy_gpio"
#endif

/* TODO: define driver name */
#define DUMMY_NAME "flashlights-dummy-gpio"

/* define registers */
/* TODO: define register */

/* define mutex and work queue */
static DEFINE_MUTEX(fl_dummy_mutex);
static struct work_struct fl_dummy_work;

/* define pinctrl */
/* TODO: define pinctrl */
#define DUMMY_PINCTRL_PIN_XXX 0
#define DUMMY_PINCTRL_PINSTATE_LOW 0
#define DUMMY_PINCTRL_PINSTATE_HIGH 1
#define DUMMY_PINCTRL_PIN_STROBE 1

#define DUMMY_LEVEL_NUM 30
#define DUMMY_LEVEL_TORCH 7
#define DUMMY_HW_TIMEOUT 0
#define DUMMY_STROBE_MAX_TIMEOUT_MS 1500
#define DUMMY_PINCTRL_STATE_XXX_HIGH "gpio_flashled_on"
#define DUMMY_PINCTRL_STATE_XXX_LOW  "gpio_flashled_off"
static struct pinctrl *fl_dummy_pinctrl;
static struct pinctrl_state *fl_dummy_xxx_high;
static struct pinctrl_state *fl_dummy_xxx_low;
#define DUMMY_PINCTRL_STATE_STROBE_HIGH "gpio_strobe_on"
#define DUMMY_PINCTRL_STATE_STROBE_LOW  "gpio_strobe_off"
static struct pinctrl_state *fl_dummy_strobe_high;
static struct pinctrl_state *fl_dummy_strobe_low;

/* define usage count */
static int use_count;

/* platform data */
struct fl_dummy_platform_data {
	int channel_num;
	struct flashlight_device_id *dev_id;
};


/******************************************************************************
 * Pinctrl configuration
 *****************************************************************************/
static int fl_dummy_pinctrl_init(struct platform_device *pdev)
{
	int ret = 0;

	/* get pinctrl */
	fl_dummy_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(fl_dummy_pinctrl)) {
		pr_info("Failed to get flashlight pinctrl.\n");
		ret = PTR_ERR(fl_dummy_pinctrl);
		return ret;
	}

	/* TODO: Flashlight XXX pin initialization */
	fl_dummy_xxx_high = pinctrl_lookup_state(
			fl_dummy_pinctrl, DUMMY_PINCTRL_STATE_XXX_HIGH);
	if (IS_ERR(fl_dummy_xxx_high)) {
		pr_info("Failed to init (%s)\n", DUMMY_PINCTRL_STATE_XXX_HIGH);
		ret = PTR_ERR(fl_dummy_xxx_high);
	}
	fl_dummy_xxx_low = pinctrl_lookup_state(
			fl_dummy_pinctrl, DUMMY_PINCTRL_STATE_XXX_LOW);
	if (IS_ERR(fl_dummy_xxx_low)) {
		pr_info("Failed to init (%s)\n", DUMMY_PINCTRL_STATE_XXX_LOW);
		ret = PTR_ERR(fl_dummy_xxx_low);
	}

	fl_dummy_strobe_high = pinctrl_lookup_state(
			fl_dummy_pinctrl, DUMMY_PINCTRL_STATE_STROBE_HIGH);
	if (IS_ERR(fl_dummy_strobe_high))
		pr_info("No state (%s) -- flash unavailable\n",
				DUMMY_PINCTRL_STATE_STROBE_HIGH);
	fl_dummy_strobe_low = pinctrl_lookup_state(
			fl_dummy_pinctrl, DUMMY_PINCTRL_STATE_STROBE_LOW);
	if (IS_ERR(fl_dummy_strobe_low))
		pr_info("No state (%s)\n",
				DUMMY_PINCTRL_STATE_STROBE_LOW);

	return ret;
}

static int fl_dummy_pinctrl_set(int pin, int state)
{
	int ret = 0;

	if (IS_ERR_OR_NULL(fl_dummy_pinctrl)) {
		pr_info("pinctrl is not available\n");
		return -1;
	}

	switch (pin) {
	case DUMMY_PINCTRL_PIN_XXX:
		if (state == DUMMY_PINCTRL_PINSTATE_LOW &&
				!IS_ERR_OR_NULL(fl_dummy_xxx_low))
			pinctrl_select_state(fl_dummy_pinctrl, fl_dummy_xxx_low);
		else if (state == DUMMY_PINCTRL_PINSTATE_HIGH &&
				!IS_ERR_OR_NULL(fl_dummy_xxx_high))
			pinctrl_select_state(fl_dummy_pinctrl, fl_dummy_xxx_high);
		else
			pr_info("set err, pin(%d) state(%d)\n", pin, state);
		break;
	case DUMMY_PINCTRL_PIN_STROBE:
		if (state == DUMMY_PINCTRL_PINSTATE_LOW &&
				!IS_ERR_OR_NULL(fl_dummy_strobe_low))
			pinctrl_select_state(fl_dummy_pinctrl, fl_dummy_strobe_low);
		else if (state == DUMMY_PINCTRL_PINSTATE_HIGH &&
				!IS_ERR_OR_NULL(fl_dummy_strobe_high))
			pinctrl_select_state(fl_dummy_pinctrl, fl_dummy_strobe_high);
		else
			pr_info("set err, pin(%d) state(%d)\n", pin, state);
		break;
	default:
		pr_info("set err, pin(%d) state(%d)\n", pin, state);
		break;
	}
	pr_debug("pin(%d) state(%d)\n", pin, state);

	return ret;
}


static struct hrtimer fl_dummy_timer;
static unsigned int fl_dummy_timeout_ms;
static int fl_dummy_duty;
static unsigned int fl_dummy_on_mask;
static bool fl_dummy_timer_armed;
static atomic_t fl_dummy_timer_gen = ATOMIC_INIT(0);
static atomic_t fl_dummy_fired_gen = ATOMIC_INIT(0);

static bool fl_dummy_is_strobe_duty(int level)
{
	return level >= DUMMY_LEVEL_TORCH &&
		!IS_ERR_OR_NULL(fl_dummy_strobe_high) &&
		!IS_ERR_OR_NULL(fl_dummy_strobe_low);
}

static void fl_dummy_disarm_timer_locked(void)
{
	fl_dummy_timer_armed = false;
	hrtimer_cancel(&fl_dummy_timer);
	atomic_inc(&fl_dummy_timer_gen);
}

static void fl_dummy_arm_timer_locked(unsigned int timeout_ms)
{
	ktime_t ktime;

	fl_dummy_disarm_timer_locked();
	if (!timeout_ms)
		return;
	fl_dummy_timer_armed = true;
	ktime = ktime_set(timeout_ms / 1000, (timeout_ms % 1000) * 1000000);
	hrtimer_start(&fl_dummy_timer, ktime, HRTIMER_MODE_REL);
}

static int fl_dummy_enable_ch_locked(int channel)
{
	fl_dummy_on_mask |= BIT(channel);
	fl_dummy_pinctrl_set(DUMMY_PINCTRL_PIN_STROBE,
			fl_dummy_is_strobe_duty(fl_dummy_duty) ?
			DUMMY_PINCTRL_PINSTATE_HIGH :
			DUMMY_PINCTRL_PINSTATE_LOW);
	return fl_dummy_pinctrl_set(DUMMY_PINCTRL_PIN_XXX,
			DUMMY_PINCTRL_PINSTATE_HIGH);
}

static int fl_dummy_disable_ch_locked(int channel)
{
	fl_dummy_on_mask &= ~BIT(channel);
	if (fl_dummy_on_mask)
		return 0;
	fl_dummy_disarm_timer_locked();
	fl_dummy_pinctrl_set(DUMMY_PINCTRL_PIN_XXX,
			DUMMY_PINCTRL_PINSTATE_LOW);
	return fl_dummy_pinctrl_set(DUMMY_PINCTRL_PIN_STROBE,
			DUMMY_PINCTRL_PINSTATE_LOW);
}

static int fl_dummy_disable_locked(void)
{
	fl_dummy_on_mask = 0;
	fl_dummy_disarm_timer_locked();
	fl_dummy_pinctrl_set(DUMMY_PINCTRL_PIN_XXX,
			DUMMY_PINCTRL_PINSTATE_LOW);
	return fl_dummy_pinctrl_set(DUMMY_PINCTRL_PIN_STROBE,
			DUMMY_PINCTRL_PINSTATE_LOW);
}

static int fl_dummy_set_level_locked(int level)
{
	if (level < 0)
		level = 0;
	else if (level >= DUMMY_LEVEL_NUM)
		level = DUMMY_LEVEL_NUM - 1;
	fl_dummy_duty = level;
	pr_debug("set level %d\n", level);
	return 0;
}

static int fl_dummy_init_locked(void)
{
	return fl_dummy_disable_locked();
}

static int fl_dummy_uninit_locked(void)
{
	fl_dummy_timeout_ms = 0;
	fl_dummy_duty = 0;
	return fl_dummy_disable_locked();
}

static void fl_dummy_work_disable(struct work_struct *data)
{
	pr_debug("work queue callback\n");
	mutex_lock(&fl_dummy_mutex);
	if (fl_dummy_timer_armed &&
			atomic_read(&fl_dummy_fired_gen) ==
			atomic_read(&fl_dummy_timer_gen))
		fl_dummy_disable_locked();
	mutex_unlock(&fl_dummy_mutex);
}

static enum hrtimer_restart fl_dummy_timer_func(struct hrtimer *timer)
{
	atomic_set(&fl_dummy_fired_gen, atomic_read(&fl_dummy_timer_gen));
	schedule_work(&fl_dummy_work);
	return HRTIMER_NORESTART;
}

static int fl_dummy_ioctl(unsigned int cmd, unsigned long arg)
{
	struct flashlight_dev_arg *fl_arg;
	int channel;
	int ret = 0;

	fl_arg = (struct flashlight_dev_arg *)arg;
	channel = fl_arg->channel;
	if (channel < 0 || channel >= BITS_PER_TYPE(fl_dummy_on_mask))
		return -EINVAL;

	mutex_lock(&fl_dummy_mutex);
	switch (cmd) {
	case FLASH_IOC_SET_TIME_OUT_TIME_MS:
		pr_debug("FLASH_IOC_SET_TIME_OUT_TIME_MS(%d): %d\n",
				channel, (int)fl_arg->arg);
		fl_dummy_timeout_ms = (int)fl_arg->arg < 0 ? 0 : (unsigned int)fl_arg->arg;
		break;

	case FLASH_IOC_SET_DUTY:
		pr_debug("FLASH_IOC_SET_DUTY(%d): %d\n",
				channel, (int)fl_arg->arg);
		fl_dummy_set_level_locked(fl_arg->arg);
		break;

	case FLASH_IOC_SET_ONOFF:
		pr_debug("FLASH_IOC_SET_ONOFF(%d): %d\n",
				channel, (int)fl_arg->arg);
		if (fl_arg->arg == 1) {
			unsigned int timeout_ms = fl_dummy_timeout_ms;

			if (fl_dummy_is_strobe_duty(fl_dummy_duty)) {
				if (!timeout_ms || timeout_ms > DUMMY_STROBE_MAX_TIMEOUT_MS)
					timeout_ms = DUMMY_STROBE_MAX_TIMEOUT_MS;
			}
			fl_dummy_arm_timer_locked(timeout_ms);
			fl_dummy_enable_ch_locked(channel);
		} else {
			fl_dummy_disable_ch_locked(channel);
		}
		break;
	case FLASH_IOC_GET_DUTY_NUMBER:
		fl_arg->arg = DUMMY_LEVEL_NUM;
		break;

	case FLASH_IOC_GET_MAX_TORCH_DUTY:
		fl_arg->arg = DUMMY_LEVEL_TORCH - 1;
		break;

	case FLASH_IOC_GET_HW_TIMEOUT:
		fl_arg->arg = DUMMY_HW_TIMEOUT;
		break;

	case FLASH_IOC_IS_CHARGER_READY:
		fl_arg->arg = FLASHLIGHT_CHARGER_READY;
		break;

	case FLASH_IOC_SET_SCENARIO:
		break;

	case FLASH_IOC_GET_HW_FAULT:
	case FLASH_IOC_GET_HW_FAULT2:
		fl_arg->arg = 0;
		break;

	default:
		pr_debug("No such command and arg(%d): (%d, %d)\n",
				channel, _IOC_NR(cmd), (int)fl_arg->arg);
		ret = -ENOTTY;
		break;
	}
	mutex_unlock(&fl_dummy_mutex);

	return ret;
}

static int fl_dummy_open(void)
{
	return 0;
}

static int fl_dummy_release(void)
{
	return 0;
}

static int fl_dummy_set_driver(int set)
{
	int ret = 0;

	mutex_lock(&fl_dummy_mutex);
	if (set) {
		if (!use_count)
			ret = fl_dummy_init_locked();
		use_count++;
		pr_debug("Set driver: %d\n", use_count);
	} else {
		use_count--;
		if (!use_count)
			ret = fl_dummy_uninit_locked();
		if (use_count < 0)
			use_count = 0;
		pr_debug("Unset driver: %d\n", use_count);
	}
	mutex_unlock(&fl_dummy_mutex);

	return ret;
}

static ssize_t fl_dummy_strobe_store(struct flashlight_arg arg)
{
	int dur = arg.dur;

	if (dur < 0)
		dur = 0;
	if (fl_dummy_is_strobe_duty(arg.level) && dur > DUMMY_STROBE_MAX_TIMEOUT_MS)
		dur = DUMMY_STROBE_MAX_TIMEOUT_MS;

	fl_dummy_set_driver(1);
	mutex_lock(&fl_dummy_mutex);
	fl_dummy_set_level_locked(arg.level);
	fl_dummy_timeout_ms = 0;
	fl_dummy_arm_timer_locked(fl_dummy_is_strobe_duty(fl_dummy_duty) ?
			DUMMY_STROBE_MAX_TIMEOUT_MS : 0);
	fl_dummy_enable_ch_locked(0);
	mutex_unlock(&fl_dummy_mutex);
	if (dur > 0)
		msleep(dur);
	mutex_lock(&fl_dummy_mutex);
	fl_dummy_disable_locked();
	mutex_unlock(&fl_dummy_mutex);
	fl_dummy_set_driver(0);

	return 0;
}

static struct flashlight_operations fl_dummy_ops = {
	fl_dummy_open,
	fl_dummy_release,
	fl_dummy_ioctl,
	fl_dummy_strobe_store,
	fl_dummy_set_driver
};


/******************************************************************************
 * Platform device and driver
 *****************************************************************************/
static int fl_dummy_chip_init(void)
{
	/* NOTE: Chip initialication move to "set driver" for power saving.
	 * fl_dummy_init();
	 */

	return 0;
}

static int fl_dummy_parse_dt(struct device *dev,
		struct fl_dummy_platform_data *pdata)
{
	struct device_node *np, *cnp;
	struct device_node *np_owned = NULL;
	u32 decouple = 0;
	int i = 0;

	if (!dev || !dev->of_node || !pdata)
		return -ENODEV;

	np = dev->of_node;

	if (!of_get_child_count(np)) {
		np_owned = of_find_compatible_node(NULL, NULL,
						   "mediatek,lm3643");
		if (np_owned) {
			pr_debug("anchor has no children, using mediatek,lm3643 node\n");
			np = np_owned;
		}
	}

	pdata->channel_num = of_get_child_count(np);
	if (!pdata->channel_num) {
		pr_info("Parse no dt, node.\n");
		if (np_owned)
			of_node_put(np_owned);
		return 0;
	}
	pr_info("Channel number(%d).\n", pdata->channel_num);

	if (of_property_read_u32(np, "decouple", &decouple))
		pr_info("Parse no dt, decouple.\n");

	pdata->dev_id = devm_kzalloc(dev,
			pdata->channel_num *
			sizeof(struct flashlight_device_id),
			GFP_KERNEL);
	if (!pdata->dev_id)
		return -ENOMEM;

	for_each_child_of_node(np, cnp) {
		if (of_property_read_u32(cnp, "type", &pdata->dev_id[i].type))
			goto err_node_put;
		if (of_property_read_u32(cnp, "ct", &pdata->dev_id[i].ct))
			goto err_node_put;
		if (of_property_read_u32(cnp, "part", &pdata->dev_id[i].part))
			goto err_node_put;
		snprintf(pdata->dev_id[i].name, FLASHLIGHT_NAME_SIZE,
				DUMMY_NAME);
		pdata->dev_id[i].channel = i;
		pdata->dev_id[i].decouple = decouple;

		pr_info("Parse dt (type,ct,part,name,channel,decouple)=(%d,%d,%d,%s,%d,%d).\n",
				pdata->dev_id[i].type, pdata->dev_id[i].ct,
				pdata->dev_id[i].part, pdata->dev_id[i].name,
				pdata->dev_id[i].channel,
				pdata->dev_id[i].decouple);
		i++;
	}

	if (np_owned)
		of_node_put(np_owned);
	return 0;

err_node_put:
	of_node_put(cnp);
	return -EINVAL;
}

static int fl_dummy_probe(struct platform_device *pdev)
{
	struct fl_dummy_platform_data *pdata = dev_get_platdata(&pdev->dev);
	int err;
	int i;

	pr_debug("Probe start.\n");

	/* init pinctrl */
	if (fl_dummy_pinctrl_init(pdev)) {
		pr_debug("Failed to init pinctrl.\n");
		err = -EFAULT;
		goto err;
	}

	/* init platform data */
	if (!pdata) {
		pdata = devm_kzalloc(&pdev->dev, sizeof(*pdata), GFP_KERNEL);
		if (!pdata) {
			err = -ENOMEM;
			goto err;
		}
		pdev->dev.platform_data = pdata;
		err = fl_dummy_parse_dt(&pdev->dev, pdata);
		if (err)
			goto err;
	}

	/* init work queue */
	INIT_WORK(&fl_dummy_work, fl_dummy_work_disable);

	mindone_hrtimer_setup(&fl_dummy_timer, fl_dummy_timer_func, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	fl_dummy_timeout_ms = 0;
	fl_dummy_duty = 0;
	fl_dummy_on_mask = 0;
	fl_dummy_timer_armed = false;

	/* init chip hw */
	fl_dummy_chip_init();

	/* clear usage count */
	use_count = 0;

	/* register flashlight device */
	if (pdata->channel_num) {
		for (i = 0; i < pdata->channel_num; i++)
			if (flashlight_dev_register_by_device_id(
						&pdata->dev_id[i],
						&fl_dummy_ops)) {
				err = -EFAULT;
				goto err;
			}
	} else {
		if (flashlight_dev_register(DUMMY_NAME, &fl_dummy_ops)) {
			err = -EFAULT;
			goto err;
		}
	}

	pr_debug("Probe done.\n");

	return 0;
err:
	return err;
}

static void fl_dummy_remove(struct platform_device *pdev)
{
	struct fl_dummy_platform_data *pdata = dev_get_platdata(&pdev->dev);
	int i;

	pr_debug("Remove start.\n");

	pdev->dev.platform_data = NULL;

	/* unregister flashlight device */
	if (pdata && pdata->channel_num)
		for (i = 0; i < pdata->channel_num; i++)
			flashlight_dev_unregister_by_device_id(
					&pdata->dev_id[i]);
	else
		flashlight_dev_unregister(DUMMY_NAME);

	hrtimer_cancel(&fl_dummy_timer);
	cancel_work_sync(&fl_dummy_work);
	mutex_lock(&fl_dummy_mutex);
	fl_dummy_uninit_locked();
	use_count = 0;
	mutex_unlock(&fl_dummy_mutex);

	pr_debug("Remove done.\n");

	return;
}

#ifdef CONFIG_OF
static const struct of_device_id fl_dummy_gpio_of_match[] = {
	{.compatible = DUMMY_GPIO_DTNAME},
	{},
};
MODULE_DEVICE_TABLE(of, fl_dummy_gpio_of_match);
#else
static struct platform_device fl_dummy_gpio_platform_device[] = {
	{
		.name = DUMMY_NAME,
		.id = 0,
		.dev = {}
	},
	{}
};
MODULE_DEVICE_TABLE(platform, fl_dummy_gpio_platform_device);
#endif

static struct platform_driver fl_dummy_platform_driver = {
	.probe = fl_dummy_probe,
	.remove = fl_dummy_remove,
	.driver = {
		.name = DUMMY_NAME,
		.owner = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = fl_dummy_gpio_of_match,
#endif
	},
};

static int __init flashlight_dummy_init(void)
{
	int ret;

	pr_debug("Init start.\n");

#ifndef CONFIG_OF
	ret = platform_device_register(&fl_dummy_gpio_platform_device);
	if (ret) {
		pr_info("Failed to register platform device\n");
		return ret;
	}
#endif

	ret = platform_driver_register(&fl_dummy_platform_driver);
	if (ret) {
		pr_info("Failed to register platform driver\n");
		return ret;
	}

	pr_debug("Init done.\n");

	return 0;
}

static void __exit flashlight_dummy_exit(void)
{
	pr_debug("Exit start.\n");

	platform_driver_unregister(&fl_dummy_platform_driver);

	pr_debug("Exit done.\n");
}

module_init(flashlight_dummy_init);
module_exit(flashlight_dummy_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Simon Wang <Simon-TCH.Wang@mediatek.com>");
MODULE_DESCRIPTION("MTK Flashlight DUMMY GPIO Driver");


// SPDX-License-Identifier: GPL-2.0
#include "hyn_core.h"
#include <mindone/compat-fb.h>
#include "mtk_disp_notify.h"
#define HYN_DRIVER_NAME  "hyn_ts"

static struct hyn_ts_data *hyn_data = NULL;
static DEFINE_MUTEX(hyn_lifecycle_lock);
static const struct hyn_ts_fuc* hyn_fun = NULL;
static const struct of_device_id hyn_of_match_table[] = {
    {.compatible = "hyn,66xx", .data = &cst66xx_fuc,},
    {},
};
MODULE_DEVICE_TABLE(of, hyn_of_match_table);

static int hyn_check_ic(struct hyn_ts_data *ts_data)
{
    const struct of_device_id *of_dev;
    of_dev = of_match_device(hyn_of_match_table,ts_data->dev);
	if (!of_dev)
		return -EINVAL;
    hyn_fun = of_dev->data;
    if(IS_ERR_OR_NULL(hyn_fun) || IS_ERR_OR_NULL(hyn_fun->tp_chip_init) 
        || hyn_fun->tp_chip_init(ts_data)){
        return -ENODEV;
    }
    ts_data->hyn_fuc_used = hyn_fun;
    return 0;
}

static int hyn_parse_dt(struct hyn_ts_data *ts_data)
{
    int ret = 0;
    struct device *dev = ts_data->dev;
    struct hyn_plat_data* dt = &ts_data->plat_data;
    HYN_ENTER();
    if(dev->of_node){
        u32 buf[8];
        struct device_node *np = dev->of_node;
//vcc supply
        dt->vdd_i2c = NULL;
        dt->vdd_ana = NULL;
        if(of_property_read_bool(np,"vdd_ana-supply")){
           dt->vdd_ana = regulator_get(dev, "vdd_ana");
            if(IS_ERR_OR_NULL(dt->vdd_ana)){
                dt->vdd_ana = NULL;
                HYN_ERROR("regulator_get vdd_ana failed");
            }
        }
        else{
            HYN_INFO("vdd_ana not config");
        }

//iovcc supply
        if(of_property_read_bool(np,"vcc_i2c-supply")){
            dt->vdd_i2c = regulator_get(dev, "vcc_i2c");
            if(IS_ERR_OR_NULL(dt->vdd_i2c)){
                dt->vdd_i2c = NULL;
                HYN_ERROR("regulator_get vdd_i2c failed");
            }
        }
        else{
            HYN_INFO("vdd_i2c not config");
        }

//gpio info
        dt->reset_gpio = of_get_named_gpio(np, "reset-gpio", 0);
        of_property_read_u32_index(np, "reset-gpio", 2, &dt->reset_gpio_flags);
        dt->irq_gpio = of_get_named_gpio(np, "irq-gpio", 0);
        of_property_read_u32_index(np, "irq-gpio", 2, &dt->irq_gpio_flags);
        dt->vdd_gpio = of_get_named_gpio(np, "vdd-gpio", 0);
        of_property_read_u32_index(np, "vdd-gpio", 2, &dt->vdd_gpio_flags);
        if(dt->reset_gpio < 0 || dt->irq_gpio < 0){
            HYN_ERROR("dts get gpio failed");
            return -ENODEV;
        }
        else{
            HYN_INFO("reset_gpio:%d irq_gpio:%d vdd_gpio:%d",dt->reset_gpio,dt->irq_gpio,dt->vdd_gpio);
        }

//pin_ctl
        ret =-1;
        dt->pinctl = devm_pinctrl_get(dev);
        if (!IS_ERR_OR_NULL(dt->pinctl)){
            dt->pin_active = pinctrl_lookup_state(dt->pinctl, "ts_active");
            dt->pin_suspend= pinctrl_lookup_state(dt->pinctl, "ts_suspend");
            if(!IS_ERR_OR_NULL(dt->pin_active) && !IS_ERR_OR_NULL(dt->pin_suspend)){
                ret = 0;
            }
        }
        if(ret){
            HYN_INFO("pinctrl not config or can't find \"ts-active\" \"ts_suspend\"");
            dt->pinctl = NULL;
            dt->pin_active = NULL;
            dt->pin_suspend= NULL;
        }

// point info
        ret = of_property_read_u32(np, "max-touch-number", &dt->max_touch_num);
        ret |= of_property_read_u32(np, "pos-swap", &dt->swap_xy);
        ret |= of_property_read_u32(np, "posx-reverse", &dt->reverse_x);
        ret |= of_property_read_u32(np, "posy-reverse", &dt->reverse_y);
        ret |= of_property_read_u32_array(np, "display-coords", buf, 4);
        dt->x_resolution = buf[2];
        dt->y_resolution = buf[3];
        HYN_INFO("dts x_res = %d,y_res = %d,touch-number = %d swap_xy = %d reversex = %d reversey = %d",
                    dt->x_resolution,dt->y_resolution,dt->max_touch_num,dt->swap_xy,dt->reverse_x,dt->reverse_y);
        if(ret < 0){
            HYN_ERROR("dts get screen failed");
            return -EINVAL;
        }

// key info
        ret = of_property_read_u32(np, "key-number", &dt->key_num);
        if(ret>=0 && dt->key_num && dt->key_num<=8){
            ret |= of_property_read_u32(np, "key-y-coord", &dt->key_y_coords);
            ret |= of_property_read_u32_array(np, "key-x-coords", dt->key_x_coords, dt->key_num);
            ret |= of_property_read_u32_array(np, "keys", dt->key_code, dt->key_num);
            if(ret < 0){
                HYN_ERROR("dts get screen failed");
                return -EINVAL;
            }
        }
        else{
            HYN_INFO("key not config");
            dt->key_num = 0;
        }
        return 0;
    }
    else{
        HYN_ERROR("dts match failed");
        return -ENODEV;
    }
}

static int hyn_power_source_ctrl(int enable)
{
    int ret = 0;
    HYN_ENTER();
    if(IS_ERR_OR_NULL(hyn_data->plat_data.vdd_ana)){
        return ret;
    }
    if(hyn_data->power_is_on != enable){
        if(enable){
            if(!IS_ERR_OR_NULL(hyn_data->plat_data.vdd_ana)){
                ret |= regulator_enable(hyn_data->plat_data.vdd_ana);
            }
            if(!IS_ERR_OR_NULL(hyn_data->plat_data.vdd_i2c)){
                ret |= regulator_enable(hyn_data->plat_data.vdd_i2c);
            }
        }
        else{
            if(!IS_ERR_OR_NULL(hyn_data->plat_data.vdd_ana)){
                ret |= regulator_disable(hyn_data->plat_data.vdd_ana);
            }
            if(!IS_ERR_OR_NULL(hyn_data->plat_data.vdd_i2c)){
                ret |= regulator_disable(hyn_data->plat_data.vdd_i2c);
            }
        }
        hyn_data->power_is_on = enable;
    }
    if(ret)
        HYN_ERROR("set vdd %s regulator failed,ret=%d",enable ? "off":"on",ret);
    return ret;
}

static int hyn_poweron(struct hyn_ts_data *ts_data)
{
    int ret = 0;
    struct hyn_plat_data* dt = &ts_data->plat_data;
    if(!IS_ERR_OR_NULL(hyn_data->plat_data.pinctl)){
        if(pinctrl_select_state(dt->pinctl, dt->pin_active)){
            HYN_ERROR("pin active set failed");
        }
    }

    ret = gpio_request(dt->irq_gpio, "hyn_irq_gpio");
    if (ret)
        goto GPIO_SET_FAILE;
    ts_data->irq_gpio_requested = true;
    ret = gpio_request(dt->reset_gpio, "hyn_reset_gpio");
    if (ret)
        goto GPIO_SET_FAILE;
    ts_data->reset_gpio_requested = true;
    
    ret = gpio_direction_input(dt->irq_gpio);
    ret |= gpio_direction_output(dt->reset_gpio, 0);
    if(ret < 0){
        HYN_ERROR("set gpio_direction failed");
        goto GPIO_SET_FAILE;
    }

    if(dt->vdd_gpio >= 0){
        ret = gpio_request(dt->vdd_gpio, "hyn_vdd_gpio");
        if (ret)
            goto GPIO_SET_FAILE;
        ts_data->vdd_gpio_requested = true;
        if(gpio_direction_output(dt->vdd_gpio, 1)){
            HYN_ERROR("vdd gpio_direction_output failed, gpio=%d", dt->vdd_gpio);
        }
        else{
            HYN_INFO("vdd_gpio:%d driven high", dt->vdd_gpio);
        }
        mdelay(10);
    }
    else{
        HYN_INFO("vdd_gpio not config");
    }

    if(!IS_ERR_OR_NULL(dt->vdd_ana)){
        if(regulator_count_voltages(dt->vdd_ana) > 0){
            if(regulator_set_voltage(dt->vdd_ana, 2800000, 3300000)){
                HYN_ERROR("set voltage vdd_ana failed");
            }
        }
    }

    if(!IS_ERR_OR_NULL(dt->vdd_i2c)){
        if(regulator_count_voltages(dt->vdd_i2c) > 0){
            if(regulator_set_voltage(dt->vdd_i2c, 1800000, 1800000)){
                HYN_ERROR("set voltage vdd_i2c failed");
            }
        }
    }
    if(hyn_power_source_ctrl(1)){
        HYN_ERROR("enable power failed");
    }
    mdelay(5);
    gpio_set_value(dt->reset_gpio, 1);
    return 0;
GPIO_SET_FAILE:
    return ret;
}

static int hyn_input_dev_init(struct hyn_ts_data *ts_data)
{
    int key_num = 0;//,ret =0;
    struct hyn_plat_data *dt = &ts_data->plat_data;
    struct input_dev *input_dev;

    HYN_ENTER(); 
    input_dev = input_allocate_device();
    if (!input_dev) {
        HYN_ERROR("Failed to allocate memory for input device");
        return -ENOMEM;
    }
    input_dev->name = HYN_DRIVER_NAME;
    input_dev->id.bustype = ts_data->bus_type;
    input_dev->dev.parent = ts_data->dev;
    input_set_drvdata(input_dev, ts_data);

    __set_bit(EV_SYN, input_dev->evbit);
    __set_bit(EV_ABS, input_dev->evbit);
    __set_bit(EV_KEY, input_dev->evbit);
    __set_bit(BTN_TOUCH, input_dev->keybit);
    __set_bit(INPUT_PROP_DIRECT, input_dev->propbit);

    for (key_num = 0; key_num < dt->key_num; key_num++)
			input_set_capability(input_dev, EV_KEY, dt->key_code[key_num]);
#if HYN_MT_PROTOCOL_B_EN
    set_bit(BTN_TOOL_FINGER,input_dev->keybit);
    //input_mt_init_slots(input_dev, dt->max_touch_num);
    input_mt_init_slots(input_dev, dt->max_touch_num, INPUT_MT_DIRECT);
#else
    input_dev->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);
#endif

	input_set_abs_params(input_dev, ABS_MT_TRACKING_ID, 0,  dt->max_touch_num, 0, 0); 
	input_set_abs_params(input_dev, ABS_MT_POSITION_X, 0, dt->x_resolution,0, 0);
	input_set_abs_params(input_dev, ABS_MT_POSITION_Y, 0, dt->y_resolution,0, 0);
	input_set_abs_params(input_dev, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_WIDTH_MAJOR, 0, 200, 0, 0);
    input_set_abs_params(input_dev, ABS_MT_PRESSURE, 0, 0xFF, 0, 0);

    ts_data->input_dev = input_dev;

    return 0;
}

static void release_all_finger(struct hyn_ts_data *ts_data)
{
    HYN_ENTER();
#if HYN_MT_PROTOCOL_B_EN
    {
    u8 i;
	for(i=0; i< ts_data->plat_data.max_touch_num; i++) {	
		input_mt_slot(ts_data->input_dev, i);
		input_report_abs(ts_data->input_dev, ABS_MT_TRACKING_ID, -1);
		input_mt_report_slot_state(ts_data->input_dev, MT_TOOL_FINGER, false);
	}
	input_report_key(ts_data->input_dev, BTN_TOUCH, 0);
    }
#else
    input_report_key(ts_data->input_dev, BTN_TOUCH, 0);
	input_mt_sync(ts_data->input_dev);
#endif
    ts_data->rp_buf.report_need = REPORT_NONE;
}

static void touch_updata(u8 idx,u8 event)
{
    struct ts_frame *rep_frame = &hyn_data->rp_buf;
    struct input_dev *dev = hyn_data->input_dev;
    u16 zpress = rep_frame->pos_info[idx].pres_z;
    if(zpress < 10){
        zpress = zpress+(rep_frame->pos_info[idx].pos_x&0x03) + (rep_frame->pos_info[idx].pos_y&0x03);
    }
#if HYN_MT_PROTOCOL_B_EN
    if(event){
        input_report_key(dev, BTN_TOUCH, 1);
        input_mt_slot(dev, rep_frame->pos_info[idx].pos_id);
        input_mt_report_slot_state(dev, MT_TOOL_FINGER, 1);
        input_report_abs(dev, ABS_MT_TRACKING_ID, rep_frame->pos_info[idx].pos_id);
        input_report_abs(dev, ABS_MT_POSITION_X, rep_frame->pos_info[idx].pos_x);
        input_report_abs(dev, ABS_MT_POSITION_Y, rep_frame->pos_info[idx].pos_y);
        input_report_abs(dev, ABS_MT_TOUCH_MAJOR, zpress>>3);
        input_report_abs(dev, ABS_MT_WIDTH_MAJOR, zpress>>3);
        input_report_abs(dev, ABS_MT_PRESSURE, zpress);
    }
    else{
        input_mt_slot(dev, rep_frame->pos_info[idx].pos_id);
        input_report_abs(dev, ABS_MT_TRACKING_ID, -1);
        input_mt_report_slot_state(dev, MT_TOOL_FINGER, 0);
    }
#else
    if(event){
        input_report_key(dev, BTN_TOUCH, 1);
        input_report_abs(dev, ABS_MT_PRESSURE, zpress);
        input_report_abs(dev, ABS_MT_TRACKING_ID, rep_frame->pos_info[idx].pos_id);
        input_report_abs(dev, ABS_MT_TOUCH_MAJOR, zpress>>3);
        // input_report_abs(dev, ABS_MT_WIDTH_MAJOR, zpress>>3);
        input_report_abs(dev, ABS_MT_POSITION_X, rep_frame->pos_info[idx].pos_x);
        input_report_abs(dev, ABS_MT_POSITION_Y, rep_frame->pos_info[idx].pos_y);
        input_mt_sync(dev);
    }
#endif
}

static void hyn_irq_report_work(struct work_struct *work)
{
    struct hyn_ts_data *ts_data = hyn_data;
    struct ts_frame *rep_frame = &hyn_data->rp_buf;
    struct input_dev *dev = hyn_data->input_dev;
    struct hyn_plat_data *dt = &hyn_data->plat_data;
    bool notify_prox = false;
    u16 xpos,ypos;
    if (READ_ONCE(ts_data->stopping))
        return;
    if (hyn_fun->tp_report() < 0)
        return;
    mutex_lock(&ts_data->mutex_report);
    if(rep_frame->report_need & REPORT_KEY){ //key
#if KEY_USED_POS_REPORT
        rep_frame->pos_info[0].pos_id = 0;
        rep_frame->pos_info[0].pos_x = dt->key_x_coords[rep_frame->key_id];
        rep_frame->pos_info[0].pos_y = dt->key_y_coords;
        rep_frame->pos_info[0].pres_z = 100;
        touch_updata(0,rep_frame->key_state ? 1:0);
#else
        input_report_key(dev,dt->key_code[rep_frame->key_id],rep_frame->key_state ? 1:0); 
#endif
        if(rep_frame->key_state==0){
            rep_frame->report_need &= ~REPORT_KEY;
        }
        input_sync(dev);
        HYN_INFO2("report keyid:%d keycode:%d",rep_frame->key_id,dt->key_code[rep_frame->key_id]);
    }

    if(rep_frame->report_need & REPORT_POS){
        if (ts_data->display_blanked && ts_data->prox_is_enable) {
            rep_frame->report_need &= ~REPORT_POS;
        } else {
            u8 i;
            if(rep_frame->rep_num == 0){
                release_all_finger(ts_data);
                rep_frame->report_need &= ~REPORT_POS;
            }
            else{
                u8 touch_down = 0;
                for(i = 0; i < rep_frame->rep_num; i++){
                    HYN_INFO2("id,%d,xy,%d,%d",rep_frame->pos_info[i].pos_id,rep_frame->pos_info[i].pos_x,rep_frame->pos_info[i].pos_y);
                    if(dt->swap_xy){
                        xpos = rep_frame->pos_info[i].pos_y;
                        ypos = rep_frame->pos_info[i].pos_x;
                    }
                    else{
                        xpos = rep_frame->pos_info[i].pos_x;
                        ypos = rep_frame->pos_info[i].pos_y;
                    }
                    if(ypos > dt->y_resolution || xpos > dt->x_resolution || rep_frame->pos_info[i].pos_id >= ts_data->plat_data.max_touch_num){
                        HYN_ERROR("Please check dts or FW config !!!");
                        continue;
                    }
                    if(dt->reverse_x){
                        xpos = dt->x_resolution-xpos;
                    }
                    if(dt->reverse_y){
                        ypos = dt->y_resolution-ypos;
                    }
                    rep_frame->pos_info[i].pos_x = xpos;
                    rep_frame->pos_info[i].pos_y = ypos;
                    touch_updata(i,rep_frame->pos_info[i].event? 1:0);
                    if(rep_frame->pos_info[i].event) touch_down++;
                }
                if(touch_down==0){
                    input_report_key(dev, BTN_TOUCH, 0);
#if HYN_MT_PROTOCOL_B_EN==0
                    input_mt_sync(dev);
#endif
                }
            }
            rep_frame->report_need &= ~REPORT_POS;
            input_sync(dev);
        }
    }
    if (rep_frame->report_need & REPORT_PROX) {
        rep_frame->report_need &= ~REPORT_PROX;
        notify_prox = true;
    }
#if (HYN_GESTURE_EN)
    if (rep_frame->report_need & REPORT_GES) {
        hyn_gesture_report(ts_data);
        rep_frame->report_need &= ~REPORT_GES;
    }
#endif
    mutex_unlock(&ts_data->mutex_report);
    if (notify_prox) {
        pm_wakeup_event(ts_data->dev, 500);
        sysfs_notify(&ts_data->dev->kobj, NULL, "hyn_prox_state");
    }
}

static void hyn_esdcheck_work(struct work_struct *work)
{
#if ESD_CHECK_EN
    int ret;
    HYN_ENTER(); 
    ret = hyn_protocol_try_begin(hyn_data);
    if (ret) {
        if (ret == -EAGAIN && !READ_ONCE(hyn_data->stopping))
            queue_delayed_work(hyn_data->hyn_workqueue, &hyn_data->esdcheck_work,
                               msecs_to_jiffies(1000));
        return;
    }
    ret = hyn_fun->tp_check_esd();
    // HYN_INFO("esd:%04x",ret);
    if(hyn_data->esd_last_value != ret){
        hyn_data->esd_fail_cnt = 0;
        hyn_data->esd_last_value = ret;
    }
    else{
        hyn_data->esd_fail_cnt++;
        if(hyn_data->esd_fail_cnt > 2){
            hyn_data->esd_fail_cnt = 0;
            hyn_power_source_ctrl(0);
            mdelay(1);
            hyn_power_source_ctrl(1);
            hyn_fun->tp_rest();
        }
    }
    hyn_protocol_end(hyn_data);
    if (!READ_ONCE(hyn_data->stopping))
        queue_delayed_work(hyn_data->hyn_workqueue, &hyn_data->esdcheck_work,
                           msecs_to_jiffies(1000));
#endif
}


static void hyn_prox_set_irq_wake(struct hyn_ts_data *ts_data, bool enable)
{
    if (!ts_data->irq_registered)
        return;
    if (enable && !ts_data->prox_irq_wake_enabled) {
        if (enable_irq_wake(ts_data->gpio_irq) == 0)
            ts_data->prox_irq_wake_enabled = true;
    } else if (!enable && ts_data->prox_irq_wake_enabled) {
        disable_irq_wake(ts_data->gpio_irq);
        ts_data->prox_irq_wake_enabled = false;
    }
}

static void hyn_gesture_clear_irq_wake_locked(struct hyn_ts_data *ts_data, bool restore_type)
{
    int ret;

    if (!ts_data->gesture_irq_wake_enabled)
        return;
    if (ts_data->irq_registered) {
        if (restore_type)
            hyn_irq_set(ts_data, DISABLE);
        ret = disable_irq_wake(ts_data->gpio_irq);
        if (restore_type)
            ret |= irq_set_irq_type(ts_data->gpio_irq, ts_data->plat_data.irq_gpio_flags);
        if (ret < 0)
            HYN_ERROR("gesture irq_set_irq failed");
        if (restore_type)
            hyn_irq_set(ts_data, ENABLE);
    }
    ts_data->gesture_irq_wake_enabled = false;
}

static void hyn_suspend_enter_sleep_locked(struct hyn_ts_data *ts_data)
{
    int ret = 0;

    if (ts_data->gesture_is_enable) {
        hyn_irq_set(ts_data, DISABLE);
        if (!ts_data->gesture_irq_wake_enabled) {
            ret = enable_irq_wake(ts_data->gpio_irq);
            if (ret == 0)
                ts_data->gesture_irq_wake_enabled = true;
        }
        ret |= irq_set_irq_type(ts_data->gpio_irq,
                                IRQF_TRIGGER_FALLING | IRQF_NO_SUSPEND | IRQF_ONESHOT);
        if (ret < 0)
            HYN_ERROR("gesture irq_set_irq failed");
        hyn_fun->tp_set_workmode(GESTURE_MODE, 0);
        hyn_irq_set(ts_data, ENABLE);
        hyn_power_source_ctrl(1);
    } else {
        hyn_fun->tp_supend();
        if (!IS_ERR_OR_NULL(ts_data->plat_data.pinctl))
            pinctrl_select_state(ts_data->plat_data.pinctl, ts_data->plat_data.pin_suspend);
        hyn_power_source_ctrl(0);
    }
}

static ssize_t hyn_prox_enable_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct hyn_ts_data *ts_data = dev_get_drvdata(dev);
    u8 enabled = 0;

    if (!ts_data)
        return -ENODEV;
    mutex_lock(&ts_data->mutex_report);
    enabled = ts_data->prox_is_enable ? 1 : 0;
    mutex_unlock(&ts_data->mutex_report);
    return snprintf(buf, PAGE_SIZE, "%u\n", enabled);
}

static ssize_t hyn_prox_enable_store(struct device *dev, struct device_attribute *attr,
                                     const char *buf, size_t count)
{
    struct hyn_ts_data *ts_data = dev_get_drvdata(dev);
    bool enable;
    bool already_enabled;
    int ret;

    if (!ts_data || !hyn_fun || !hyn_fun->tp_prox_handle)
        return -EOPNOTSUPP;
    ret = kstrtobool(buf, &enable);
    if (ret)
        return ret;
    mutex_lock(&ts_data->mutex_fs);
    ret = hyn_protocol_begin(ts_data);
    if (ret) {
        mutex_unlock(&ts_data->mutex_fs);
        return ret;
    }
    mutex_lock(&ts_data->mutex_report);
    already_enabled = ts_data->prox_is_enable != 0;
    mutex_unlock(&ts_data->mutex_report);

    if (enable) {
        bool woke_for_prox = false;
        if (already_enabled && (!ts_data->display_blanked || ts_data->ic_kept_awake_for_prox)) {
            if (ts_data->display_blanked)
                hyn_prox_set_irq_wake(ts_data, true);
            ret = 0;
        } else {
            if (ts_data->display_blanked && !ts_data->ic_kept_awake_for_prox) {
                hyn_gesture_clear_irq_wake_locked(ts_data, true);
                if (!IS_ERR_OR_NULL(ts_data->plat_data.pinctl))
                    pinctrl_select_state(ts_data->plat_data.pinctl, ts_data->plat_data.pin_active);
                hyn_power_source_ctrl(1);
                hyn_fun->tp_resum();
                ts_data->ic_kept_awake_for_prox = true;
                woke_for_prox = true;
            }
            ret = hyn_fun->tp_prox_handle(1);
            if (ret < 0)
                ret = -EIO;
            if (!ret && ts_data->display_blanked) {
                hyn_prox_set_irq_wake(ts_data, true);
            } else if (ret < 0 && woke_for_prox) {
                ts_data->ic_kept_awake_for_prox = false;
                hyn_suspend_enter_sleep_locked(ts_data);
            }
        }
    } else {
        if (ts_data->display_blanked && !ts_data->ic_kept_awake_for_prox) {
            mutex_lock(&ts_data->mutex_report);
            ts_data->prox_is_enable = 0;
            ts_data->prox_state = PS_FAR_AWAY;
            ts_data->prox_ts_ns = ktime_get_boottime_ns();
            mutex_unlock(&ts_data->mutex_report);
            hyn_prox_set_irq_wake(ts_data, false);
            ret = 0;
        } else {
            ret = hyn_fun->tp_prox_handle(0);
            if (ret < 0)
                ret = -EIO;
            hyn_prox_set_irq_wake(ts_data, false);
            if (ts_data->display_blanked && ts_data->ic_kept_awake_for_prox) {
                ts_data->ic_kept_awake_for_prox = false;
                hyn_suspend_enter_sleep_locked(ts_data);
            }
        }
    }
    hyn_protocol_end(ts_data);
    mutex_unlock(&ts_data->mutex_fs);
    return ret < 0 ? (ssize_t)ret : (ssize_t)count;
}

static ssize_t hyn_prox_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct hyn_ts_data *ts_data = dev_get_drvdata(dev);
    u8 state;
    u64 ts_ns;

    if (!ts_data)
        return -ENODEV;
    mutex_lock(&ts_data->mutex_report);
    state = (ts_data->prox_state == PS_NEAR) ? PS_NEAR : PS_FAR_AWAY;
    ts_ns = ts_data->prox_ts_ns;
    mutex_unlock(&ts_data->mutex_report);
    return snprintf(buf, PAGE_SIZE, "%u %llu\n", state, (unsigned long long)ts_ns);
}

static DEVICE_ATTR(hyn_prox_enable, 0660, hyn_prox_enable_show, hyn_prox_enable_store);
static DEVICE_ATTR(hyn_prox_state, 0440, hyn_prox_state_show, NULL);

static struct attribute *hyn_prox_attrs[] = {
    &dev_attr_hyn_prox_enable.attr,
    &dev_attr_hyn_prox_state.attr,
    NULL,
};

static const struct attribute_group hyn_prox_attr_group = {
    .attrs = hyn_prox_attrs,
};

static int hyn_prox_init(struct hyn_ts_data *ts_data)
{
    int ret;

    ts_data->prox_is_enable = 0;
    ts_data->prox_state = PS_FAR_AWAY;
    ts_data->prox_ts_ns = ktime_get_boottime_ns();
    ret = sysfs_create_group(&ts_data->dev->kobj, &hyn_prox_attr_group);
    if (ret) {
        HYN_ERROR("prox sysfs_create_group failed: %d", ret);
        return ret;
    }
    ts_data->prox_registered = true;
    return 0;
}

static void hyn_prox_remove_sysfs(struct hyn_ts_data *ts_data)
{
    if (ts_data->prox_registered) {
        sysfs_remove_group(&ts_data->dev->kobj, &hyn_prox_attr_group);
        ts_data->prox_registered = false;
    }
}

static void hyn_resum(struct device *dev)
{
    int ret = 0;
    u8 glove_buf[] = {
        0xD0, 0x01, 0x00, 0x00,
        0x01, 0x20, 0x0F, 0x08, 0x02,
        0x02, 0x00, 0x00, 0x88, 0x01,
        0x00, 0x05, 0x05, 0x01, 0x06,
        0x07, 0x03, 0xC8, 0x14, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x80,
        0x01, 0x03, 0x03
    };
    HYN_ENTER();
    mutex_lock(&hyn_data->mutex_fs);
    if (hyn_protocol_begin(hyn_data)) {
        mutex_unlock(&hyn_data->mutex_fs);
        return;
    }
#if (HYN_WAKE_LOCK_EN==1)
    wake_unlock(&hyn_data->tp_wakelock);
#endif
    hyn_data->display_blanked = false;
    if (hyn_data->ic_kept_awake_for_prox) {
        hyn_prox_set_irq_wake(hyn_data, false);
        hyn_gesture_clear_irq_wake_locked(hyn_data, true);
        hyn_data->ic_kept_awake_for_prox = false;
    } else {
        if(!IS_ERR_OR_NULL(hyn_data->plat_data.pinctl)){
          pinctrl_select_state(hyn_data->plat_data.pinctl, hyn_data->plat_data.pin_active);  
        }
        hyn_power_source_ctrl(1);
        hyn_fun->tp_resum();
        if (hyn_data->prox_is_enable && hyn_fun->tp_prox_handle) {
            hyn_fun->tp_prox_handle(1);
        }
        hyn_gesture_clear_irq_wake_locked(hyn_data, true);
    }
    mutex_lock(&hyn_data->mutex_report);
    release_all_finger(hyn_data);
    input_sync(hyn_data->input_dev);
    mutex_unlock(&hyn_data->mutex_report);

    if (hyn_data->glove_state) {
        ret = hyn_write_data(hyn_data, glove_buf, 4, 29);
        ret |= hyn_wr_reg(hyn_data, 0xD0000611, 4, 0, 0);
        mdelay(1);
        ret |= hyn_wr_reg(hyn_data, 0xD0000DAB, 4, 0, 0);
    }
    hyn_protocol_end(hyn_data);
    mutex_unlock(&hyn_data->mutex_fs);
}

static void hyn_suspend(struct device *dev)
{
    HYN_ENTER();
    mutex_lock(&hyn_data->mutex_fs);
    if (hyn_protocol_begin(hyn_data)) {
        mutex_unlock(&hyn_data->mutex_fs);
        return;
    }
#if (HYN_WAKE_LOCK_EN==1)
    wake_lock(&hyn_data->tp_wakelock);
#endif
    hyn_data->display_blanked = true;
    if (hyn_data->prox_is_enable == 1) {
        hyn_data->ic_kept_awake_for_prox = true;
        hyn_prox_set_irq_wake(hyn_data, true);
        mutex_lock(&hyn_data->mutex_report);
        release_all_finger(hyn_data);
        input_sync(hyn_data->input_dev);
        mutex_unlock(&hyn_data->mutex_report);
    } else {
        hyn_suspend_enter_sleep_locked(hyn_data);
    }
    hyn_protocol_end(hyn_data);
    mutex_unlock(&hyn_data->mutex_fs);
}

static void hyn_updata_fw_work(struct work_struct *work)
{
    int ret = 0;
    mutex_lock(&hyn_data->mutex_fs);
    if (hyn_protocol_begin(hyn_data)) {
        mutex_unlock(&hyn_data->mutex_fs);
        return;
    }
    if(!IS_ERR_OR_NULL(hyn_data->fw_updata_addr)){
        ret = hyn_fun->tp_updata_fw(hyn_data->fw_updata_addr,hyn_data->fw_updata_len);
    }
    else{
        HYN_ERROR("fw_updata_addr is erro");
    }
    hyn_protocol_end(hyn_data);
    mutex_unlock(&hyn_data->mutex_fs);
}

static void hyn_resum_work(struct work_struct *work)
{
    if (READ_ONCE(hyn_data->stopping))
        return;
    hyn_resum(hyn_data->dev);
}

static irqreturn_t hyn_irq_handler(int irq, void *data)
{
    struct hyn_ts_data *ts_data = data;

    if (READ_ONCE(ts_data->stopping))
        return IRQ_HANDLED;
    if (READ_ONCE(ts_data->suspended) &&
        !wait_event_timeout(ts_data->wait_resume,
                            !READ_ONCE(ts_data->suspended) ||
                            READ_ONCE(ts_data->stopping),
                            msecs_to_jiffies(1000)))
        return IRQ_HANDLED;
    if (READ_ONCE(ts_data->stopping))
        return IRQ_HANDLED;
    atomic_set(&ts_data->hyn_irq_flg, 1);
    if (ts_data->work_mode < DIFF_MODE) {
        mutex_lock(&ts_data->mutex_protocol);
        if (!READ_ONCE(ts_data->stopping))
            hyn_irq_report_work(NULL);
        mutex_unlock(&ts_data->mutex_protocol);
    } else {
        wake_up(&ts_data->wait_irq);
    }
    return IRQ_HANDLED;
}

#if defined(CONFIG_FB)
static int fb_notifier_callback(struct notifier_block *self, unsigned long event, void *data)
{
    struct fb_event *evdata = data;
    int *blank = NULL;

    if (event != MINDONE_FB_EVENT_BLANK) {
        HYN_INFO("event(%lu) do not need process\n", event);
        return 0;
    }

    blank = evdata->data;
    HYN_INFO("FB event:%lu,blank:%d", event, *blank);
    if(hyn_data->old_fb_state == *blank){
        return 0;
    }

    if(*blank == FB_BLANK_UNBLANK){
        queue_work(hyn_data->hyn_workqueue, &hyn_data->work_resume);
    }
    else{
        cancel_work_sync(&hyn_data->work_resume);
        hyn_suspend(hyn_data->dev);
    }
    hyn_data->old_fb_state = *blank;

    return 0;
}
/* drv add by chenjiaxi, add drm mediatek v2, begin */
#elif IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
extern int drv_mtk_disp_sub_notifier_register(const char *source, struct notifier_block *nb);
extern int drv_mtk_disp_sub_notifier_unregister(struct notifier_block *nb);

static int drv_mtk_disp_sub_notifier_callback(struct notifier_block *self, unsigned long val, void *v)
{
    int *data = (int *)v;

	// HYN_INFO("FB val:%lu, data:%d", val, *data);

	if (val == MTK_DISP_EVENT_BLANK) {
		if (*data == MTK_DISP_BLANK_UNBLANK) {
			hyn_resum(hyn_data->dev);
			return NOTIFY_OK;
		}
	} else if (val == MTK_DISP_EARLY_EVENT_BLANK) {
		if (*data == MTK_DISP_BLANK_POWERDOWN) {
			hyn_suspend(hyn_data->dev);
			return NOTIFY_OK;
		}
	}

    return NOTIFY_DONE;
}
/* drv add by chenjiaxi, add drm mediatek v2, end */
#elif defined(CONFIG_HAS_EARLYSUSPEND)
static void hyn_ts_early_suspend(struct early_suspend *handler)
{
    hyn_suspend(hyn_data->dev);
}
static void hyn_ts_late_resume(struct early_suspend *handler)
{
    hyn_resum(hyn_data->dev);
}
#else
static int mindone_disp_notifier_callback(struct notifier_block *self,
                                          unsigned long val, void *v)
{
    int *blank = (int *)v;

    if (!blank || READ_ONCE(hyn_data->stopping))
        return NOTIFY_DONE;
    if (val == MTK_DISP_EARLY_EVENT_BLANK && *blank == MTK_DISP_BLANK_POWERDOWN) {
        cancel_work_sync(&hyn_data->work_resume);
        hyn_suspend(hyn_data->dev);
        return NOTIFY_OK;
    }
    if (val == MTK_DISP_EVENT_BLANK && *blank == MTK_DISP_BLANK_UNBLANK) {
        queue_work(hyn_data->hyn_workqueue, &hyn_data->work_resume);
        return NOTIFY_OK;
    }
    return NOTIFY_DONE;
}
#endif

#ifdef I2C_PORT
static void hyn_ts_remove_locked(struct i2c_client *client);
static int hyn_ts_probe_locked(struct i2c_client *client)
#else

#ifdef CONFIG_BUS_SPI
static struct mt_chip_conf hyn_mt_spi_conf = {
    .setuptime = 100,
    .holdtime = 100,
    .high_time = 25,
    .low_time = 25,
    .cs_idletime = 2,
    .ulthgh_thrsh = 0,
    .cpol = 0,
    .cpha = 0,
    .rx_mlsb = 1,
    .tx_mlsb = 1,
    .tx_endian = 0,
    .rx_endian = 0,
    .com_mod = DMA_TRANSFER,/*FIFO_TRANSFER,*/
    .pause = 1, /*0 : twice cs   1: one cs*/
    .finish_intr = 1,
    .deassert = 0,
    .ulthigh = 0,
    .tckdly = 0,
};
#endif

static void hyn_ts_remove_locked(struct spi_device *client);
static int hyn_ts_probe_locked(struct spi_device *client)
#endif
{
    int ret = 0;
    u16 bus_type;
    struct hyn_ts_data *ts_data = 0;

    HYN_ENTER();
    HYN_INFO(HYN_DRIVER_VERSION);
#ifdef I2C_PORT
    if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) {
        HYN_ERROR("I2C not supported");
        return -ENODEV;
    }
    bus_type = BUS_I2C;
#else
    client->mode = SPI_MODE;
	client->max_speed_hz = SPI_CLOCK_FREQ;
	client->bits_per_word = 8;

#ifdef CONFIG_BUS_SPI
    client->controller_data = (void *)&hyn_mt_spi_conf;
#endif

    if (spi_setup(client) < 0){
        HYN_ERROR("SPI not supported");
        return -ENODEV;
    }
    bus_type = BUS_SPI;
#endif
    if(!IS_ERR_OR_NULL(hyn_data)){
        HYN_ERROR("other dev is insmode");
        return -ENOMEM;
    }
    ts_data = kzalloc(sizeof(*ts_data), GFP_KERNEL);
    if (!ts_data) {
        HYN_ERROR("alloc ts data failed");
        return -ENOMEM;
    }
    ts_data->bus_type = bus_type;
    ts_data->rp_buf.key_id = 0xFF;
    ts_data->work_mode = NOMAL_MODE;
    ts_data->log_level = 0;
    
    hyn_data = ts_data;
    ts_data->client = client;
    ts_data->dev = &client->dev;
    dev_set_drvdata(ts_data->dev, ts_data);
    ts_data->plat_data.irq_gpio = -EINVAL;
    ts_data->plat_data.reset_gpio = -EINVAL;
    ts_data->plat_data.vdd_gpio = -EINVAL;
    init_waitqueue_head(&ts_data->wait_irq);
    init_waitqueue_head(&ts_data->wait_resume);

    #if (I2C_USE_DMA==2)
        ts_data->dev->coherent_dma_mask = DMA_BIT_MASK(32);
        ts_data->dma_buff_va = (u8 *)dma_alloc_coherent(ts_data->dev,
                        2048, &ts_data->dma_buff_pa, GFP_KERNEL);
        if (!ts_data->dma_buff_va) {
            HYN_ERROR("Allocate I2C DMA Buffer fail");
        }
    #endif
    ret = hyn_parse_dt(ts_data);
    if(ret){
        HYN_ERROR("hyn_parse_dt failed");
        goto FREE_RESOURCE;
    }

    ret = hyn_poweron(ts_data);
    if(ret){
        HYN_ERROR("hyn_poweron failed");
        goto FREE_RESOURCE;
    }
    // spin_lock_init(&ts_data->irq_lock);
    mutex_init(&ts_data->mutex_report);
    mutex_init(&ts_data->mutex_bus);
    mutex_init(&ts_data->mutex_fs);
    mutex_init(&ts_data->mutex_protocol);
    mutex_init(&ts_data->mutex_control);
    ret = hyn_check_ic(ts_data);
    if(ret){
        HYN_ERROR("hyn_check_ic failed");
        goto FREE_RESOURCE;
    }

    INIT_WORK(&ts_data->work_report,hyn_irq_report_work);
    INIT_WORK(&ts_data->work_updata_fw,hyn_updata_fw_work);
    INIT_WORK(&ts_data->work_resume,hyn_resum_work);
    INIT_DELAYED_WORK(&ts_data->esdcheck_work,hyn_esdcheck_work);

    ts_data->hyn_workqueue = create_singlethread_workqueue("hyn_wq");
    if (IS_ERR_OR_NULL(ts_data->hyn_workqueue)){
        HYN_ERROR("create work queue failed");
        ret = -ENOMEM;
        goto FREE_RESOURCE;
    }
    
    ret = hyn_input_dev_init(ts_data);
    if(ret){
        if(!IS_ERR_OR_NULL(ts_data->input_dev)){
            input_set_drvdata(ts_data->input_dev, NULL);
            input_free_device(ts_data->input_dev);
            ts_data->input_dev = NULL;
        }
        HYN_ERROR("hyn_input_dev_init failed");
        goto FREE_RESOURCE;
    }
    ret = input_register_device(ts_data->input_dev);
    if(ret){
        HYN_ERROR("input_register_device failed");
        goto FREE_RESOURCE;
    }

    ts_data->input_registered = true;
#if (HYN_WAKE_LOCK_EN==1)
    wake_lock_init(&ts_data->tp_wakelock, WAKE_LOCK_SUSPEND, "suspend_tp_lock");
#endif

#if (HYN_GESTURE_EN)
    ret = hyn_gesture_init(ts_data);
    if(ret){
        HYN_ERROR("gesture_init failed");
        goto FREE_RESOURCE;
    }
    ts_data->gesture_registered = true;
#endif

    ts_data->gpio_irq =  gpio_to_irq(ts_data->plat_data.irq_gpio);
    ret = request_threaded_irq(ts_data->gpio_irq, NULL, hyn_irq_handler,
                                (IRQF_TRIGGER_FALLING | IRQF_ONESHOT), HYN_DRIVER_NAME, ts_data);
    if(ret){
        HYN_ERROR("request_threaded_irq failed");
        goto FREE_RESOURCE;
    }
    ts_data->irq_registered = true;
    atomic_set(&ts_data->irq_is_disable,ENABLE);
    hyn_irq_set(ts_data , DISABLE);
#if defined(CONFIG_FB)
    ts_data->fb_notif.notifier_call = fb_notifier_callback;
    ret = fb_register_client(&ts_data->fb_notif);
    if (ret) {
        HYN_ERROR("register fb_notifier failed: %d", ret);
    }
/* drv add by chenjiaxi, add drm mediatek v2, begin */
#elif IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
    ts_data->drv_mtk_disp_sub_notif.notifier_call = drv_mtk_disp_sub_notifier_callback;
    ret = drv_mtk_disp_sub_notifier_register("hyn", &ts_data->drv_mtk_disp_sub_notif);
    if (ret)
        HYN_ERROR("register drv_mtk_disp_sub_notifier_register failed: %d", ret);
/* drv add by chenjiaxi, add drm mediatek v2, end */
#elif defined(CONFIG_HAS_EARLYSUSPEND)
    ts_data->early_suspend.level = EARLY_SUSPEND_LEVEL_BLANK_SCREEN + 1;
    ts_data->early_suspend.suspend = hyn_ts_early_suspend;
    ts_data->early_suspend.resume = hyn_ts_late_resume;
    register_early_suspend(&ts_data->early_suspend);
    ret = 0;
#else
    ts_data->mindone_disp_nb.notifier_call = mindone_disp_notifier_callback;
    ret = mtk_disp_notifier_register("hyn_ts", &ts_data->mindone_disp_nb);
    if (ret)
        HYN_ERROR("mtk_disp_notifier_register failed: %d", ret);
#endif
    if (ret)
        goto FREE_RESOURCE;
    ts_data->notifier_registered = true;
    ret = hyn_create_sysfs(ts_data);
    if (ret)
        goto FREE_RESOURCE;
#if (HYN_APK_DEBUG_EN)
    ret = hyn_tool_fs_int(ts_data);
    if (ret)
        goto FREE_RESOURCE;
#endif
    device_init_wakeup(ts_data->dev, true);
    ret = hyn_prox_init(ts_data);
    if (ret)
        goto FREE_RESOURCE;
    ts_data->proximity_initialized = true;
    hyn_irq_set(ts_data,ENABLE);
    hyn_esdcheck_switch(ts_data,ENABLE);

#if HYN_POWER_ON_UPDATA
    if(ts_data->need_updata_fw){
        queue_work(ts_data->hyn_workqueue,&ts_data->work_updata_fw);
    }
#endif
    return 0;
FREE_RESOURCE:
    hyn_ts_remove_locked(client);
    return ret;
}


#ifdef I2C_PORT
static void hyn_ts_remove_locked(struct i2c_client *client)
#else
static void hyn_ts_remove_locked(struct spi_device *client)
#endif
{
    struct hyn_ts_data *ts_data = dev_get_drvdata(&client->dev);

    if (!ts_data)
        return;
    WRITE_ONCE(ts_data->stopping, true);
    wake_up(&ts_data->wait_resume);
    wake_up(&ts_data->wait_irq);
    if (ts_data->notifier_registered) {
#if defined(CONFIG_FB)
        fb_unregister_client(&ts_data->fb_notif);
#elif IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
        drv_mtk_disp_sub_notifier_unregister(&ts_data->drv_mtk_disp_sub_notif);
#elif defined(CONFIG_HAS_EARLYSUSPEND)
        unregister_early_suspend(&ts_data->early_suspend);
#else
        mtk_disp_notifier_unregister(&ts_data->mindone_disp_nb);
#endif
        ts_data->notifier_registered = false;
    }
#if HYN_APK_DEBUG_EN
    hyn_tool_fs_exit();
#endif
    hyn_release_sysfs(ts_data);
    if (ts_data->proximity_initialized) {
        hyn_prox_remove_sysfs(ts_data);
        ts_data->proximity_initialized = false;
    }
#if HYN_GESTURE_EN
    if (ts_data->gesture_registered)
        hyn_gesture_exit(ts_data);
#endif
    if (ts_data->irq_registered)
        disable_irq(ts_data->gpio_irq);
    if (ts_data->hyn_workqueue) {
        cancel_work_sync(&ts_data->work_resume);
        cancel_work_sync(&ts_data->work_updata_fw);
        cancel_delayed_work_sync(&ts_data->esdcheck_work);
        cancel_work_sync(&ts_data->work_report);
        destroy_workqueue(ts_data->hyn_workqueue);
        ts_data->hyn_workqueue = NULL;
    }
    hyn_prox_set_irq_wake(ts_data, false);
    hyn_gesture_clear_irq_wake_locked(ts_data, false);
    device_init_wakeup(ts_data->dev, false);
    if (ts_data->irq_registered) {
        free_irq(ts_data->gpio_irq, ts_data);
        ts_data->irq_registered = false;
    }
    if (ts_data->input_dev) {
        if (ts_data->input_registered)
            input_unregister_device(ts_data->input_dev);
        else
            input_free_device(ts_data->input_dev);
        ts_data->input_dev = NULL;
    }
    if (ts_data->irq_gpio_requested)
        gpio_free(ts_data->plat_data.irq_gpio);
    if (ts_data->reset_gpio_requested)
        gpio_free(ts_data->plat_data.reset_gpio);
    if (ts_data->vdd_gpio_requested)
        gpio_free(ts_data->plat_data.vdd_gpio);
    hyn_power_source_ctrl(0);
    if (!IS_ERR_OR_NULL(ts_data->plat_data.vdd_ana))
        regulator_put(ts_data->plat_data.vdd_ana);
    if (!IS_ERR_OR_NULL(ts_data->plat_data.vdd_i2c))
        regulator_put(ts_data->plat_data.vdd_i2c);
#if I2C_USE_DMA == 2
    if (ts_data->dma_buff_va)
        dma_free_coherent(ts_data->dev, 2048,
                          ts_data->dma_buff_va, ts_data->dma_buff_pa);
#endif
    vfree(ts_data->fw_dump_buffer);
    ts_data->fw_dump_buffer = NULL;
    dev_set_drvdata(ts_data->dev, NULL);
    hyn_data = NULL;
    hyn_fun = NULL;
    kfree(ts_data);
}

#ifdef I2C_PORT
static int hyn_ts_probe(struct i2c_client *client)
#else
static int hyn_ts_probe(struct spi_device *client)
#endif
{
    int ret;

    mutex_lock(&hyn_lifecycle_lock);
    ret = hyn_ts_probe_locked(client);
    mutex_unlock(&hyn_lifecycle_lock);
    return ret;
}

#ifdef I2C_PORT
static void hyn_ts_remove(struct i2c_client *client)
#else
static void hyn_ts_remove(struct spi_device *client)
#endif
{
    mutex_lock(&hyn_lifecycle_lock);
    hyn_ts_remove_locked(client);
    mutex_unlock(&hyn_lifecycle_lock);
}

#ifdef I2C_PORT
static const struct i2c_device_id hyn_id_table[] = {
    {.name = HYN_DRIVER_NAME, .driver_data = 0,},
    {},
};

static int hyn_i2c_suspend_noirq(struct device *dev)
{
    struct hyn_ts_data *ts_data = dev_get_drvdata(dev);

    if (ts_data)
        WRITE_ONCE(ts_data->suspended, true);
    return 0;
}

static int hyn_i2c_resume_noirq(struct device *dev)
{
    struct hyn_ts_data *ts_data = dev_get_drvdata(dev);

    if (ts_data) {
        WRITE_ONCE(ts_data->suspended, false);
        wake_up(&ts_data->wait_resume);
    }
    return 0;
}

static const struct dev_pm_ops hyn_ts_pm_ops = {
    NOIRQ_SYSTEM_SLEEP_PM_OPS(hyn_i2c_suspend_noirq, hyn_i2c_resume_noirq)
};

static struct i2c_driver hyn_ts_driver = {
    .probe = hyn_ts_probe,
    .remove = hyn_ts_remove,
    .driver = {
        .name = HYN_DRIVER_NAME,
        .owner = THIS_MODULE,
        .of_match_table = hyn_of_match_table,
        .pm = pm_sleep_ptr(&hyn_ts_pm_ops),
        .probe_type = PROBE_PREFER_ASYNCHRONOUS,
    },
    .id_table = hyn_id_table,
};
#else
static struct spi_driver hyn_ts_driver = {
	.driver = {
		   .name = HYN_DRIVER_NAME,
		   .of_match_table = hyn_of_match_table,
		   .owner = THIS_MODULE,
		   },
	.probe = hyn_ts_probe,
	.remove = hyn_ts_remove,
};
#endif

static int __init hyn_ts_init(void)
{
    int ret = 0;
    HYN_ENTER();
#ifdef I2C_PORT  
    ret = i2c_add_driver(&hyn_ts_driver);
#else
    ret = spi_register_driver(&hyn_ts_driver);
#endif
    if (ret) {
        HYN_ERROR("add i2c driver failed");
        return -ENODEV;
    }
    return 0;
}

static void __exit hyn_ts_exit(void)
{
    HYN_ENTER();
#ifdef I2C_PORT  
    i2c_del_driver(&hyn_ts_driver);
#else
    spi_unregister_driver(&hyn_ts_driver);
#endif
}

late_initcall(hyn_ts_init);
// module_init(hyn_ts_init);
module_exit(hyn_ts_exit);

MODULE_AUTHOR("Hynitron Driver Team");
MODULE_DESCRIPTION("Hynitron Touchscreen Driver");
MODULE_LICENSE("GPL v2");


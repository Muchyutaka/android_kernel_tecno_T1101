// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LENGTH_FOR_SNPRINTF 256
#define IMGSENSOR_HW_SENSOR_MAX_NUM 16
#define IMGSENSOR_HW_POWER_INFO_MAX 12
#define IMGSENSOR_HW_POWER_WAIT_MS 500
#define IMGSENSOR_HW_WARM_HOLD_MAX_MS 5000
#define IMGSENSOR_HW_PIN_NONE 0
#define IMGSENSOR_POWER_ON 1
#define IMGSENSOR_POWER_OFF 0
#define IS_MT6873(x) 0
#define IS_MT6853(x) 0
#define IS_MT6833(x) 0

enum IMGSENSOR_RETURN {
    IMGSENSOR_RETURN_SUCCESS = 0,
    IMGSENSOR_RETURN_ERROR = -1,
    IMGSENSOR_RETURN_BUSY = -2,
};

enum IMGSENSOR_SENSOR_IDX {
    IMGSENSOR_SENSOR_IDX_MIN_NUM = 0,
    IMGSENSOR_SENSOR_IDX_MAIN = 0,
    IMGSENSOR_SENSOR_IDX_SUB = 1,
    IMGSENSOR_SENSOR_IDX_MAX_NUM = 2,
    IMGSENSOR_SENSOR_IDX_NONE = -1,
};

enum IMGSENSOR_HW_POWER_STATUS {
    IMGSENSOR_HW_POWER_STATUS_OFF = 0,
    IMGSENSOR_HW_POWER_STATUS_ON = 1,
};

struct mutex { int locked; };
struct wait_queue_head { int wakes; };
struct work_struct { int dummy; };
struct delayed_work { struct work_struct work; bool armed; unsigned int delay_ms; };

#define mutex_lock(m) do { assert(!(m)->locked); (m)->locked = 1; } while (0)
#define mutex_unlock(m) do { assert((m)->locked); (m)->locked = 0; } while (0)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define pr_info(...) do { if (0) printf(__VA_ARGS__); } while (0)
#define strscpy(dst, src, sz) do { strncpy((dst), (src), (sz) - 1); (dst)[(sz) - 1] = '\0'; } while (0)
#define wake_up_all(wq) ((wq)->wakes++)
#define msecs_to_jiffies(ms) ((unsigned long)(ms))
#define jiffies_to_msecs(j) ((unsigned int)(j))
#define wait_event_timeout(wq, cond, rem) ((void)(wq), (void)(cond), (rem))
#define to_delayed_work(w) ((struct delayed_work *)(w))
#define container_of(ptr, type, member) ((type *)((char *)(ptr) - __builtin_offsetof(type, member)))

static unsigned long jiffies = 1000;
static int system_wq_dummy;
#define system_wq (&system_wq_dummy)

static void cancel_delayed_work(struct delayed_work *dw) { dw->armed = false; }
static void cancel_delayed_work_sync(struct delayed_work *dw) { dw->armed = false; }
static void mod_delayed_work(void *wq, struct delayed_work *dw, unsigned long d)
{
    (void)wq;
    dw->armed = true;
    dw->delay_ms = (unsigned int)d;
}

struct IMGSENSOR_HW_POWER_SEQ { char *name; };
static struct IMGSENSOR_HW_POWER_SEQ platform_power_sequence[1];
static struct IMGSENSOR_HW_POWER_SEQ platform_power_sequence_for_mipi_switch[1];
static struct IMGSENSOR_HW_POWER_SEQ platform_power_sequence_for_mt6833[1];
static struct IMGSENSOR_HW_POWER_SEQ sensor_power_sequence[1];

struct IMGSENSOR_SENSOR_LIST { char name[64]; };
struct IMGSENSOR_SENSOR_INST {
    enum IMGSENSOR_SENSOR_IDX sensor_idx;
    struct IMGSENSOR_SENSOR_LIST *psensor_list;
};
struct IMGSENSOR_SENSOR { struct IMGSENSOR_SENSOR_INST inst; };

struct IMGSENSOR_HW {
    unsigned int g_platform_id;
    char *enable_sensor_by_index[IMGSENSOR_SENSOR_IDX_MAX_NUM];
    struct mutex power_mutex;
    struct wait_queue_head power_wait;
    enum IMGSENSOR_SENSOR_IDX power_owner;
    enum IMGSENSOR_SENSOR_IDX rail_owner_idx;
    bool warm_pending;
    bool last_reopen_warm;
    struct IMGSENSOR_HW_POWER_SEQ *warm_platform_seq;
    char warm_sensor_name[64];
    struct delayed_work warm_off_work;
};

static struct IMGSENSOR_HW *g_imgsensor_hw;
static unsigned int warm_hold_ms = 1500;

static int g_on_calls;
static int g_off_calls;
static enum IMGSENSOR_SENSOR_IDX g_last_on_idx = IMGSENSOR_SENSOR_IDX_NONE;
static enum IMGSENSOR_SENSOR_IDX g_last_off_idx = IMGSENSOR_SENSOR_IDX_NONE;
static int g_notify_on;
static int g_notify_off;

static void imgsensor_power_notify(int ev, enum IMGSENSOR_SENSOR_IDX idx, int pin)
{
    (void)idx;
    (void)pin;
    if (ev == IMGSENSOR_POWER_ON)
        g_notify_on++;
    else
        g_notify_off++;
}

static enum IMGSENSOR_RETURN imgsensor_hw_power_sequence(
        struct IMGSENSOR_HW *phw,
        enum IMGSENSOR_SENSOR_IDX sensor_idx,
        enum IMGSENSOR_HW_POWER_STATUS pwr_status,
        struct IMGSENSOR_HW_POWER_SEQ *ppower_sequence,
        char *pcurr_idx,
        bool optional)
{
    (void)phw;
    (void)ppower_sequence;
    (void)pcurr_idx;
    if (!optional)
        return IMGSENSOR_RETURN_SUCCESS;
    if (pwr_status == IMGSENSOR_HW_POWER_STATUS_ON) {
        g_on_calls++;
        g_last_on_idx = sensor_idx;
    } else {
        g_off_calls++;
        g_last_off_idx = sensor_idx;
    }
    return IMGSENSOR_RETURN_SUCCESS;
}

PRODUCTION_FUNCTIONS

static void reset_hw(struct IMGSENSOR_HW *hw)
{
    memset(hw, 0, sizeof(*hw));
    hw->power_owner = IMGSENSOR_SENSOR_IDX_NONE;
    hw->rail_owner_idx = IMGSENSOR_SENSOR_IDX_NONE;
    g_imgsensor_hw = hw;
    warm_hold_ms = 1500;
    g_on_calls = 0;
    g_off_calls = 0;
    g_last_on_idx = IMGSENSOR_SENSOR_IDX_NONE;
    g_last_off_idx = IMGSENSOR_SENSOR_IDX_NONE;
    g_notify_on = 0;
    g_notify_off = 0;
}

int main(void)
{
    struct IMGSENSOR_HW hw;
    struct IMGSENSOR_SENSOR_LIST imx = { .name = "imx766_mipi_raw" };
    struct IMGSENSOR_SENSOR s0 = { .inst = { IMGSENSOR_SENSOR_IDX_MAIN, &imx } };
    struct IMGSENSOR_SENSOR s1 = { .inst = { IMGSENSOR_SENSOR_IDX_SUB, &imx } };

    reset_hw(&hw);
    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(g_on_calls == 1 && g_off_calls == 0);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(!imgsensor_hw_consume_warm_reopen());

    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_OFF) == IMGSENSOR_RETURN_SUCCESS);
    assert(hw.warm_pending && hw.warm_off_work.armed && g_off_calls == 0);

    assert(imgsensor_hw_power(&hw, &s1, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(g_on_calls == 1 && g_off_calls == 0);
    assert(!hw.warm_pending && !hw.warm_off_work.armed);
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_SUB);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(imgsensor_hw_consume_warm_reopen());
    assert(!imgsensor_hw_consume_warm_reopen());

    assert(imgsensor_hw_power(&hw, &s1, IMGSENSOR_HW_POWER_STATUS_OFF) == IMGSENSOR_RETURN_SUCCESS);
    assert(hw.warm_pending && g_off_calls == 0);
    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(g_on_calls == 1 && g_off_calls == 0);
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(imgsensor_hw_consume_warm_reopen());

    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_OFF) == IMGSENSOR_RETURN_SUCCESS);
    assert(hw.warm_pending);
    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(g_off_calls == 1 && g_last_off_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(g_on_calls == 2 && g_last_on_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(!imgsensor_hw_consume_warm_reopen());

    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_OFF) == IMGSENSOR_RETURN_SUCCESS);
    assert(imgsensor_hw_power(&hw, &s1, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(imgsensor_hw_consume_warm_reopen());
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_SUB);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_MAIN);

    assert(imgsensor_hw_power(&hw, &s1, IMGSENSOR_HW_POWER_STATUS_OFF) == IMGSENSOR_RETURN_SUCCESS);
    assert(imgsensor_hw_power(&hw, &s1, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(g_off_calls == 2 && g_last_off_idx == IMGSENSOR_SENSOR_IDX_MAIN);
    assert(g_on_calls == 3 && g_last_on_idx == IMGSENSOR_SENSOR_IDX_SUB);
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_SUB);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_SUB);
    assert(!imgsensor_hw_consume_warm_reopen());

    assert(imgsensor_hw_power(&hw, &s1, IMGSENSOR_HW_POWER_STATUS_OFF) == IMGSENSOR_RETURN_SUCCESS);
    imgsensor_hw_warm_off_work_fn(&hw.warm_off_work.work);
    assert(!hw.warm_pending);
    assert(g_off_calls == 3 && g_last_off_idx == IMGSENSOR_SENSOR_IDX_SUB);
    assert(hw.power_owner == IMGSENSOR_SENSOR_IDX_NONE);
    assert(hw.rail_owner_idx == IMGSENSOR_SENSOR_IDX_NONE);

    hw.last_reopen_warm = true;
    assert(imgsensor_hw_power(&hw, &s0, IMGSENSOR_HW_POWER_STATUS_ON) == IMGSENSOR_RETURN_SUCCESS);
    assert(!imgsensor_hw_consume_warm_reopen());

    puts("PASS imgsensor-warm-handoff host harness");
    return 0;
}

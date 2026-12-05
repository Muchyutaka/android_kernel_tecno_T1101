// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t kal_uint8;
typedef uint16_t kal_uint16;
typedef uint32_t kal_uint32;
typedef uint32_t MUINT32;
typedef uint64_t u64;
typedef bool kal_bool;
#define KAL_TRUE true
#define KAL_FALSE false
#define ERROR_NONE 0
enum MSDK_SCENARIO_ID_ENUM {
    MSDK_SCENARIO_ID_CAMERA_PREVIEW = 0,
    MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG = 1,
    MSDK_SCENARIO_ID_VIDEO_PREVIEW = 2,
    MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO = 3,
    MSDK_SCENARIO_ID_SLIM_VIDEO = 4,
    MSDK_SCENARIO_ID_CUSTOM1 = 5,
    MSDK_SCENARIO_ID_CUSTOM2 = 6,
    MSDK_SCENARIO_ID_CUSTOM3 = 7,
};
enum IMGSENSOR_AE_MODE { IMGSENSOR_AE_MODE_SE = 0, IMGSENSOR_AE_MODE_SKIP = 1 };
typedef int spinlock_t;
static spinlock_t imgsensor_drv_lock;
#define spin_lock(l) ((void)(l))
#define spin_unlock(l) ((void)(l))
#define spin_lock_irqsave(l, f) ((void)(l), (f) = 0)
#define spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define LOG_INF(...) ((void)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define round_up(x, y) ((((x) - 1) | ((y) - 1)) + 1)

struct imgsensor_mode_struct {
    kal_uint32 pclk;
    kal_uint32 linelength;
    kal_uint32 framelength;
};

struct imgsensor_info_struct {
    struct imgsensor_mode_struct pre, cap, normal_video, hs_video, slim_video, custom1, custom2, custom3;
    kal_uint32 margin;
    kal_uint32 min_shutter;
    kal_uint32 max_frame_length;
};

struct IMGSENSOR_AE_FRM_MODE {
    kal_uint32 frame_mode_1;
    kal_uint32 frame_mode_2;
};

struct imgsensor_struct {
    kal_uint32 current_scenario_id;
    kal_uint32 shutter;
    kal_uint32 pclk;
    kal_uint32 line_length;
    kal_uint32 frame_length;
    kal_uint32 min_frame_length;
    kal_uint32 dummy_line;
    kal_bool autoflicker_en;
    kal_uint32 current_ae_effective_frame;
    struct IMGSENSOR_AE_FRM_MODE ae_frm_mode;
};

static struct imgsensor_info_struct imgsensor_info = {
    .pre = {2064000000u, 23424u, 2936u},
    .cap = {2064000000u, 23424u, 2936u},
    .normal_video = {2064000000u, 23424u, 2936u},
    .hs_video = {2064000000u, 23424u, 1468u},
    .slim_video = {2064000000u, 23424u, 2936u},
    .custom1 = {2064000000u, 19840u, 6240u},
    .custom2 = {2064000000u, 23424u, 1468u},
    .custom3 = {2064000000u, 23424u, 3164u},
    .margin = 48u,
    .min_shutter = 30u,
    .max_frame_length = 0xfffcu,
};

static struct imgsensor_struct imgsensor;
static kal_uint16 g_last_shutter_reg;
static kal_uint16 g_last_lshift;
static kal_uint32 g_last_frame_len;
static unsigned int g_autoflicker_hits;
static unsigned int g_set_dummy_calls;

static void write_cmos_sensor_8(kal_uint16 addr, kal_uint8 para) { (void)addr; (void)para; }
static void write_cmos_sensor_16(kal_uint16 addr, kal_uint16 para)
{
    if (addr == 0x0202)
        g_last_shutter_reg = para;
}
static void write_frame_len(kal_uint32 frame_length) { g_last_frame_len = frame_length; }
static void imx766_write_lshift(kal_uint16 l_shift) { g_last_lshift = l_shift; }
static void imx766_write_auto_extend(kal_uint8 en) { (void)en; }
static void set_max_framerate(kal_uint16 fps, kal_bool min_fl)
{
    (void)fps;
    (void)min_fl;
    ++g_autoflicker_hits;
}
static void set_dummy(void) { ++g_set_dummy_calls; }

#define MAX_CIT_LSHIFT 7
PRODUCTION_FUNCTIONS

static void reset_state(void)
{
    memset(&imgsensor, 0, sizeof(imgsensor));
    imgsensor.current_scenario_id = MSDK_SCENARIO_ID_CAMERA_PREVIEW;
    imgsensor.pclk = imgsensor_info.pre.pclk;
    imgsensor.line_length = imgsensor_info.pre.linelength;
    imgsensor.frame_length = imgsensor_info.pre.framelength;
    imgsensor.min_frame_length = imgsensor_info.pre.framelength;
    g_last_shutter_reg = 0;
    g_last_lshift = 0;
    g_last_frame_len = 0;
    g_autoflicker_hits = 0;
    g_set_dummy_calls = 0;
}

int main(void)
{
    reset_state();
    imgsensor.autoflicker_en = KAL_TRUE;
    write_shutter(101u, KAL_TRUE);
    assert(g_last_lshift == 0);
    assert(g_last_shutter_reg == 104u);
    assert(g_autoflicker_hits == 0u);
    assert(g_last_frame_len == imgsensor_info.pre.framelength);

    reset_state();
    imgsensor.autoflicker_en = KAL_TRUE;
    imgsensor.pclk = 2064000000u;
    imgsensor.line_length = 23424u;
    write_shutter(70002u, KAL_TRUE);
    assert(g_last_lshift == 1u);
    assert((g_last_shutter_reg % 4u) == 0u);
    assert(g_last_shutter_reg == 35004u);
    assert(g_autoflicker_hits == 0u);

    reset_state();
    imgsensor.frame_length = 5336u;
    set_shutter_frame_length(200u, 0u, KAL_TRUE);
    assert(imgsensor.frame_length == imgsensor_info.pre.framelength);
    assert(g_last_frame_len == imgsensor_info.pre.framelength);
    assert(g_last_shutter_reg == 200u);

    reset_state();
    imgsensor.autoflicker_en = KAL_TRUE;
    set_shutter_frame_length(70002u, 0u, KAL_TRUE);
    assert(g_last_lshift == 1u);
    assert((g_last_shutter_reg % 4u) == 0u);
    assert(g_last_shutter_reg == 35004u);
    assert(g_autoflicker_hits == 0u);

    reset_state();
    imgsensor.shutter = 2900u;
    set_max_framerate_by_scenario(MSDK_SCENARIO_ID_CAMERA_PREVIEW, 300u);
    assert(g_set_dummy_calls == 0u);

    reset_state();
    imgsensor.shutter = 2000u;
    set_max_framerate_by_scenario(MSDK_SCENARIO_ID_CAMERA_PREVIEW, 300u);
    assert(g_set_dummy_calls == 1u);

    puts("PASS imx766-ae-timing host harness");
    return 0;
}

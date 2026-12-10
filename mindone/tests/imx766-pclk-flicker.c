// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t kal_uint8;
typedef uint16_t kal_uint16;
typedef uint32_t kal_uint32;
typedef uint16_t UINT16;
typedef uint32_t MUINT32;
typedef uint32_t UINT32;
typedef uint64_t u64;
typedef bool kal_bool;
#define KAL_TRUE true
#define KAL_FALSE false
#define ERROR_NONE 0
#define INT32_CEILING 2147483647u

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

typedef int spinlock_t;
static spinlock_t imgsensor_drv_lock;
#define spin_lock(l) ((void)(l))
#define spin_unlock(l) ((void)(l))
#define LOG_INF(...) ((void)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define round_up(x, y) ((((x) - 1) | ((y) - 1)) + 1)

struct imgsensor_mode_struct {
    kal_uint32 pclk;
    kal_uint32 linelength;
    kal_uint32 framelength;
    kal_uint16 max_framerate;
    kal_uint32 mipi_pixel_rate;
};

struct imgsensor_info_struct {
    struct imgsensor_mode_struct pre, cap, normal_video, hs_video, slim_video, custom1, custom2, custom3;
    kal_uint32 margin;
    kal_uint32 max_frame_length;
};

struct imgsensor_struct {
    kal_uint32 shutter;
    kal_uint32 pclk;
    kal_uint32 frame_length;
    kal_uint32 line_length;
    kal_uint32 min_frame_length;
    kal_uint32 dummy_line;
    kal_bool extend_frame_length_en;
    kal_bool fast_mode_on;
};

static struct imgsensor_info_struct imgsensor_info;
static struct imgsensor_struct imgsensor;

static kal_uint32 g_fll_written;
static unsigned int g_fll_writes;
static kal_uint32 g_exp_cnt = 1;

static void write_cmos_sensor_8(kal_uint16 addr, kal_uint8 para) { (void)addr; (void)para; }
static void write_cmos_sensor_16(kal_uint16 addr, kal_uint16 para)
{
    if (addr == 0x0340) {
        g_fll_written = para;
        g_fll_writes++;
    }
}
static kal_uint32 get_cur_exp_cnt(void) { return g_exp_cnt; }

PRODUCTION_FUNCTIONS

struct mode_fixture {
    const char *name;
    kal_uint32 scenario;
    kal_uint32 pclk;
    kal_uint32 linelength;
    kal_uint32 framelength;
    kal_uint32 max_framerate;
    kal_uint32 mipi_pixel_rate;
    kal_uint32 llp_reg;
    kal_uint32 fll_reg;
    kal_uint32 true_pclk;
};

MODE_FIXTURES

static unsigned int failures;

static void expect(bool ok, const char *mode, const char *what, unsigned long long a, unsigned long long b)
{
    if (!ok) {
        printf("FAIL %s: %s (%llu vs %llu)\n", mode, what, a, b);
        failures++;
    }
}

static struct imgsensor_mode_struct *mode_slot(kal_uint32 scenario)
{
    switch (scenario) {
    case MSDK_SCENARIO_ID_CAMERA_PREVIEW: return &imgsensor_info.pre;
    case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG: return &imgsensor_info.cap;
    case MSDK_SCENARIO_ID_VIDEO_PREVIEW: return &imgsensor_info.normal_video;
    case MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO: return &imgsensor_info.hs_video;
    case MSDK_SCENARIO_ID_SLIM_VIDEO: return &imgsensor_info.slim_video;
    case MSDK_SCENARIO_ID_CUSTOM1: return &imgsensor_info.custom1;
    case MSDK_SCENARIO_ID_CUSTOM2: return &imgsensor_info.custom2;
    case MSDK_SCENARIO_ID_CUSTOM3: return &imgsensor_info.custom3;
    default: return NULL;
    }
}

static void load_info(bool shipped)
{
    unsigned int i;

    memset(&imgsensor_info, 0, sizeof(imgsensor_info));
    imgsensor_info.margin = SENSOR_MARGIN;
    imgsensor_info.max_frame_length = SENSOR_MAX_FRAME_LENGTH;
    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        struct imgsensor_mode_struct *slot = mode_slot(modes[i].scenario);

        assert(slot != NULL);
        slot->pclk = shipped ? modes[i].pclk : modes[i].true_pclk;
        slot->linelength = shipped ? modes[i].linelength : modes[i].llp_reg;
        slot->framelength = modes[i].framelength;
        slot->max_framerate = (kal_uint16)modes[i].max_framerate;
        slot->mipi_pixel_rate = modes[i].mipi_pixel_rate;
    }
}

static void arm(const struct mode_fixture *m, bool shipped)
{
    memset(&imgsensor, 0, sizeof(imgsensor));
    imgsensor.pclk = shipped ? m->pclk : m->true_pclk;
    imgsensor.line_length = shipped ? m->linelength : m->llp_reg;
    imgsensor.frame_length = m->framelength;
    imgsensor.min_frame_length = m->framelength;
    g_fll_written = 0;
    g_fll_writes = 0;
}

static void check_static(void)
{
    unsigned int i;

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        const struct mode_fixture *m = &modes[i];
        u64 frame_ticks = (u64)m->linelength * m->framelength;
        kal_uint32 declared;

        expect(m->pclk <= INT32_CEILING, m->name, "pclk fits a signed 32-bit clkFreq",
               m->pclk, INT32_CEILING);
        expect((int32_t)m->pclk > 0, m->name, "pclk stays positive as int32",
               m->pclk, 0);
        expect(m->true_pclk == 4128000000u || m->true_pclk == 1785600000u, m->name,
               "register-true pixel clock is a known IMX766 clock", m->true_pclk, 0);
        expect((u64)m->linelength * m->true_pclk == (u64)m->llp_reg * m->pclk, m->name,
               "line duration matches the 0x0342 register pair",
               (u64)m->linelength * m->true_pclk, (u64)m->llp_reg * m->pclk);
        expect(m->framelength == m->fll_reg, m->name,
               "framelength matches the 0x0340 register pair", m->framelength, m->fll_reg);
        expect(m->llp_reg % m->linelength == 0, m->name,
               "0x0342 is an integer multiple of linelength", m->llp_reg, m->linelength);
        expect(m->true_pclk % m->pclk == 0 &&
               m->true_pclk / m->pclk == m->llp_reg / m->linelength, m->name,
               "pclk and linelength are scaled by the same factor",
               m->true_pclk / m->pclk, m->llp_reg / m->linelength);

        declared = (kal_uint32)(((u64)m->pclk * 10 + frame_ticks / 2) / frame_ticks);
        expect(declared == m->max_framerate, m->name,
               "pclk and linelength reproduce max_framerate", declared, m->max_framerate);

        expect(m->linelength <= 0xffff, m->name, "linelength fits the GET_PERIOD 16-bit field",
               m->linelength, 0xffff);
        expect(m->framelength <= 0xffff, m->name, "framelength fits the GET_PERIOD 16-bit field",
               m->framelength, 0xffff);
        expect(2u * m->linelength <= 0xffff, m->name,
               "a two-exposure GET_PERIOD_BY_SCENARIO ratio still fits 16 bits",
               2u * m->linelength, 0xffff);
    }
}

static void check_sweep(void)
{
    unsigned int i;
    kal_uint32 fps;

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        const struct mode_fixture *m = &modes[i];

        for (fps = 10; fps <= 3000; fps++) {
            kal_uint32 ship_fl, ship_dummy, ship_reg;
            kal_uint32 true_fl, true_dummy, true_reg;

            load_info(true);
            arm(m, true);
            set_max_framerate((kal_uint16)fps, KAL_TRUE);
            ship_fl = imgsensor.frame_length;
            ship_dummy = imgsensor.dummy_line;
            ship_reg = g_fll_written;

            load_info(false);
            arm(m, false);
            set_max_framerate((kal_uint16)fps, KAL_TRUE);
            true_fl = imgsensor.frame_length;
            true_dummy = imgsensor.dummy_line;
            true_reg = g_fll_written;

            expect(ship_fl == true_fl, m->name, "set_max_framerate frame_length", ship_fl, true_fl);
            expect(ship_dummy == true_dummy, m->name, "set_max_framerate dummy_line",
                   ship_dummy, true_dummy);
            expect(ship_reg == true_reg, m->name, "set_max_framerate 0x0340", ship_reg, true_reg);

            load_info(true);
            arm(m, true);
            imgsensor.shutter = 100;
            set_max_framerate_by_scenario(m->scenario, fps);
            ship_fl = imgsensor.frame_length;
            ship_dummy = imgsensor.dummy_line;
            ship_reg = g_fll_written;

            load_info(false);
            arm(m, false);
            imgsensor.shutter = 100;
            set_max_framerate_by_scenario(m->scenario, fps);
            true_fl = imgsensor.frame_length;
            true_dummy = imgsensor.dummy_line;
            true_reg = g_fll_written;

            expect(ship_fl == true_fl, m->name, "by_scenario frame_length", ship_fl, true_fl);
            expect(ship_dummy == true_dummy, m->name, "by_scenario dummy_line",
                   ship_dummy, true_dummy);
            expect(ship_reg == true_reg, m->name, "by_scenario 0x0340", ship_reg, true_reg);

            if (failures)
                return;
        }
    }
}

static void check_extend(void)
{
    static const kal_uint32 holds[] = { 1000000, 5000000, 16666666, 33333333, 100000000 };
    unsigned int i, h;

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        const struct mode_fixture *m = &modes[i];

        for (h = 0; h < sizeof(holds) / sizeof(holds[0]); h++) {
            kal_uint32 ship_fl, ship_reg, true_fl, true_reg;

            load_info(true);
            arm(m, true);
            extend_frame_length(holds[h]);
            ship_fl = imgsensor.frame_length;
            ship_reg = g_fll_written;

            load_info(false);
            arm(m, false);
            extend_frame_length(holds[h]);
            true_fl = imgsensor.frame_length;
            true_reg = g_fll_written;

            expect(ship_fl == true_fl, m->name, "extend_frame_length frame_length",
                   ship_fl, true_fl);
            expect(ship_reg == true_reg, m->name, "extend_frame_length 0x0340",
                   ship_reg, true_reg);
        }
    }
}

static kal_uint32 oracle_fll(kal_uint32 frame_length)
{
    kal_uint32 fll = round_up(frame_length / g_exp_cnt, 4);

    if (fll > SENSOR_MAX_FRAME_LENGTH)
        fll = SENSOR_MAX_FRAME_LENGTH;
    return fll * g_exp_cnt;
}

static void check_oracle(void)
{
    unsigned int i;
    kal_uint32 fps;

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        const struct mode_fixture *m = &modes[i];

        for (fps = 10; fps <= 3000; fps++) {
            kal_uint32 raw, want, dummy;

            load_info(true);
            arm(m, true);
            set_max_framerate((kal_uint16)fps, KAL_TRUE);
            raw = m->pclk / fps * 10 / m->linelength;
            want = raw >= m->framelength ? raw : m->framelength;
            if (want > SENSOR_MAX_FRAME_LENGTH)
                want = SENSOR_MAX_FRAME_LENGTH;
            dummy = want - m->framelength;
            expect(imgsensor.dummy_line == dummy, m->name,
                   "set_max_framerate dummy_line oracle", imgsensor.dummy_line, dummy);
            expect(imgsensor.frame_length == oracle_fll(want), m->name,
                   "set_max_framerate frame_length oracle", imgsensor.frame_length,
                   oracle_fll(want));
            expect(g_fll_writes == 1 && g_fll_written == oracle_fll(want) / g_exp_cnt, m->name,
                   "set_max_framerate 0x0340 oracle", g_fll_written, oracle_fll(want) / g_exp_cnt);

            load_info(true);
            arm(m, true);
            imgsensor.shutter = 100;
            set_max_framerate_by_scenario(m->scenario, fps);
            raw = (kal_uint32)(((u64)m->pclk * 10) / ((u64)fps * m->linelength));
            if (raw > SENSOR_MAX_FRAME_LENGTH)
                raw = SENSOR_MAX_FRAME_LENGTH;
            dummy = raw > m->framelength ? raw - m->framelength : 0;
            want = m->framelength + dummy;
            expect(imgsensor.frame_length == oracle_fll(want), m->name,
                   "by_scenario frame_length oracle", imgsensor.frame_length, oracle_fll(want));
            expect(g_fll_writes == 1 && g_fll_written == oracle_fll(want) / g_exp_cnt, m->name,
                   "by_scenario 0x0340 oracle", g_fll_written, oracle_fll(want) / g_exp_cnt);

            if (failures)
                return;
        }
    }
}

static void check_extend_oracle(void)
{
    static const kal_uint32 holds[] = { 1000000, 5000000, 16666666, 33333333, 100000000 };
    unsigned int i, h;

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        const struct mode_fixture *m = &modes[i];

        for (h = 0; h < sizeof(holds) / sizeof(holds[0]); h++) {
            kal_uint32 per_frame_ms, want;

            per_frame_ms = (kal_uint32)(((u64)m->framelength * m->linelength * 1000) / m->pclk);
            expect(per_frame_ms != 0, m->name, "extend_frame_length per_frame_ms is usable",
                   per_frame_ms, 0);
            if (!per_frame_ms)
                return;
            want = (per_frame_ms + holds[h] / 1000000) * m->framelength / per_frame_ms;

            load_info(true);
            arm(m, true);
            extend_frame_length(holds[h]);
            expect(imgsensor.frame_length == oracle_fll(want), m->name,
                   "extend_frame_length oracle", imgsensor.frame_length, oracle_fll(want));
            expect(imgsensor.extend_frame_length_en == KAL_TRUE, m->name,
                   "extend_frame_length latches its flag", 1, 0);
        }
    }
}

static void check_exp_cnt(void)
{
    unsigned int i;
    kal_uint32 cnt;

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        const struct mode_fixture *m = &modes[i];

        for (cnt = 1; cnt <= 3; cnt++) {
            kal_uint32 ship_reg, true_reg;

            g_exp_cnt = cnt;
            load_info(true);
            arm(m, true);
            set_dummy();
            ship_reg = g_fll_written;

            load_info(false);
            arm(m, false);
            set_dummy();
            true_reg = g_fll_written;

            g_exp_cnt = 1;
            expect(ship_reg == true_reg, m->name, "set_dummy 0x0340 across exp_cnt",
                   ship_reg, true_reg);
        }
    }
}

int main(void)
{
    check_static();
    check_sweep();
    check_oracle();
    check_extend();
    check_extend_oracle();
    check_exp_cnt();
    if (failures) {
        printf("imx766-pclk-flicker: %u failure(s)\n", failures);
        return 1;
    }
    puts("PASS imx766-pclk-flicker host harness");
    return 0;
}

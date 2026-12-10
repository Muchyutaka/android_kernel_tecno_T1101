// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef uint32_t u32;
typedef uint64_t u64;

#define ALIGN_TO(x, n)	(((x) + ((n) - 1)) & ~((n) - 1))

PANEL_FIXTURES

struct porch {
	u32 hac, hfp, hsa, hbp;
	u32 vac, vfp, vsa, vbp;
	u32 clock_khz;
};

struct hbyte {
	u32 hsa, hbp, hfp;
};

static u32 fail_count;

static void expect(bool ok, const char *what, u64 got, u64 want)
{
	if (!ok) {
		fail_count++;
		printf("FAIL %s: got %" PRIu64 ", want %" PRIu64 "\n", what, got, want);
	}
}

static u32 div_round_closest_ull(u64 num, u64 den)
{
	return (u32)((num + den / 2) / den);
}

static u32 drm_mode_vrefresh(u32 clock_khz, u32 htotal, u32 vtotal)
{
	if (htotal == 0 || vtotal == 0)
		return 0;
	return div_round_closest_ull((u64)clock_khz * 1000ull, (u64)htotal * (u64)vtotal);
}

static u32 mtk_dsi_porch_setting_vfp(u32 value, u32 max_vfp)
{
	if (max_vfp && value > max_vfp)
		value = 0xffe;
	return value;
}

static u32 mtk_dsi_default_rate(u32 pll_clk, u32 data_rate, u32 dyn_fps_data_rate)
{
	if (dyn_fps_data_rate)
		return dyn_fps_data_rate;
	if (data_rate)
		return data_rate;
	return pll_clk * 2;
}

static struct hbyte mtk_dsi_calc_hbyte(const struct porch *p, u32 bpp_bytes, bool sync_pulse)
{
	struct hbyte out;

	if (sync_pulse) {
		out.hsa = ALIGN_TO((p->hsa * bpp_bytes - 10), 4);
		out.hbp = ALIGN_TO((p->hbp * bpp_bytes - 10), 4);
	} else {
		out.hsa = ALIGN_TO((p->hsa * bpp_bytes - 4), 4);
		out.hbp = ALIGN_TO(((p->hbp + p->hsa) * bpp_bytes - 10), 4);
	}
	out.hfp = ALIGN_TO((p->hfp * bpp_bytes - 12), 4);
	return out;
}

static u32 htotal_of(const struct porch *p)
{
	return p->hac + p->hfp + p->hsa + p->hbp;
}

static u32 vtotal_of(const struct porch *p)
{
	return p->vac + p->vfp + p->vsa + p->vbp;
}

static u64 line_time_fs(const struct porch *p)
{
	return (u64)htotal_of(p) * 1000000000000ull / (u64)p->clock_khz;
}

static u64 frame_time_fs(const struct porch *p)
{
	return line_time_fs(p) * (u64)vtotal_of(p);
}

static u32 required_lane_mbps(const struct porch *p, u32 bpp_bits, u32 lanes)
{
	u64 bits = (u64)p->clock_khz * 1000ull * (u64)bpp_bits;
	u64 per_lane = (bits + lanes - 1) / lanes;

	return (u32)((per_lane + 999999ull) / 1000000ull);
}

int main(void)
{
	const struct porch active = {
		PANEL_HAC, PANEL_HFP, PANEL_HSA, PANEL_HBP,
		PANEL_VAC, PANEL_VFP, PANEL_VSA, PANEL_VBP,
		PANEL_PCLK_KHZ,
	};
	const struct porch idle = {
		PANEL_HAC, PANEL_HFP, PANEL_HSA, PANEL_HBP,
		PANEL_VAC, PANEL_VFP_LOW_POWER, PANEL_VSA, PANEL_VBP,
		PANEL_PCLK_KHZ,
	};
	struct hbyte byte_active = mtk_dsi_calc_hbyte(&active, PANEL_BPP_BYTES, PANEL_SYNC_PULSE);
	struct hbyte byte_idle = mtk_dsi_calc_hbyte(&idle, PANEL_BPP_BYTES, PANEL_SYNC_PULSE);
	u32 programmed_active, programmed_idle, rate, needed;

	expect(htotal_of(&active) == MODE_ACTIVE_HTOTAL, "active htotal",
	       htotal_of(&active), MODE_ACTIVE_HTOTAL);
	expect(vtotal_of(&active) == MODE_ACTIVE_VTOTAL, "active vtotal",
	       vtotal_of(&active), MODE_ACTIVE_VTOTAL);
	expect(htotal_of(&idle) == MODE_IDLE_HTOTAL, "idle htotal",
	       htotal_of(&idle), MODE_IDLE_HTOTAL);
	expect(vtotal_of(&idle) == MODE_IDLE_VTOTAL, "idle vtotal",
	       vtotal_of(&idle), MODE_IDLE_VTOTAL);

	expect(drm_mode_vrefresh(active.clock_khz, htotal_of(&active), vtotal_of(&active))
	       == PANEL_ACTIVE_FPS, "active refresh",
	       drm_mode_vrefresh(active.clock_khz, htotal_of(&active), vtotal_of(&active)),
	       PANEL_ACTIVE_FPS);
	expect(drm_mode_vrefresh(idle.clock_khz, htotal_of(&idle), vtotal_of(&idle))
	       == PANEL_IDLE_FPS, "idle refresh",
	       drm_mode_vrefresh(idle.clock_khz, htotal_of(&idle), vtotal_of(&idle)),
	       PANEL_IDLE_FPS);

	expect((u64)vtotal_of(&idle) * PANEL_IDLE_FPS
	       == (u64)vtotal_of(&active) * PANEL_ACTIVE_FPS, "exact fps ratio",
	       (u64)vtotal_of(&idle) * PANEL_IDLE_FPS,
	       (u64)vtotal_of(&active) * PANEL_ACTIVE_FPS);

	expect(idle.clock_khz == active.clock_khz, "pixel clock unchanged",
	       idle.clock_khz, active.clock_khz);
	expect(htotal_of(&idle) == htotal_of(&active), "htotal unchanged",
	       htotal_of(&idle), htotal_of(&active));
	expect(line_time_fs(&idle) == line_time_fs(&active), "line time unchanged",
	       line_time_fs(&idle), line_time_fs(&active));
	expect(idle.vac == active.vac, "vact unchanged", idle.vac, active.vac);
	expect(idle.vsa == active.vsa && idle.vbp == active.vbp,
	       "vsa and vbp unchanged", idle.vsa + idle.vbp, active.vsa + active.vbp);

	expect(frame_time_fs(&active) >= PANEL_ACTIVE_FRAME_FS_MIN
	       && frame_time_fs(&active) <= PANEL_ACTIVE_FRAME_FS_MAX,
	       "active frame time window", frame_time_fs(&active), PANEL_ACTIVE_FRAME_FS_MIN);
	expect(frame_time_fs(&idle) >= PANEL_IDLE_FRAME_FS_MIN
	       && frame_time_fs(&idle) <= PANEL_IDLE_FRAME_FS_MAX,
	       "idle frame time window", frame_time_fs(&idle), PANEL_IDLE_FRAME_FS_MIN);

	expect(PANEL_VFP_LOW_POWER > PANEL_VFP, "vfp_low_power extends the porch",
	       PANEL_VFP_LOW_POWER, PANEL_VFP + 1);
	expect(PANEL_VFP_LOW_POWER == MODE_IDLE_VTOTAL - PANEL_VAC - PANEL_VSA - PANEL_VBP,
	       "vfp_low_power matches the second mode",
	       PANEL_VFP_LOW_POWER, MODE_IDLE_VTOTAL - PANEL_VAC - PANEL_VSA - PANEL_VBP);

	programmed_active = mtk_dsi_porch_setting_vfp(PANEL_VFP, PANEL_MAX_VFP);
	programmed_idle = mtk_dsi_porch_setting_vfp(PANEL_VFP_LOW_POWER, PANEL_MAX_VFP);
	expect(programmed_active == PANEL_VFP, "active vfp survives the clamp",
	       programmed_active, PANEL_VFP);
	expect(programmed_idle == PANEL_VFP_LOW_POWER, "idle vfp survives the clamp",
	       programmed_idle, PANEL_VFP_LOW_POWER);
	expect(PANEL_VFP >= 1 && PANEL_VFP_LOW_POWER <= PANEL_MAX_VFP,
	       "both porches inside the DSI_VFP_NL range", PANEL_VFP_LOW_POWER, PANEL_MAX_VFP);

	expect(byte_idle.hsa == byte_active.hsa, "hsa byte count unchanged",
	       byte_idle.hsa, byte_active.hsa);
	expect(byte_idle.hbp == byte_active.hbp, "hbp byte count unchanged",
	       byte_idle.hbp, byte_active.hbp);
	expect(byte_idle.hfp == byte_active.hfp, "hfp byte count unchanged",
	       byte_idle.hfp, byte_active.hfp);
	expect(byte_active.hsa > 0 && byte_active.hsa < PANEL_HSA * PANEL_BPP_BYTES + 4,
	       "hsa byte count sane", byte_active.hsa, PANEL_HSA * PANEL_BPP_BYTES);
	expect(byte_active.hbp > 0 && byte_active.hbp < PANEL_HBP * PANEL_BPP_BYTES + 4,
	       "hbp byte count sane", byte_active.hbp, PANEL_HBP * PANEL_BPP_BYTES);
	expect(byte_active.hfp > 0 && byte_active.hfp < PANEL_HFP * PANEL_BPP_BYTES + 4,
	       "hfp byte count sane", byte_active.hfp, PANEL_HFP * PANEL_BPP_BYTES);

	rate = mtk_dsi_default_rate(PANEL_PLL_CLK, PANEL_DATA_RATE, PANEL_DYN_FPS_DATA_RATE);
	needed = required_lane_mbps(&active, PANEL_BPP_BITS, PANEL_LANES);
	expect(rate >= needed, "lane rate covers the active region", rate, needed);
	expect(required_lane_mbps(&idle, PANEL_BPP_BITS, PANEL_LANES) == needed,
	       "lane rate requirement unchanged by the idle porch",
	       required_lane_mbps(&idle, PANEL_BPP_BITS, PANEL_LANES), needed);

	expect(PANEL_VACT_TIMING_FPS == PANEL_ACTIVE_FPS,
	       "vact_timing_fps pins bandwidth at the active rate",
	       PANEL_VACT_TIMING_FPS, PANEL_ACTIVE_FPS);
	expect(PANEL_DYN_FPS_SWITCH_EN == 1, "dyn_fps.switch_en arms the vact pin",
	       PANEL_DYN_FPS_SWITCH_EN, 1);
	expect(PANEL_WAIT_SOF_BEFORE_DEC_VFP == 1,
	       "leave-idle waits for DSI SOF before shortening the porch",
	       PANEL_WAIT_SOF_BEFORE_DEC_VFP, 1);
	expect(PANEL_LFR_ENABLE == 0, "LFR stays off on this RAM-less DDIC",
	       PANEL_LFR_ENABLE, 0);

	if (fail_count) {
		printf("dsi-vfp-timing: %u assertion(s) failed\n", fail_count);
		return 1;
	}
	printf("active %ux%u@%uHz htotal %u vtotal %u pclk %ukHz line %" PRIu64 "ps frame %" PRIu64 "ns\n",
	       active.hac, active.vac, PANEL_ACTIVE_FPS, htotal_of(&active), vtotal_of(&active),
	       active.clock_khz, line_time_fs(&active) / 1000, frame_time_fs(&active) / 1000000);
	printf("idle   %ux%u@%uHz htotal %u vtotal %u pclk %ukHz line %" PRIu64 "ps frame %" PRIu64 "ns\n",
	       idle.hac, idle.vac, PANEL_IDLE_FPS, htotal_of(&idle), vtotal_of(&idle),
	       idle.clock_khz, line_time_fs(&idle) / 1000, frame_time_fs(&idle) / 1000000);
	printf("hsa %u hbp %u hfp %u bytes, lane rate %u of %u Mbps needed, vfp %u -> %u of %u max\n",
	       byte_active.hsa, byte_active.hbp, byte_active.hfp, rate, needed,
	       PANEL_VFP, PANEL_VFP_LOW_POWER, PANEL_MAX_VFP);
	return 0;
}

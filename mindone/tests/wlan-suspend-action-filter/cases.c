/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#define CHECK(cond, msg) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "FAIL: %s\n", msg); \
			return 1; \
		} \
	} while (0)

#define STA_FILTER (PARAM_PACKET_FILTER_DIRECTED | \
		    PARAM_PACKET_FILTER_MULTICAST | \
		    PARAM_PACKET_FILTER_ALL_MULTICAST | \
		    PARAM_PACKET_FILTER_BROADCAST)

static uint32_t rng_state = 0x9e3779b9U;

static uint32_t xorshift32(void)
{
	uint32_t x = rng_state;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

static void reset_topology(uint32_t os_filter)
{
	unsigned int i;

	memset(g_bss, 0, sizeof(g_bss));
	for (i = 0; i < ARRAY_SIZE(g_bss); i++) {
		g_bss[i].ucBssIndex = (uint8_t)i;
		g_adapter.aprBssInfo[i] = &g_bss[i];
	}
	g_glue.fgIsInSuspendMode = FALSE;
	g_adapter.prGlueInfo = &g_glue;
	g_adapter.ucHwBssIdNum = HW_BSSID_NUM;
	g_adapter.ucP2PDevBssIdx = HW_BSSID_NUM;
	g_adapter.u4OsPacketFilter = os_filter;
	g_adapter.rAcpiState = ACPI_STATE_D0;
	g_adapter.fgIsRadioOff = FALSE;
	g_adapter.fgAllMulicastFilter = FALSE;

	g_bss[0].eNetworkType = NETWORK_TYPE_AIS;
	g_bss[0].fgIsInUse = TRUE;
	g_bss[0].fgIsNetActive = TRUE;

	g_bss[1].eNetworkType = NETWORK_TYPE_P2P;
	g_bss[1].fgIsInUse = TRUE;
	g_bss[1].fgIsNetActive = FALSE;

	g_bss[HW_BSSID_NUM].eNetworkType = NETWORK_TYPE_P2P;
	g_bss[HW_BSSID_NUM].fgIsInUse = TRUE;
	g_bss[HW_BSSID_NUM].fgIsNetActive = FALSE;

	g_rx_filter_cmds = 0;
	g_wire_filter = 0;
	g_mcast_cmds = 0;
	g_invalidate_calls = 0;
	g_mcast_result = WLAN_STATUS_PENDING;
}

static uint32_t set_suspend_mode(u_int8_t enable)
{
	uint32_t filter;
	uint32_t len = 0;

	g_glue.fgIsInSuspendMode = enable;
	filter = g_adapter.u4OsPacketFilter & (~PARAM_PACKET_FILTER_P2P_MASK);
	return wlanoidSetCurrentPacketFilter(&g_adapter, &filter,
					     sizeof(filter), &len);
}

static uint32_t push_os_filter(uint32_t requested)
{
	uint32_t len = 0;

	return wlanoidSetCurrentPacketFilter(&g_adapter, &requested,
					     sizeof(requested), &len);
}

static int mgmt_consumer_needs_action(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(g_bss); i++) {
		if (!g_adapter.aprBssInfo[i] || !g_bss[i].fgIsInUse ||
		    !g_bss[i].fgIsNetActive)
			continue;
		if (i < g_adapter.ucHwBssIdNum &&
		    g_bss[i].eNetworkType != NETWORK_TYPE_AIS)
			return 1;
		if (i == g_adapter.ucP2PDevBssIdx)
			return 1;
	}
	return 0;
}

static uint32_t oracle_mask(void)
{
	if (!g_adapter.prGlueInfo || !g_glue.fgIsInSuspendMode)
		return 0;
	if (mgmt_consumer_needs_action())
		return 0;
	return PARAM_PACKET_FILTER_ACTION_FRAME;
}

static uint32_t oracle_wire(uint32_t requested)
{
	uint32_t wire = requested;

	if (g_glue.fgIsInSuspendMode) {
		wire &= ~PARAM_PACKET_FILTER_ALL_MULTICAST;
		wire |= PARAM_PACKET_FILTER_MULTICAST;
	}
	return wire & ~oracle_mask();
}

int main(void)
{
	uint32_t registered = STA_FILTER | PARAM_PACKET_FILTER_ACTION_FRAME;
	struct CMD_RX_PACKET_FILTER cmd;
	unsigned int i;

	reset_topology(registered);
	CHECK(push_os_filter(STA_FILTER) == WLAN_STATUS_PENDING,
	      "awake packet filter push must be pending");
	CHECK(g_rx_filter_cmds == 1, "awake push must emit one rx filter cmd");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "awake wire filter must keep ACTION_FRAME");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ALL_MULTICAST,
	      "awake wire filter must keep ALL_MULTICAST");
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) == 0,
	      "awake mask must be empty");

	reset_topology(registered);
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
	      "suspend packet filter push must be pending");
	CHECK(g_rx_filter_cmds == 1, "suspend must emit one rx filter cmd");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "suspend wire filter must drop ACTION_FRAME");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_DIRECTED,
	      "suspend wire filter must keep unicast");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_BROADCAST,
	      "suspend wire filter must keep broadcast");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_MULTICAST,
	      "suspend wire filter must keep solicited multicast");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ALL_MULTICAST),
	      "suspend wire filter must drop all-multicast");
	CHECK(g_adapter.u4OsPacketFilter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "suspend must not forget the registered action-frame filter");

	CHECK(set_suspend_mode(FALSE) == WLAN_STATUS_PENDING,
	      "resume packet filter push must be pending");
	CHECK(g_rx_filter_cmds == 2, "resume must emit one more rx filter cmd");
	CHECK(g_wire_filter == registered,
	      "resume wire filter must equal the registered filter");

	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING, "re-suspend failed");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "re-suspend must drop ACTION_FRAME again");
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
	      "redundant suspend failed");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "redundant suspend must stay dropped");

	reset_topology(STA_FILTER | PARAM_PACKET_FILTER_P2P_MASK);
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING, "suspend failed");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "suspend must drop ACTION_FRAME");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_PROBE_REQ,
	      "suspend must keep PROBE_REQ");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_AUTH,
	      "suspend must keep AUTH");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ASSOC_REQ,
	      "suspend must keep ASSOC_REQ");

	for (i = 0; i < HW_BSSID_NUM; i++) {
		if (i == 0)
			continue;
		reset_topology(registered);
		g_bss[i].eNetworkType = NETWORK_TYPE_P2P;
		g_bss[i].fgIsInUse = TRUE;
		g_bss[i].fgIsNetActive = TRUE;
		CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
		      "suspend with GO failed");
		CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
		      "an active GO must keep ACTION_FRAME while suspended");
	}

	reset_topology(registered);
	g_bss[1].eNetworkType = NETWORK_TYPE_P2P;
	g_bss[1].fgIsInUse = TRUE;
	g_bss[1].fgIsNetActive = FALSE;
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
	      "suspend with idle p2p role failed");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "an idle pre-allocated P2P role must drop ACTION_FRAME while suspended");

	g_bss[1].fgIsNetActive = TRUE;
	wlanRefreshSuspendPacketFilter(&g_adapter, &g_bss[1]);
	CHECK(g_rx_filter_cmds == 2,
	      "activating a P2P role while suspended must refresh the RX filter");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "activating a P2P role while suspended must restore ACTION_FRAME");

	g_bss[1].fgIsNetActive = FALSE;
	wlanRefreshSuspendPacketFilter(&g_adapter, &g_bss[1]);
	CHECK(g_rx_filter_cmds == 3,
	      "deactivating a P2P role while suspended must refresh the RX filter");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "deactivating a P2P role while suspended must re-drop ACTION_FRAME");

	wlanRefreshSuspendPacketFilter(&g_adapter, &g_bss[0]);
	CHECK(g_rx_filter_cmds == 3,
	      "AIS transitions must not emit a redundant suspend refresh");
	wlanRefreshSuspendPacketFilter(NULL, &g_bss[1]);
	wlanRefreshSuspendPacketFilter(&g_adapter, NULL);
	g_glue.fgIsInSuspendMode = FALSE;
	wlanRefreshSuspendPacketFilter(&g_adapter, &g_bss[1]);
	CHECK(g_rx_filter_cmds == 3,
	      "awake non-AIS transitions must not emit a suspend refresh");

	reset_topology(registered);
	g_glue.fgIsInSuspendMode = TRUE;
	g_bss[1].fgIsNetActive = TRUE;
	p2pFuncUpdateMgmtFrameRegister(&g_adapter,
				       PARAM_PACKET_FILTER_ACTION_FRAME);
	CHECK(g_rx_filter_cmds == 1,
	      "p2pFuncUpdateMgmtFrameRegister must push while suspended even when cached bits match");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "p2pFuncUpdateMgmtFrameRegister must preserve ACTION_FRAME for active P2P");
	g_glue.fgIsInSuspendMode = FALSE;
	p2pFuncUpdateMgmtFrameRegister(&g_adapter,
				       PARAM_PACKET_FILTER_ACTION_FRAME);
	CHECK(g_rx_filter_cmds == 1,
	      "awake p2pFuncUpdateMgmtFrameRegister must skip unchanged filter");

	reset_topology(registered);
	g_bss[1].eNetworkType = NETWORK_TYPE_NAN;
	g_bss[1].fgIsInUse = TRUE;
	g_bss[1].fgIsNetActive = TRUE;
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING, "suspend with NAN failed");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "an active NAN consumer must keep ACTION_FRAME while suspended");
	reset_topology(registered);
	g_bss[2].eNetworkType = NETWORK_TYPE_BOW;
	g_bss[2].fgIsInUse = TRUE;
	g_bss[2].fgIsNetActive = TRUE;
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING, "suspend with BOW failed");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "an active BOW consumer must keep ACTION_FRAME while suspended");

	reset_topology(registered);
	g_bss[HW_BSSID_NUM].fgIsNetActive = TRUE;
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
	      "suspend with p2p listen failed");
	CHECK(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME,
	      "a listening p2p0 must keep ACTION_FRAME while suspended");

	reset_topology(registered);
	g_bss[HW_BSSID_NUM].fgIsInUse = FALSE;
	g_bss[HW_BSSID_NUM].fgIsNetActive = TRUE;
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
	      "suspend with released p2p0 failed");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "a released p2p0 must not block the ACTION_FRAME drop");

	reset_topology(registered);
	g_bss[1].eNetworkType = NETWORK_TYPE_P2P;
	g_bss[1].fgIsInUse = FALSE;
	g_bss[1].fgIsNetActive = TRUE;
	CHECK(set_suspend_mode(TRUE) == WLAN_STATUS_PENDING,
	      "suspend with stale slot failed");
	CHECK(!(g_wire_filter & PARAM_PACKET_FILTER_ACTION_FRAME),
	      "an unused slot must not block the ACTION_FRAME drop");

	reset_topology(registered);
	g_glue.fgIsInSuspendMode = TRUE;
	CHECK(wlanSuspendMgmtFilterMask(NULL) == 0, "NULL adapter must be empty");
	g_adapter.prGlueInfo = NULL;
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) == 0,
	      "NULL glue must be empty");
	g_adapter.prGlueInfo = &g_glue;
	g_adapter.ucP2PDevBssIdx = 200;
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) ==
	      PARAM_PACKET_FILTER_ACTION_FRAME,
	      "an out-of-range p2p device index must not block the drop");
	g_adapter.ucHwBssIdNum = 200;
	g_bss[HW_BSSID_NUM].fgIsNetActive = TRUE;
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) == 0,
	      "an out-of-range hw bss count must still see an active p2p slot");
	g_bss[HW_BSSID_NUM].fgIsInUse = FALSE;
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) ==
	      PARAM_PACKET_FILTER_ACTION_FRAME,
	      "an out-of-range hw bss count must not read past the array");
	g_adapter.ucHwBssIdNum = 0;
	g_adapter.ucP2PDevBssIdx = 0;
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) == 0,
	      "a net-active slot 0 device must block the drop");
	reset_topology(registered);
	g_glue.fgIsInSuspendMode = TRUE;
	for (i = 0; i < ARRAY_SIZE(g_adapter.aprBssInfo); i++)
		g_adapter.aprBssInfo[i] = NULL;
	CHECK(wlanSuspendMgmtFilterMask(&g_adapter) ==
	      PARAM_PACKET_FILTER_ACTION_FRAME,
	      "NULL bss slots must not fault");

	reset_topology(registered);
	g_mcast_result = WLAN_STATUS_FAILURE;
	CHECK(push_os_filter(STA_FILTER) == WLAN_STATUS_FAILURE,
	      "a failed multicast program must be reported");
	CHECK(g_rx_filter_cmds == 0 && g_invalidate_calls == 1,
	      "a failed multicast program must abort and invalidate");

	reset_topology(registered);
	CHECK(push_os_filter(PARAM_PACKET_FILTER_PROMISCUOUS) ==
	      WLAN_STATUS_NOT_SUPPORTED, "promiscuous must stay unsupported");
	CHECK(g_rx_filter_cmds == 0, "a refused filter must not reach firmware");

	reset_topology(registered);
	g_adapter.rAcpiState = ACPI_STATE_D3;
	CHECK(push_os_filter(STA_FILTER) == WLAN_STATUS_ADAPTER_NOT_READY,
	      "ACPI D3 must be refused");
	CHECK(g_rx_filter_cmds == 0, "a refused filter must not reach firmware");

	for (i = 0; i < 20000; i++) {
		uint32_t requested = xorshift32();
		uint32_t expected;
		unsigned int slot;

		reset_topology(xorshift32());
		g_glue.fgIsInSuspendMode = (xorshift32() & 1) ? TRUE : FALSE;
		g_adapter.ucHwBssIdNum = (uint8_t)(xorshift32() % 8U);
		g_adapter.ucP2PDevBssIdx = (uint8_t)(xorshift32() % 8U);
		for (slot = 0; slot < ARRAY_SIZE(g_bss); slot++) {
			uint32_t bits = xorshift32();

			g_bss[slot].eNetworkType =
				(enum ENUM_NETWORK_TYPE)(bits % NETWORK_TYPE_NUM);
			g_bss[slot].fgIsInUse = (bits >> 8) & 1;
			g_bss[slot].fgIsNetActive = (bits >> 9) & 1;
			g_adapter.aprBssInfo[slot] =
				((bits >> 10) & 7) ? &g_bss[slot] : NULL;
		}
		CHECK(wlanSuspendMgmtFilterMask(&g_adapter) == oracle_mask(),
		      "mask disagreed with the policy oracle");
		expected = oracle_wire(requested);
		cmd.u4RxPacketFilter = requested;
		memset(cmd.aucReserved, 0, sizeof(cmd.aucReserved));
		g_rx_filter_cmds = 0;
		CHECK(wlanoidSetPacketFilter(&g_adapter, &cmd, FALSE, NULL, 0) ==
		      WLAN_STATUS_PENDING, "direct filter push failed");
		CHECK(g_rx_filter_cmds == 1 && g_wire_filter == expected,
		      "wire filter disagreed with the policy oracle");
		CHECK((g_wire_filter & PARAM_PACKET_FILTER_DIRECTED) ==
		      (requested & PARAM_PACKET_FILTER_DIRECTED),
		      "unicast delivery must never be altered");
		CHECK((g_wire_filter & PARAM_PACKET_FILTER_BROADCAST) ==
		      (requested & PARAM_PACKET_FILTER_BROADCAST),
		      "broadcast delivery must never be altered");
		CHECK((g_wire_filter & ~PARAM_PACKET_FILTER_MULTICAST &
		       ~requested) == 0,
		      "no bit may be invented beyond solicited multicast");
		if (!g_glue.fgIsInSuspendMode)
			CHECK(g_wire_filter == requested,
			      "an awake push must be passed through verbatim");
	}

	printf("PASS wlan-suspend-action-filter\n");
	return 0;
}

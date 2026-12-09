/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
static void reset_state(void)
{
	g_fail_alloc = 0;
	g_fail_put = 0;
	g_sent_count = 0;
	g_last_event_idx = -1;
	g_last_len = 0;
	memset(g_last_payload, 0, sizeof(g_last_payload));
}

static void verify_hal_wire_format(int8_t expected_rssi, const uint8_t bssid[6])
{
	assert(g_sent_count == 1);
	assert(g_last_event_idx == WIFI_EVENT_RSSI_MONITOR);
	assert(g_last_len == 8);
	assert(g_last_payload[0] == 1);
	assert((int8_t)g_last_payload[1] == expected_rssi);
	assert(memcmp(g_last_payload + 2, bssid, 6) == 0);
}

int main(void)
{
	struct ADAPTER adapter;
	struct GLUE_INFO glue;
	struct wiphy wiphy;
	struct wireless_dev wdev;
	struct net_device dev;
	struct BSS_INFO bss;
	const uint8_t mac[6] = { 0x1c, 0x7c, 0x98, 0x14, 0xe2, 0x6e };
	const int32_t samples[][2] = {
		{ -76, -76 },
		{ -75, -75 },
		{ -88, -88 },
		{ -120, -120 },
		{ -121, -120 },
		{ -200, -120 },
		{ INT32_MIN, -120 },
		{ -10, -10 },
		{ -5, -10 },
		{ 0, -10 },
		{ 127, -10 },
		{ INT32_MAX, -10 },
	};
	size_t i;

	_Static_assert(sizeof(struct PARAM_RSSI_MONITOR_EVENT) == 8, "abi");
	_Static_assert(offsetof(struct PARAM_RSSI_MONITOR_EVENT, version) == 0, "ver");
	_Static_assert(offsetof(struct PARAM_RSSI_MONITOR_EVENT, rssi) == 1, "rssi");
	_Static_assert(offsetof(struct PARAM_RSSI_MONITOR_EVENT, BSSID) == 2, "bssid");

	memset(&adapter, 0, sizeof(adapter));
	memset(&glue, 0, sizeof(glue));
	memset(&wiphy, 0, sizeof(wiphy));
	memset(&wdev, 0, sizeof(wdev));
	memset(&dev, 0, sizeof(dev));
	memset(&bss, 0, sizeof(bss));
	memcpy(bss.aucBSSID, mac, 6);

	adapter.prGlueInfo = &glue;
	glue.prAdapter = &adapter;
	wiphy.priv = &glue;
	dev.ieee80211_ptr = &wdev;
	g_wiphy = &wiphy;
	g_netdev = &dev;
	g_bss = &bss;

	for (i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
		size_t pkt_len = offsetof(struct WIFI_EVENT, aucBuffer) + sizeof(int32_t);
		struct WIFI_EVENT *ev = calloc(1, pkt_len);
		int32_t raw = samples[i][0];

		assert(ev != NULL);
		ev->u2PacketLength = (uint16_t)pkt_len;
		memcpy(ev->aucBuffer, &raw, sizeof(raw));
		reset_state();
		nicEventRssiMonitor(&adapter, ev);
		verify_hal_wire_format((int8_t)samples[i][1], mac);
		free(ev);
	}

	for (i = 0; i < offsetof(struct WIFI_EVENT, aucBuffer) + sizeof(int32_t); i++) {
		size_t alloc_len = i < offsetof(struct WIFI_EVENT, aucBuffer)
			? offsetof(struct WIFI_EVENT, aucBuffer) : i;
		struct WIFI_EVENT *ev = calloc(1, alloc_len);

		assert(ev != NULL);
		ev->u2PacketLength = (uint16_t)i;
		reset_state();
		nicEventRssiMonitor(&adapter, ev);
		assert(g_sent_count == 0);
		free(ev);
	}

	reset_state();
	assert(mtk_cfg80211_vendor_event_rssi_beyond_range(NULL, &wdev, -76) == -EINVAL);
	assert(mtk_cfg80211_vendor_event_rssi_beyond_range(&wiphy, NULL, -76) == -EINVAL);

	g_bss = NULL;
	assert(mtk_cfg80211_vendor_event_rssi_beyond_range(&wiphy, &wdev, -76) == -EINVAL);
	g_bss = &bss;

	g_fail_alloc = 1;
	assert(mtk_cfg80211_vendor_event_rssi_beyond_range(&wiphy, &wdev, -76) == -ENOMEM);
	g_fail_alloc = 0;

	g_fail_put = 1;
	assert(mtk_cfg80211_vendor_event_rssi_beyond_range(&wiphy, &wdev, -76) == -ENOMEM);
	g_fail_put = 0;

	dev.ieee80211_ptr = NULL;
	{
		size_t pkt_len = offsetof(struct WIFI_EVENT, aucBuffer) + sizeof(int32_t);
		struct WIFI_EVENT *ev = calloc(1, pkt_len);
		assert(ev != NULL);
		ev->u2PacketLength = (uint16_t)pkt_len;
		reset_state();
		nicEventRssiMonitor(&adapter, ev);
		assert(g_sent_count == 0);
		free(ev);
	}
	dev.ieee80211_ptr = &wdev;

	g_wiphy = NULL;
	{
		size_t pkt_len = offsetof(struct WIFI_EVENT, aucBuffer) + sizeof(int32_t);
		struct WIFI_EVENT *ev = calloc(1, pkt_len);
		assert(ev != NULL);
		ev->u2PacketLength = (uint16_t)pkt_len;
		reset_state();
		nicEventRssiMonitor(&adapter, ev);
		assert(g_sent_count == 0);
		free(ev);
	}

	assert(g_alloc_count == g_free_count);
	printf("PASS candidate (%zu rssi cases, %zu short-event bounds, null/oom guards)\n",
	       sizeof(samples) / sizeof(samples[0]),
	       offsetof(struct WIFI_EVENT, aucBuffer) + sizeof(int32_t));
	return 0;
}

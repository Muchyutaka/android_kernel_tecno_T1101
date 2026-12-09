/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define OUT
#define GFP_KERNEL 0
#define AIS_DEFAULT_INDEX 0
#define MAC_ADDR_LEN 6
#define PARAM_MAC_ADDR_LEN 6
#define PARAM_WHQL_RSSI_MAX_DBM (-10)
#define WIFI_EVENT_RSSI_MONITOR 7
#define MACSTR "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC2STR(a) (a)[0], (a)[1], (a)[2], (a)[3], (a)[4], (a)[5]
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define DBGLOG(mod, lvl, fmt, ...) ((void)0)
#define kalMemZero(dst, len) memset((dst), 0, (len))
#define kalMemCopy(dst, src, len) memcpy((dst), (src), (len))

struct PARAM_RSSI_MONITOR_EVENT {
	uint8_t version;
	int8_t rssi;
	uint8_t BSSID[PARAM_MAC_ADDR_LEN];
};

struct WIFI_EVENT {
	uint16_t u2PacketLength;
	uint16_t u2PacketType;
	uint8_t ucEID;
	uint8_t ucSeqNum;
	uint8_t ucEventVersion;
	uint8_t aucReserved[1];
	uint8_t ucExtenEID;
	uint8_t aucReserved2[2];
	uint8_t ucS2DIndex;
	uint8_t aucBuffer[];
};

struct BSS_INFO {
	uint8_t aucBSSID[MAC_ADDR_LEN];
};

struct GLUE_INFO;
struct ADAPTER {
	struct GLUE_INFO *prGlueInfo;
};

struct GLUE_INFO {
	struct ADAPTER *prAdapter;
};

struct wireless_dev {
	int dummy;
};

struct net_device {
	struct wireless_dev *ieee80211_ptr;
};

struct wiphy {
	struct GLUE_INFO *priv;
};

#define WIPHY_PRIV(wiphy, glue) ((glue) = (wiphy)->priv)

struct sk_buff {
	uint8_t data[64];
	size_t len;
	size_t cap;
	int event_idx;
	int sent;
};

static int g_fail_alloc;
static int g_fail_put;
static int g_alloc_count;
static int g_free_count;
static int g_sent_count;
static int g_last_event_idx;
static size_t g_last_len;
static uint8_t g_last_payload[64];
static struct wiphy *g_wiphy;
static struct net_device *g_netdev;
static struct BSS_INFO *g_bss;

static struct wiphy *wlanGetWiphy(void)
{
	return g_wiphy;
}

static struct net_device *wlanGetNetDev(struct GLUE_INFO *glue, uint8_t idx)
{
	(void)glue;
	(void)idx;
	return g_netdev;
}

static struct BSS_INFO *aisGetAisBssInfo(struct ADAPTER *ad, uint8_t idx)
{
	(void)ad;
	(void)idx;
	return g_bss;
}

static struct sk_buff *cfg80211_vendor_event_alloc(
	struct wiphy *wiphy, struct wireless_dev *wdev,
	int approxlen, int event_idx, int gfp)
{
	struct sk_buff *skb;

	(void)wiphy;
	(void)wdev;
	(void)gfp;
	if (g_fail_alloc)
		return NULL;
	skb = calloc(1, sizeof(*skb));
	assert(skb != NULL);
	skb->cap = (size_t)approxlen + 32;
	if (skb->cap > sizeof(skb->data))
		skb->cap = sizeof(skb->data);
	skb->event_idx = event_idx;
	g_alloc_count++;
	return skb;
}

static int nla_put_nohdr(struct sk_buff *skb, int attrlen, const void *data)
{
	size_t aligned;

	if (g_fail_put || attrlen < 0)
		return -EMSGSIZE;
	aligned = ((size_t)attrlen + 3u) & ~3u;
	if (skb->len + aligned > skb->cap)
		return -EMSGSIZE;
	memcpy(skb->data + skb->len, data, (size_t)attrlen);
	skb->len += aligned;
	return 0;
}

static int nla_put(struct sk_buff *skb, int attrtype, int attrlen, const void *data)
{
	uint16_t hdr[2];
	size_t total;

	if (g_fail_put || attrlen < 0)
		return -EMSGSIZE;
	total = ((size_t)attrlen + 4u + 3u) & ~3u;
	if (skb->len + total > skb->cap)
		return -EMSGSIZE;
	hdr[0] = (uint16_t)(attrlen + 4);
	hdr[1] = (uint16_t)attrtype;
	memcpy(skb->data + skb->len, hdr, 4);
	memcpy(skb->data + skb->len + 4, data, (size_t)attrlen);
	skb->len += total;
	return 0;
}

static void cfg80211_vendor_event(struct sk_buff *skb, int gfp)
{
	(void)gfp;
	g_sent_count++;
	g_last_event_idx = skb->event_idx;
	g_last_len = skb->len;
	memcpy(g_last_payload, skb->data, skb->len);
	g_free_count++;
	free(skb);
}

static void kfree_skb(struct sk_buff *skb)
{
	if (!skb)
		return;
	g_free_count++;
	free(skb);
}

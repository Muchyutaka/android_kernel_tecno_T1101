/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "abi.h"

typedef uint8_t u_int8_t;

#define IN
#define OUT
#define FALSE 0
#define TRUE 1
#define DBG 0
#define ASSERT(x) do { (void)(x); } while (0)
#define DEBUGFUNC(x) do { } while (0)
#define DBGLOG(...) do { } while (0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define kalMemZero(p, n) memset((p), 0, (n))

#define WLAN_STATUS_SUCCESS 0x00000000
#define WLAN_STATUS_PENDING 0x00000001
#define WLAN_STATUS_FAILURE 0xC0010001
#define WLAN_STATUS_INVALID_LENGTH 0xC0010002
#define WLAN_STATUS_NOT_SUPPORTED 0xC0010003
#define WLAN_STATUS_ADAPTER_NOT_READY 0xC0010004

#define CMD_ID_MAC_MCAST_ADDR 0x18
#define CMD_ID_SET_RX_FILTER 0x0A

enum ENUM_ACPI_STATE {
	ACPI_STATE_D0,
	ACPI_STATE_D1,
	ACPI_STATE_D2,
	ACPI_STATE_D3
};

struct BSS_INFO {
	enum ENUM_NETWORK_TYPE eNetworkType;
	u_int8_t fgIsInUse;
	u_int8_t fgIsNetActive;
	uint8_t ucBssIndex;
};

#define IS_BSS_AIS(_prBssInfo) \
	((_prBssInfo)->eNetworkType == NETWORK_TYPE_AIS)

struct GLUE_INFO {
	u_int8_t fgIsInSuspendMode;
};

struct ADAPTER {
	struct GLUE_INFO *prGlueInfo;
	struct BSS_INFO *aprBssInfo[MAX_BSSID_NUM + 1];
	uint8_t ucHwBssIdNum;
	uint8_t ucP2PDevBssIdx;
	uint32_t u4OsPacketFilter;
	enum ENUM_ACPI_STATE rAcpiState;
	u_int8_t fgIsRadioOff;
	u_int8_t fgAllMulicastFilter;
};

typedef void (*PFN_CMD_DONE)(void);
typedef void (*PFN_CMD_TIMEOUT)(void);

static struct GLUE_INFO g_glue;
static struct BSS_INFO g_bss[MAX_BSSID_NUM + 1];
static struct ADAPTER g_adapter;

static unsigned int g_rx_filter_cmds;
static uint32_t g_wire_filter;
static unsigned int g_mcast_cmds;
static unsigned int g_invalidate_calls;
static uint32_t g_mcast_result = WLAN_STATUS_PENDING;

static void nicCmdEventSetCommon(void)
{
}

static void nicOidCmdTimeoutCommon(void)
{
}

static uint8_t GET_IOCTL_BSSIDX(struct ADAPTER *prAdapter)
{
	(void)prAdapter;
	return 0;
}

static void rxfilterDriverInvalidate(struct ADAPTER *adapter, unsigned int bss)
{
	(void)adapter;
	(void)bss;
	g_invalidate_calls++;
}

static uint32_t wlanSendSetQueryCmd(struct ADAPTER *prAdapter, uint8_t ucCID,
				    u_int8_t fgSetQuery, u_int8_t fgNeedResp,
				    u_int8_t fgIsOid, PFN_CMD_DONE pfCmdDone,
				    PFN_CMD_TIMEOUT pfCmdTimeout,
				    uint32_t u4SetQueryInfoLen,
				    uint8_t *pucInfoBuffer,
				    void *pvSetQueryBuffer,
				    uint32_t u4SetQueryBufferLen)
{
	(void)prAdapter;
	(void)fgSetQuery;
	(void)fgNeedResp;
	(void)fgIsOid;
	(void)pfCmdDone;
	(void)pfCmdTimeout;
	(void)pvSetQueryBuffer;
	(void)u4SetQueryBufferLen;

	if (ucCID == CMD_ID_MAC_MCAST_ADDR) {
		g_mcast_cmds++;
		return g_mcast_result;
	}
	if (ucCID == CMD_ID_SET_RX_FILTER) {
		struct CMD_RX_PACKET_FILTER wire;

		if (u4SetQueryInfoLen != sizeof(wire) || !pucInfoBuffer) {
			fprintf(stderr, "FAIL: bad CMD_ID_SET_RX_FILTER payload\n");
			exit(1);
		}
		memcpy(&wire, pucInfoBuffer, sizeof(wire));
		g_rx_filter_cmds++;
		g_wire_filter = wire.u4RxPacketFilter;
		return WLAN_STATUS_PENDING;
	}
	return WLAN_STATUS_PENDING;
}

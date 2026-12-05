/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */

#include "precomp.h"
#include "gl_os.h"
#include "gl_wext_priv.h"
#include "rxfilter_control.h"
#include "rxfilter_driver.h"
#if CFG_ENABLE_WIFI_DIRECT
#include "gl_p2p_os.h"
#endif

#define MINDONE_PRIV_CMD_MAX_LEN 4096

#define CMD_RSSI "RSSI"
#define CMD_AP_START "SET_AP_START"
#define CMD_LINKSPEED "LINKSPEED"
#define CMD_SETSUSPENDMODE "SETSUSPENDMODE"
#define CMD_SET_DTIM_MULTIPLIER "SET_DTIM_MULTIPLIER"
#define CMD_SETBAND "SETBAND"
#define CMD_GETBAND "GETBAND"
#define CMD_COUNTRY "COUNTRY"
#define CMD_GET_COUNTRY "GETCOUNTRY"
#define CMD_BTCOEXMODE "BTCOEXMODE"
#define CMD_BTCOEXSCAN_START "BTCOEXSCAN-START"
#define CMD_BTCOEXSCAN_STOP "BTCOEXSCAN-STOP"
#define CMD_P2P_SET_PS "P2P_SET_PS"
#define CMD_P2P_SET_NOA "P2P_SET_NOA"

#define CMD_BAND_TYPE_AUTO 0
#define CMD_BAND_TYPE_5G 1
#define CMD_BAND_TYPE_2G 2

struct android_wifi_priv_cmd {
	char *buf;
	int used_len;
	int total_len;
};

struct mindone_priv_cmd_entry {
	const char *cmd;
	int (*handler)(struct net_device *prNetDev, char *pcCommand, int i4TotalLen);
};

static int mindone_validate_priv_cmd_bounds(int used_len, int total_len)
{
	if (total_len <= 0 || total_len > MINDONE_PRIV_CMD_MAX_LEN)
		return -EINVAL;
	if (used_len < 0 || used_len > total_len)
		return -EINVAL;
	return 0;
}

static int priv_is_rxfilter_command(const char *command, int length)
{
	return length >= 8 && !strnicmp(command, "RXFILTER", 8);
}

static int priv_driver_rxfilter(struct net_device *device, const char *command,
				int length)
{
	struct GLUE_INFO *glue = *((struct GLUE_INFO **)netdev_priv(device));
	int operation = rxfilter_parse(command, length);
	int result;

	if (operation < 0)
		return operation;
	if (!glue)
		return -ENODEV;
	result = rxfilterDriverApply(glue->prAdapter, wlanGetBssIdx(device), operation);
	if (result != -ENODATA)
		return result;
	result = wlanSyncMulticastList(device);
	if (result)
		return result;
	return rxfilterDriverApply(glue->prAdapter, wlanGetBssIdx(device), operation);
}

static int priv_driver_get_linkspeed(struct net_device *prNetDev,
				     char *pcCommand, int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	struct PARAM_LINK_SPEED_EX rLinkSpeed;
	uint32_t rStatus;
	uint32_t u4BufLen = 0;
	uint32_t u4Rate;
	uint8_t ucBssIndex;

	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	ucBssIndex = wlanGetBssIdx(prNetDev);

	if (!netif_carrier_ok(prNetDev))
		return -ENOLINK;
	if (ucBssIndex >= BSSID_NUM)
		return -EFAULT;

	kalMemSet(&rLinkSpeed, 0, sizeof(rLinkSpeed));
	rStatus = kalIoctl(prGlueInfo,
			   wlanoidQueryLinkSpeedEx,
			   &rLinkSpeed, sizeof(rLinkSpeed),
			   TRUE, TRUE, TRUE, &u4BufLen);
	if (rStatus != WLAN_STATUS_SUCCESS)
		return -EIO;

	u4Rate = rLinkSpeed.rLq[ucBssIndex].u2TxLinkSpeed;
	return kalSnprintf(pcCommand, i4TotalLen, "TxLinkSpeed %u",
			   (unsigned int)(u4Rate * 100));
}

static int priv_driver_set_band(struct net_device *prNetDev, char *pcCommand,
				int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	struct ADAPTER *prAdapter;
	int32_t i4Argc = 0;
	uint32_t ucBand = 0;
	enum ENUM_BAND eBand = BAND_NULL;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	if (!prGlueInfo || !prGlueInfo->prAdapter)
		return -ENODEV;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	prAdapter = prGlueInfo->prAdapter;
	if (i4Argc >= 2 && kalkStrtou32(apcArgv[1], 0, &ucBand) == 0) {
		if (ucBand == CMD_BAND_TYPE_5G)
			eBand = BAND_5G;
		else if (ucBand == CMD_BAND_TYPE_2G)
			eBand = BAND_2G4;
		else if (ucBand == CMD_BAND_TYPE_AUTO)
			eBand = BAND_NULL;
		prAdapter->aePreferBand[KAL_NETWORK_TYPE_AIS_INDEX] = eBand;
	}
	return 0;
}

static int priv_driver_set_country(struct net_device *prNetDev,
				   char *pcCommand, int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	uint32_t rStatus;
	uint32_t u4BufLen = 0;
	int32_t i4Argc = 0;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};
	uint8_t aucCountry[4] = {0, 0, 0, 0};
	size_t count;

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	if (!prGlueInfo)
		return -ENODEV;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	if (i4Argc < 2)
		return 0;

	count = kalStrnLen(apcArgv[1], sizeof(aucCountry));
	if (count < 2)
		return -EINVAL;

	if (regd_is_single_sku_en()) {
		size_t i;

		for (i = 0; i < count; i++)
			aucCountry[i] = apcArgv[1][i];
		rStatus = kalIoctl(prGlueInfo, wlanoidSetCountryCode,
				   aucCountry, count,
				   FALSE, FALSE, TRUE, &u4BufLen);
	} else {
		aucCountry[0] = apcArgv[1][0];
		aucCountry[1] = apcArgv[1][1];
		rStatus = kalIoctl(prGlueInfo, wlanoidSetCountryCode,
				   aucCountry, 2,
				   FALSE, FALSE, TRUE, &u4BufLen);
	}

	return (rStatus == WLAN_STATUS_SUCCESS) ? 0 : -EIO;
}

static int priv_driver_get_country(struct net_device *prNetDev,
				   char *pcCommand, int i4TotalLen)
{
	uint32_t country;

	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	if (!regd_is_single_sku_en())
		return kalSnprintf(pcCommand, i4TotalLen, "Not Supported.");

	country = rlmDomainGetCountryCode();
	return kalSnprintf(pcCommand, i4TotalLen, "\nCountry Code: (0x%x)", country);
}

static int priv_driver_set_dtim_multiplier(struct net_device *prNetDev,
					   char *pcCommand, int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	int32_t i4Argc = 0;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};
	uint32_t u4Multiplier = 0;

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	if (!prGlueInfo || !prGlueInfo->prAdapter)
		return -ENODEV;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	if (i4Argc < 2 || kalkStrtou32(apcArgv[1], 0, &u4Multiplier))
		return -EINVAL;
	if (u4Multiplier > 255)
		u4Multiplier = 255;

	prGlueInfo->prAdapter->rWifiVar.ucHostMaxMdtim = (uint8_t)u4Multiplier;
	if (prGlueInfo->fgIsInSuspendMode)
		wlanNotifyFwSuspend(prGlueInfo, prNetDev, TRUE);
	return 0;
}

static int priv_driver_set_suspend_mode(struct net_device *prNetDev,
					char *pcCommand, int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	int32_t i4Argc = 0;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};
	u_int8_t fgEnable;
	uint32_t u4Enable = 0;

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	if (!prGlueInfo)
		return -ENODEV;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	if (i4Argc >= 2) {
		if (kalkStrtou32(apcArgv[1], 0, &u4Enable))
			u4Enable = 0;
		fgEnable = (u4Enable == 1) ? TRUE : FALSE;
		if (prGlueInfo->fgIsInSuspendMode == fgEnable)
			return 0;
		prGlueInfo->fgIsInSuspendMode = fgEnable;
		wlanSetSuspendMode(prGlueInfo, fgEnable);
		p2pSetSuspendMode(prGlueInfo, fgEnable);
	}
	return 0;
}

static int priv_driver_set_ap_start(struct net_device *prNetDev,
				    char *pcCommand, int i4TotalLen)
{
	struct PARAM_CUSTOM_P2P_SET_STRUCT rSetP2P;
	int32_t i4Argc = 0;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	if (i4Argc < 2 || kalkStrtou32(apcArgv[1], 0, &rSetP2P.u4Mode))
		return -EINVAL;

	if (rSetP2P.u4Mode >= RUNNING_P2P_MODE_NUM) {
		rSetP2P.u4Mode = 0;
		rSetP2P.u4Enable = 0;
	} else {
		rSetP2P.u4Enable = 1;
	}

	return wlanSetP2pMode(prNetDev, rSetP2P, TRUE);
}

#if CFG_ENABLE_WIFI_DIRECT
static int priv_driver_set_p2p_ps(struct net_device *prNetDev,
				  char *pcCommand, int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	struct ADAPTER *prAdapter;
	struct BSS_INFO *prBssInfo;
	struct P2P_SPECIFIC_BSS_INFO *prP2pSpecBssInfo;
	struct PARAM_CUSTOM_OPPPS_PARAM_STRUCT *rOppPsParam;
	uint32_t rStatus;
	uint32_t u4BufLen = 0;
	int32_t i4Argc = 0;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};
	uint32_t ucRoleIdx = 0;
	uint8_t ucBssIdx = 0;
	uint32_t u4CTwindowMs = 0;

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	if (!prGlueInfo || !prGlueInfo->prAdapter)
		return -ENODEV;
	prAdapter = prGlueInfo->prAdapter;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	if (i4Argc <= 2)
		return -EINVAL;
	if (kalkStrtou32(apcArgv[1], 0, &ucRoleIdx))
		return -EINVAL;
	if (kalkStrtou32(apcArgv[2], 0, &u4CTwindowMs))
		return -EINVAL;
	if (ucRoleIdx >= BSS_P2P_NUM)
		return -EINVAL;
	if (p2pFuncRoleToBssIdx(prAdapter, ucRoleIdx, &ucBssIdx) != WLAN_STATUS_SUCCESS)
		return -EINVAL;
	if (ucBssIdx >= MAX_BSSID_NUM)
		return -EINVAL;

	prBssInfo = prAdapter->aprBssInfo[ucBssIdx];
	if (!prBssInfo || !prBssInfo->fgIsInUse || prBssInfo->eIftype != IFTYPE_P2P_GO)
		return -EINVAL;

	prP2pSpecBssInfo = prAdapter->rWifiVar.prP2pSpecificBssInfo[ucRoleIdx];
	if (!prP2pSpecBssInfo)
		return -EINVAL;

	if (u4CTwindowMs > 0)
		u4CTwindowMs |= BIT(7);

	rOppPsParam = &prP2pSpecBssInfo->rOppPsParam;
	rOppPsParam->u4CTwindowMs = u4CTwindowMs;
	rOppPsParam->ucBssIdx = ucBssIdx;

	rStatus = kalIoctl(prGlueInfo, wlanoidSetOppPsParam, rOppPsParam,
			   sizeof(struct PARAM_CUSTOM_OPPPS_PARAM_STRUCT),
			   FALSE, FALSE, TRUE, &u4BufLen);
	return (rStatus == WLAN_STATUS_SUCCESS) ? 0 : -EIO;
}

static int priv_driver_set_p2p_noa(struct net_device *prNetDev,
				   char *pcCommand, int i4TotalLen)
{
	struct GLUE_INFO *prGlueInfo;
	struct ADAPTER *prAdapter;
	struct BSS_INFO *prBssInfo;
	struct P2P_SPECIFIC_BSS_INFO *prP2pSpecBssInfo;
	struct PARAM_CUSTOM_NOA_PARAM_STRUCT *rNoaParam;
	uint32_t rStatus;
	uint32_t u4BufLen = 0;
	int32_t i4Argc = 0;
	int8_t *apcArgv[WLAN_CFG_ARGV_MAX] = {0};
	uint32_t ucRoleIdx = 0;
	uint8_t ucBssIdx = 0;
	uint32_t u4NoaCount = 0;
	uint32_t u4NoaIntervalMs = 0;
	uint32_t u4NoaDurationMs = 0;

	(void)i4TotalLen;
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE)
		return -EINVAL;
	prGlueInfo = *((struct GLUE_INFO **)netdev_priv(prNetDev));
	if (!prGlueInfo || !prGlueInfo->prAdapter)
		return -ENODEV;
	prAdapter = prGlueInfo->prAdapter;

	wlanCfgParseArgument(pcCommand, &i4Argc, apcArgv);
	if (i4Argc <= 4)
		return -EINVAL;
	if (kalkStrtou32(apcArgv[1], 0, &ucRoleIdx))
		return -EINVAL;
	if (kalkStrtou32(apcArgv[2], 0, &u4NoaCount))
		return -EINVAL;
	if (kalkStrtou32(apcArgv[3], 0, &u4NoaIntervalMs))
		return -EINVAL;
	if (kalkStrtou32(apcArgv[4], 0, &u4NoaDurationMs))
		return -EINVAL;
	if (ucRoleIdx >= BSS_P2P_NUM)
		return -EINVAL;
	if (p2pFuncRoleToBssIdx(prAdapter, ucRoleIdx, &ucBssIdx) != WLAN_STATUS_SUCCESS)
		return -EINVAL;
	if (ucBssIdx >= MAX_BSSID_NUM)
		return -EINVAL;

	prBssInfo = prAdapter->aprBssInfo[ucBssIdx];
	if (!prBssInfo || !prBssInfo->fgIsInUse || prBssInfo->eIftype != IFTYPE_P2P_GO)
		return -EINVAL;

	prP2pSpecBssInfo = prAdapter->rWifiVar.prP2pSpecificBssInfo[ucRoleIdx];
	if (!prP2pSpecBssInfo)
		return -EINVAL;

	rNoaParam = &prP2pSpecBssInfo->rNoaParam;
	rNoaParam->u4NoaCount = u4NoaCount;
	rNoaParam->u4NoaIntervalMs = u4NoaIntervalMs;
	rNoaParam->u4NoaDurationMs = u4NoaDurationMs;
	rNoaParam->ucBssIdx = ucBssIdx;

	rStatus = kalIoctl(prGlueInfo, wlanoidSetNoaParam, rNoaParam,
			   sizeof(struct PARAM_CUSTOM_NOA_PARAM_STRUCT),
			   FALSE, FALSE, TRUE, &u4BufLen);
	return (rStatus == WLAN_STATUS_SUCCESS) ? 0 : -EIO;
}
#endif

static const struct mindone_priv_cmd_entry mindone_priv_cmds[] = {
	{CMD_AP_START, priv_driver_set_ap_start},
	{CMD_LINKSPEED, priv_driver_get_linkspeed},
	{CMD_SETSUSPENDMODE, priv_driver_set_suspend_mode},
	{CMD_SET_DTIM_MULTIPLIER, priv_driver_set_dtim_multiplier},
	{CMD_SETBAND, priv_driver_set_band},
	{CMD_COUNTRY, priv_driver_set_country},
	{CMD_GET_COUNTRY, priv_driver_get_country},
#if CFG_ENABLE_WIFI_DIRECT
	{CMD_P2P_SET_PS, priv_driver_set_p2p_ps},
	{CMD_P2P_SET_NOA, priv_driver_set_p2p_noa},
#endif
};

static int32_t mindone_dispatch_priv_cmd(struct net_device *prNetDev, char *pcCommand,
					 int32_t i4TotalLen)
{
	int32_t i4BytesWritten = -EOPNOTSUPP;
	size_t i;

	ASSERT_RTNL();
	if (g_u4HaltFlag) {
		DBGLOG(REQ, WARN, "wlan is halt, skip priv_driver_cmds\n");
		return -ENODEV;
	}
	if (GLUE_CHK_PR2(prNetDev, pcCommand) == FALSE || i4TotalLen <= 0)
		return -EINVAL;

	if (priv_is_rxfilter_command(pcCommand, i4TotalLen))
		return priv_driver_rxfilter(prNetDev, pcCommand, i4TotalLen);

	for (i = 0; i < ARRAY_SIZE(mindone_priv_cmds); i++) {
		size_t cmd_len = strlen(mindone_priv_cmds[i].cmd);

		if (strnicmp(pcCommand, mindone_priv_cmds[i].cmd, cmd_len) == 0 &&
		    (pcCommand[cmd_len] == '\0' || pcCommand[cmd_len] == ' ')) {
			i4BytesWritten = mindone_priv_cmds[i].handler(
				prNetDev, pcCommand, i4TotalLen);
			break;
		}
	}

	if (i == ARRAY_SIZE(mindone_priv_cmds)) {
		if (strnicmp(pcCommand, CMD_RSSI, strlen(CMD_RSSI)) == 0 ||
		    strnicmp(pcCommand, CMD_GETBAND, strlen(CMD_GETBAND)) == 0) {
			i4BytesWritten = 0;
		} else if (strnicmp(pcCommand, CMD_BTCOEXMODE, strlen(CMD_BTCOEXMODE)) == 0 ||
			   strnicmp(pcCommand, CMD_BTCOEXSCAN_START, strlen(CMD_BTCOEXSCAN_START)) == 0 ||
			   strnicmp(pcCommand, CMD_BTCOEXSCAN_STOP, strlen(CMD_BTCOEXSCAN_STOP)) == 0) {
			i4BytesWritten = -EOPNOTSUPP;
		} else {
			i4BytesWritten = -EOPNOTSUPP;
		}
	}

	if (i4BytesWritten >= 0) {
		if (i4BytesWritten == 0)
			pcCommand[0] = '\0';
		if (i4BytesWritten >= i4TotalLen)
			i4BytesWritten = i4TotalLen - 1;
		pcCommand[i4BytesWritten] = '\0';
		i4BytesWritten++;
	}

	return i4BytesWritten;
}

int android_private_support_driver_cmd(IN struct net_device *prNetDev,
				       IN OUT struct ifreq *prReq, IN int i4Cmd)
{
	struct android_wifi_priv_cmd priv_cmd;
	char *command;
	int ret = 0;
	int bytes_written;
	int rxfilter;

	(void)i4Cmd;
	if (!prReq || !prReq->ifr_data)
		return -EINVAL;
	if (copy_from_user(&priv_cmd, prReq->ifr_data, sizeof(priv_cmd)))
		return -EFAULT;
	if (!priv_cmd.buf)
		return -EINVAL;
	ret = mindone_validate_priv_cmd_bounds(priv_cmd.used_len, priv_cmd.total_len);
	if (ret)
		return ret;

	command = kzalloc((size_t)priv_cmd.total_len + 1, GFP_KERNEL);
	if (!command)
		return -ENOMEM;

	if (copy_from_user(command, priv_cmd.buf, (size_t)priv_cmd.total_len)) {
		ret = -EFAULT;
		goto out_free;
	}
	command[priv_cmd.total_len] = '\0';

	rxfilter = priv_is_rxfilter_command(command, priv_cmd.total_len);
	if (rxfilter && !memchr(command, 0, (size_t)priv_cmd.total_len))
		bytes_written = -EOPNOTSUPP;
	else
		bytes_written = mindone_dispatch_priv_cmd(prNetDev, command, priv_cmd.total_len);

	if (bytes_written == -EOPNOTSUPP && !rxfilter)
		bytes_written = kalSnprintf(command, priv_cmd.total_len, "%s", "NotSupport");

	if (bytes_written >= 0) {
		if (bytes_written == 0)
			command[0] = '\0';
		if (bytes_written >= priv_cmd.total_len)
			bytes_written = priv_cmd.total_len;
		else
			bytes_written++;
		priv_cmd.used_len = bytes_written;
		if (copy_to_user(priv_cmd.buf, command, (size_t)bytes_written))
			ret = -EFAULT;
	} else {
		ret = bytes_written;
	}

out_free:
	kfree(command);
	return ret;
}

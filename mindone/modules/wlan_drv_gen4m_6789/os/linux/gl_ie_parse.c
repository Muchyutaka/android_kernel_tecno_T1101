/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */

#include "precomp.h"
#include "gl_os.h"
#include "gl_wext.h"

u_int8_t
wextSrchDesiredWPAIE(IN uint8_t *pucIEStart,
		     IN int32_t i4TotalIeLen, IN uint8_t ucDesiredElemId,
		     OUT uint8_t **ppucDesiredIE)
{
	size_t rem;

	if (!pucIEStart || !ppucDesiredIE || i4TotalIeLen < 2)
		return FALSE;

	rem = (size_t)i4TotalIeLen;
	while (rem >= 2) {
		size_t ie_len = (size_t)pucIEStart[1] + 2;

		if (ie_len > rem)
			return FALSE;

		if (pucIEStart[0] == ucDesiredElemId) {
			if (ucDesiredElemId != 0xDD) {
				*ppucDesiredIE = pucIEStart;
				return TRUE;
			}
			if (pucIEStart[1] >= 4 &&
			    memcmp(&pucIEStart[2], "\x00\x50\xf2\x01", 4) == 0) {
				*ppucDesiredIE = pucIEStart;
				return TRUE;
			}
		}

		rem -= ie_len;
		pucIEStart += ie_len;
	}

	return FALSE;
}

#if CFG_SUPPORT_PASSPOINT
u_int8_t
wextSrchDesiredHS20IE(IN uint8_t *pucIEStart,
		      IN int32_t i4TotalIeLen, OUT uint8_t **ppucDesiredIE)
{
	size_t rem;

	if (!pucIEStart || !ppucDesiredIE || i4TotalIeLen < 2)
		return FALSE;

	rem = (size_t)i4TotalIeLen;
	while (rem >= 2) {
		size_t ie_len = (size_t)pucIEStart[1] + 2;

		if (ie_len > rem)
			return FALSE;

		if (pucIEStart[0] == ELEM_ID_VENDOR &&
		    pucIEStart[1] >= ELEM_MIN_LEN_HS20_INDICATION &&
		    pucIEStart[1] >= 4 &&
		    memcmp(&pucIEStart[2], "\x50\x6f\x9a\x10", 4) == 0) {
			*ppucDesiredIE = pucIEStart;
			return TRUE;
		}

		rem -= ie_len;
		pucIEStart += ie_len;
	}

	return FALSE;
}
#endif

#if CFG_SUPPORT_WPS
u_int8_t
wextSrchDesiredWPSIE(IN uint8_t *pucIEStart,
		     IN int32_t i4TotalIeLen, IN uint8_t ucDesiredElemId,
		     OUT uint8_t **ppucDesiredIE)
{
	size_t rem;

	if (!pucIEStart || !ppucDesiredIE || i4TotalIeLen < 2)
		return FALSE;

	rem = (size_t)i4TotalIeLen;
	while (rem >= 2) {
		size_t ie_len = (size_t)pucIEStart[1] + 2;

		if (ie_len > rem)
			return FALSE;

		if (pucIEStart[0] == ucDesiredElemId) {
			if (ucDesiredElemId != 0xDD) {
				*ppucDesiredIE = pucIEStart;
				return TRUE;
			}
			if (pucIEStart[1] >= 4 &&
			    memcmp(&pucIEStart[2], "\x00\x50\xf2\x04", 4) == 0) {
				*ppucDesiredIE = pucIEStart;
				return TRUE;
			}
		}

		rem -= ie_len;
		pucIEStart += ie_len;
	}

	return FALSE;
}
#endif

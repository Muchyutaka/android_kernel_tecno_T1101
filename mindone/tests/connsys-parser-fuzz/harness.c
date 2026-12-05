// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
#define _DEFAULT_SOURCE
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t UINT8;
typedef char INT8;
typedef uint32_t UINT32;
typedef int32_t INT32;
typedef uint8_t u_int8_t;

#define IN
#define OUT
#define TRUE 1
#define FALSE 0
#define ELEM_ID_VENDOR 221
#define ELEM_MIN_LEN_HS20_INDICATION 5
#define MINDONE_PRIV_CMD_MAX_LEN 4096

static int kstrtou32(const char *s, unsigned int base, UINT32 *res)
{
    char *end = NULL;
    unsigned long val;
    if (!s || *s == '\0' || *s == '-' || *s == '+' || isspace((unsigned char)*s))
        return -EINVAL;
    errno = 0;
    val = strtoul(s, &end, (int)base);
    if (errno == ERANGE || !end || *end != '\0' || val > UINT32_MAX)
        return -ERANGE;
    *res = (UINT32)val;
    return 0;
}

#include "extracted_parsers.inc"

static uint32_t xorshift32(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void test_wmt_dynamic_dump(void)
{
    UINT32 out[10];
    const UINT8 good[] = "0x100/256/0xdeadbeef/0/";
    memset(out, 0, sizeof(out));
    assert(wmt_dev_parse_dynamic_dump(good, (UINT32)strlen((const char *)good), out) == 0);
    assert(out[0] == 0x100 && out[1] == 256 && out[2] == 0xdeadbeefU && out[3] == 0);

    const UINT8 eleven_chars[] = "12345678901/";
    memset(out, 0, sizeof(out));
    assert(wmt_dev_parse_dynamic_dump(eleven_chars, (UINT32)strlen((const char *)eleven_chars), out) == -EINVAL);

    const UINT8 ten_eleven[] = "11111111111/22222222222/33333333333/44444444444/55555555555/66666666666/77777777777/88888888888/99999999999/00000000000/";
    memset(out, 0, sizeof(out));
    assert(wmt_dev_parse_dynamic_dump(ten_eleven, (UINT32)strlen((const char *)ten_eleven), out) == -EINVAL);

    const UINT8 max_ten[] = "1/2/3/4/5/6/7/8/9/10/11/12/";
    memset(out, 0, sizeof(out));
    assert(wmt_dev_parse_dynamic_dump(max_ten, (UINT32)strlen((const char *)max_ten), out) == 0);
    assert(out[0] == 1 && out[9] == 10);

    uint32_t rng = 0x12345678U;
    for (int iter = 0; iter < 50000; iter++) {
        size_t len = (xorshift32(&rng) % 160) + 1;
        UINT8 *buf = malloc(len);
        assert(buf);
        for (size_t i = 0; i < len; i++) {
            uint32_t r = xorshift32(&rng);
            if ((r & 7) == 0)
                buf[i] = '/';
            else if ((r & 31) == 1)
                buf[i] = 0;
            else
                buf[i] = (UINT8)('0' + (r % 80));
        }
        memset(out, 0, sizeof(out));
        (void)wmt_dev_parse_dynamic_dump(buf, (UINT32)len, out);
        free(buf);
    }
}

static void test_priv_cmd_bounds(void)
{
    assert(mindone_validate_priv_cmd_bounds(0, 1) == 0);
    assert(mindone_validate_priv_cmd_bounds(64, 64) == 0);
    assert(mindone_validate_priv_cmd_bounds(4096, 4096) == 0);
    assert(mindone_validate_priv_cmd_bounds(0, 0) == -EINVAL);
    assert(mindone_validate_priv_cmd_bounds(0, -1) == -EINVAL);
    assert(mindone_validate_priv_cmd_bounds(0, 4097) == -EINVAL);
    assert(mindone_validate_priv_cmd_bounds(0, INT_MAX) == -EINVAL);
    assert(mindone_validate_priv_cmd_bounds(-1, 64) == -EINVAL);
    assert(mindone_validate_priv_cmd_bounds(65, 64) == -EINVAL);
}

static void test_ie_parsers(void)
{
    uint8_t *found = NULL;
    uint8_t valid_wpa[] = {0x00, 0x02, 'O', 'K', 0xDD, 0x06, 0x00, 0x50, 0xf2, 0x01, 0x01, 0x00};
    assert(wextSrchDesiredWPAIE(valid_wpa, (int32_t)sizeof(valid_wpa), 0xDD, &found) == TRUE);
    assert(found == &valid_wpa[4]);

    uint8_t valid_wps[] = {0xDD, 0x05, 0x00, 0x50, 0xf2, 0x04, 0x10};
    assert(wextSrchDesiredWPSIE(valid_wps, (int32_t)sizeof(valid_wps), 0xDD, &found) == TRUE);
    assert(found == valid_wps);

    uint8_t valid_hs20[] = {0xDD, 0x05, 0x50, 0x6f, 0x9a, 0x10, 0x00};
    assert(wextSrchDesiredHS20IE(valid_hs20, (int32_t)sizeof(valid_hs20), &found) == TRUE);
    assert(found == valid_hs20);

    uint8_t *trunc = malloc(3);
    assert(trunc);
    trunc[0] = 0xDD;
    trunc[1] = 0xFF;
    trunc[2] = 0x00;
    assert(wextSrchDesiredWPAIE(trunc, 3, 0xDD, &found) == FALSE);
    assert(wextSrchDesiredWPSIE(trunc, 3, 0xDD, &found) == FALSE);
    assert(wextSrchDesiredHS20IE(trunc, 3, &found) == FALSE);
    free(trunc);

    uint8_t *over_then_valid = malloc(12);
    assert(over_then_valid);
    over_then_valid[0] = 0x01;
    over_then_valid[1] = 200;
    memcpy(over_then_valid + 2, valid_wps, sizeof(valid_wps));
    assert(wextSrchDesiredWPSIE(over_then_valid, 12, 0xDD, &found) == FALSE);
    free(over_then_valid);

    assert(wextSrchDesiredWPAIE(NULL, 10, 0x30, &found) == FALSE);
    assert(wextSrchDesiredWPAIE(valid_wpa, -5, 0xDD, &found) == FALSE);
    assert(wextSrchDesiredHS20IE(valid_hs20, 1, &found) == FALSE);

    uint32_t rng = 0x87654321U;
    for (int iter = 0; iter < 50000; iter++) {
        size_t len = (xorshift32(&rng) % 64) + 1;
        uint8_t *buf = malloc(len);
        assert(buf);
        for (size_t i = 0; i < len; i++)
            buf[i] = (uint8_t)(xorshift32(&rng) & 0xFF);
        (void)wextSrchDesiredWPAIE(buf, (int32_t)len, 0xDD, &found);
        (void)wextSrchDesiredWPAIE(buf, (int32_t)len, 0x30, &found);
        (void)wextSrchDesiredWPSIE(buf, (int32_t)len, 0xDD, &found);
        (void)wextSrchDesiredHS20IE(buf, (int32_t)len, &found);
        free(buf);
    }
}

int main(void)
{
    test_wmt_dynamic_dump();
    test_priv_cmd_bounds();
    test_ie_parsers();
    puts("PASS");
    return 0;
}

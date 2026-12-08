/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "abi.h"

#define __user
#define READ_ONCE(x) (x)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))

#define CAPTURE_MAX 256
#define CAPTURE_LEN 512

typedef int wait_queue_head_t;
struct task_struct;

static char g_captured[CAPTURE_MAX][CAPTURE_LEN];
static unsigned int g_capture_count;
static unsigned int g_capture_overflow;
static unsigned int g_warn_count;

static void capture(const char *text)
{
	if (g_capture_count >= CAPTURE_MAX) {
		g_capture_overflow++;
		return;
	}
	if (strlen(text) >= CAPTURE_LEN) {
		fprintf(stderr, "FAIL: captured line too long\n");
		exit(1);
	}
	strcpy(g_captured[g_capture_count], text);
	g_capture_count++;
}

static void pr_info(const char *format, const char *text)
{
	if (strcmp(format, "%s\n") != 0) {
		fprintf(stderr, "FAIL: unexpected kprint_line format\n");
		exit(1);
	}
	capture(text);
}

static void pr_warn(const char *format, ...)
{
	(void)format;
	g_warn_count++;
}

static unsigned long copy_to_user(void *to, const void *from,
				  unsigned long length)
{
	memcpy(to, from, length);
	return 0;
}

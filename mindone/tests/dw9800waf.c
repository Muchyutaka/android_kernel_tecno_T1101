// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef int spinlock_t;
struct i2c_client { unsigned short addr; };
struct inode { int unused; };
struct file { int unused; };
#define AF_DRVNAME "DW9800WAF_DRV"
#define AF_I2C_SLAVE_ADDR 0x18
#define LOG_INF(...) ((void)0)
#define pr_warn_ratelimited(...) ((void)0)
#define spin_lock(l) ((void)(l))
#define spin_unlock(l) ((void)(l))

static struct i2c_client *g_pstAF_I2Cclient;
static int *g_pAF_Opened;
static spinlock_t *g_pAF_SpinLock;
static unsigned long g_u4AF_INF;
static unsigned long g_u4AF_MACRO = 1023;
static unsigned long g_u4TargetPosition;
static unsigned long g_u4CurrPosition;

struct tx_rec {
    unsigned short addr;
    int len;
    u8 data[4];
};
static struct tx_rec g_tx[64];
static int g_tx_count;
static int g_msleep_calls;
static int g_usleep_calls;
static u8 g_reg03 = 0xfe;
static u8 g_reg04 = 0x34;
static u8 g_last_read_reg;
static bool g_fail_recv;
static bool g_fail_send;

static int i2c_master_send(struct i2c_client *client, const char *buf, int count)
{
    if (g_fail_send)
        return -EIO;
    if (count == 1) {
        g_last_read_reg = (u8)buf[0];
        return 1;
    }
    assert(g_tx_count < 64 && count <= 4);
    g_tx[g_tx_count].addr = client->addr;
    g_tx[g_tx_count].len = count;
    for (int i = 0; i < count; i++)
        g_tx[g_tx_count].data[i] = (u8)buf[i];
    ++g_tx_count;
    return count;
}

static int i2c_master_recv(struct i2c_client *client, char *buf, int count)
{
    (void)client;
    if (g_fail_recv || count != 1)
        return -EIO;
    buf[0] = g_last_read_reg == 0x03 ? (char)g_reg03 : (char)g_reg04;
    return 1;
}

static void usleep_range(unsigned long min_us, unsigned long max_us)
{
    assert(min_us >= 100 && max_us >= min_us);
    ++g_usleep_calls;
}

static void msleep(unsigned int ms)
{
    assert(ms >= 1);
    ++g_msleep_calls;
}

PRODUCTION_FUNCTIONS

static void reset_env(struct i2c_client *client, spinlock_t *lock, int *opened)
{
    client->addr = 0x55;
    *opened = 1;
    g_u4AF_INF = 0;
    g_u4AF_MACRO = 1023;
    g_u4TargetPosition = 0;
    g_u4CurrPosition = 0;
    g_tx_count = 0;
    g_msleep_calls = 0;
    g_usleep_calls = 0;
    g_fail_recv = false;
    g_fail_send = false;
    DW9800WAF_SetI2Cclient(client, lock, opened);
    assert(client->addr == 0x0c);
}

int main(void)
{
    struct i2c_client client;
    spinlock_t lock = 0;
    int opened = 0;

    reset_env(&client, &lock, &opened);
    unsigned short pos = 0;
    assert(s4DW9800WAF_ReadReg(&pos) == 0);
    assert(pos == 0x0234u);

    g_fail_recv = true;
    assert(s4DW9800WAF_ReadReg(&pos) == -EIO);
    g_fail_recv = false;

    reset_env(&client, &lock, &opened);
    assert(moveAF(1024) == -EINVAL);
    assert(moveAF(600) == 0);
    assert(opened == 2);
    assert(g_u4CurrPosition == 600);
    assert(g_usleep_calls == 3);
    assert(g_tx_count == 6);
    assert(g_tx[0].len == 2 && g_tx[0].data[0] == 0x02 && g_tx[0].data[1] == 0x01);
    assert(g_tx[1].len == 2 && g_tx[1].data[0] == 0x02 && g_tx[1].data[1] == 0x00);
    assert(g_tx[2].len == 2 && g_tx[2].data[0] == 0x02 && g_tx[2].data[1] == 0x02);
    assert(g_tx[3].len == 2 && g_tx[3].data[0] == 0x06 && g_tx[3].data[1] == 0x40);
    assert(g_tx[4].len == 2 && g_tx[4].data[0] == 0x07 && g_tx[4].data[1] == 0x60);
    assert(g_tx[5].len == 3 && g_tx[5].data[0] == 0x03 && g_tx[5].data[1] == 0x02 && g_tx[5].data[2] == 0x58);

    client.addr = 0x19;
    assert(s4AF_WriteReg(300) == 0);
    assert(client.addr == 0x19);
    client.addr = 0x0c;

    g_tx_count = 0;
    g_msleep_calls = 0;
    assert(DW9800WAF_Release(NULL, NULL) == 0);
    assert(opened == 0 && g_u4CurrPosition == 0);
    assert(g_msleep_calls == 5);
    assert(g_tx_count == 6);
    u16 expected[5] = {472, 344, 216, 88, 0};
    for (int i = 0; i < 5; i++) {
        assert(g_tx[i].len == 3 && g_tx[i].data[0] == 0x03);
        u16 got = (u16)((g_tx[i].data[1] << 8) | g_tx[i].data[2]);
        assert(got == expected[i]);
    }
    assert(g_tx[5].len == 2 && g_tx[5].data[0] == 0x02 && g_tx[5].data[1] == 0x01);

    puts("PASS dw9800waf host harness");
    return 0;
}

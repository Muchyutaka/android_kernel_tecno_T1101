/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#define __iomem
#define ESHUTDOWN 108
#define EINVAL 22
#define EBUSY 16
#define EAGAIN 11
#define ECONNRESET 104
#define USB_SPEED_UNKNOWN 0
#define USB_SPEED_HIGH 3
#define MUSB_POWER 0x01
#define MUSB_POWER_SOFTCONN 0x40
#define MUSB_POWER_ENSUSPEND 0x01
#define MUSB_FRAME 0x0c
#define TXQ 0
#define RXQ 1
#define MAX_QMU_EP 8
#define DQMU_QUE_ACTIVE 0x8000
#define DQMU_QUE_STOP 0x02
#define MGC_O_QMU_TQCSR(n) (0x100 + (n) * 4)
#define MGC_O_QMU_RQCSR(n) (0x200 + (n) * 4)
#define IS_ENABLED(x) 1
#define CONFIG_MTK_MUSB_QMU_SUPPORT 1
#define CONFIG_USB_G_ANDROID 1
#define USB_EVENT_NONE 0
#define USB_EVENT_ID 1
#define DBG(lvl, fmt, ...) do {} while (0)
#define DBG_LIMIT(lvl, fmt, ...) do {} while (0)
#define WARNING(fmt, ...) do {} while (0)
#define ERR(fmt, ...) do {} while (0)
#define QMU_INFO(fmt, ...) do {} while (0)
#define QMU_ERR(fmt, ...) do {} while (0)

enum usb_otg_state {
	OTG_STATE_UNDEFINED = 0,
	OTG_STATE_B_IDLE,
	OTG_STATE_B_PERIPHERAL,
	OTG_STATE_A_HOST,
};

struct list_head {
	struct list_head *next, *prev;
};

static inline void INIT_LIST_HEAD(struct list_head *list)
{
	list->next = list;
	list->prev = list;
}

static inline int list_empty(const struct list_head *head)
{
	return head->next == head;
}

static inline void list_add_tail(struct list_head *n, struct list_head *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}

static inline void list_del(struct list_head *entry)
{
	entry->next->prev = entry->prev;
	entry->prev->next = entry->next;
	entry->next = entry->prev = NULL;
}

#define container_of(ptr, type, member) \
	((type *)((char *)(ptr) - __builtin_offsetof(type, member)))
#define list_first_entry(ptr, type, member) \
	container_of((ptr)->next, type, member)

struct usb_request {
	int status;
};

struct musb_request {
	struct usb_request request;
	struct list_head list;
};

struct usb_ep {
	const char *name;
	const void *desc;
};

struct musb_hw_ep;
struct musb;

struct musb_ep {
	struct usb_ep end_point;
	struct musb *musb;
	struct musb_hw_ep *hw_ep;
	struct list_head req_list;
	const void *desc;
	const char *name;
	u8 current_epnum;
	u8 is_in;
	u8 busy;
	u8 wedged;
};

struct musb_hw_ep {
	struct musb_ep ep_in;
	struct musb_ep ep_out;
	u8 epnum;
	bool is_shared_fifo;
	u16 max_packet_sz_tx;
	u16 max_packet_sz_rx;
	void __iomem *regs;
};

struct usb_gadget {
	int speed;
};

struct usb_gadget_driver {
	const char *function;
	int max_speed;
};

struct usb_otg {
	enum usb_otg_state state;
	struct usb_gadget *gadget;
	int (*set_vbus)(struct usb_otg *, bool);
};

struct usb_phy {
	struct usb_otg *otg;
	int last_event;
};

struct musb {
	int lock;
	bool is_host;
	bool power;
	unsigned int is_active;
	bool is_ready;
	bool is_gadget_ready;
	u8 softconnect;
	int nIrq;
	void *controller;
	void __iomem *mregs;
	int nr_endpoints;
	struct musb_hw_ep endpoints[4];
	struct usb_gadget g;
	struct usb_gadget_driver *gadget_driver;
	struct usb_phy *xceiv;
};

#define is_host_active(m) ((m)->is_host)
#define gadget_to_musb(gptr) container_of(gptr, struct musb, g)

static struct musb *mtk_musb;
static void __iomem *qmu_base = (void *)0x1000;
static int musb_force_on;
static int g_mmio_reads;
static int g_mmio_writes;
static int g_ep_selects;
static int g_flush_qmu;
static int g_musb_stops;
static int g_hnp_stops;
static int g_vbus_draws;
static int g_try_idles;
static int g_sync_irqs;
static int g_unprepare_clks;
static int g_reconnects;
static int g_givebacks;
static u8 g_power_reg;
static bool g_flip_to_host_on_giveback;
static bool g_power_off_on_giveback;
static bool g_unclocked_mmio_hit;
static int g_spin_held;

static void spin_lock_irqsave_fn(int *l, unsigned long *f)
{
	(void)l;
	*f = 0;
	assert(!g_spin_held);
	g_spin_held = 1;
}

static void spin_unlock_irqrestore_fn(int *l, unsigned long f)
{
	(void)l;
	(void)f;
	assert(g_spin_held);
	g_spin_held = 0;
}

#define spin_lock_irqsave(l, f) spin_lock_irqsave_fn((l), &(f))
#define spin_unlock_irqrestore(l, f) spin_unlock_irqrestore_fn((l), (f))

static void pm_runtime_get_sync(void *dev) { (void)dev; }
static void pm_runtime_put(void *dev) { (void)dev; }
static void musb_gadget_set_ready(struct usb_gadget *g) { gadget_to_musb(g)->is_gadget_ready = true; }
static void mt_usb_connect(void) { g_reconnects++; }
static void mt_usb_reconnect(void) { g_reconnects++; }
static void otg_set_vbus(struct usb_otg *otg, int on) { (void)otg; (void)on; }

static void check_clock(struct musb *m)
{
	if (!m || !m->power)
		g_unclocked_mmio_hit = true;
}

static u8 musb_readb(void __iomem *base, unsigned off)
{
	(void)base;
	(void)off;
	check_clock(mtk_musb);
	g_mmio_reads++;
	return g_power_reg;
}

static void musb_writeb(void __iomem *base, unsigned off, u8 v)
{
	(void)base;
	(void)off;
	check_clock(mtk_musb);
	g_mmio_writes++;
	g_power_reg = v;
}

static u16 musb_readw(void __iomem *base, unsigned off)
{
	(void)base;
	(void)off;
	check_clock(mtk_musb);
	g_mmio_reads++;
	return 0x1234;
}

static void musb_ep_select(void __iomem *base, u8 ep)
{
	(void)base;
	(void)ep;
	check_clock(mtk_musb);
	g_ep_selects++;
}

static void musb_flush_qmu(u32 ep, u8 is_rx)
{
	(void)ep;
	(void)is_rx;
	check_clock(mtk_musb);
	g_flush_qmu++;
}

static void musb_stop(struct musb *m)
{
	assert(g_spin_held);
	g_musb_stops++;
	m->power = false;
}

static void musb_hnp_stop(struct musb *m)
{
	check_clock(m);
	g_hnp_stops++;
}

static int musb_gadget_vbus_draw(struct usb_gadget *g, unsigned mA)
{
	(void)g;
	(void)mA;
	g_vbus_draws++;
	return 0;
}

static void musb_platform_try_idle(struct musb *m, unsigned long t)
{
	(void)m;
	(void)t;
	g_try_idles++;
}

static void synchronize_irq(int irq)
{
	(void)irq;
	assert(!g_spin_held);
	g_sync_irqs++;
}

static void musb_platform_unprepare_clk(struct musb *m)
{
	(void)m;
	assert(!g_spin_held);
	g_unprepare_clks++;
}

static int otg_set_peripheral(struct usb_otg *otg, struct usb_gadget *g)
{
	otg->gadget = g;
	if (g && otg->state != OTG_STATE_B_PERIPHERAL)
		otg->state = OTG_STATE_B_IDLE;
	return 0;
}

static void musb_g_giveback(struct musb_ep *ep, struct usb_request *req, int status)
{
	struct musb_request *r = container_of(req, struct musb_request, request);
	assert(g_spin_held);
	list_del(&r->list);
	req->status = status;
	g_spin_held = 0;
	if (g_flip_to_host_on_giveback) {
		ep->musb->is_host = true;
		ep->musb->is_active = 1;
		ep->musb->xceiv->otg->state = OTG_STATE_A_HOST;
	}
	if (g_power_off_on_giveback)
		ep->musb->power = false;
	g_givebacks++;
	g_spin_held = 1;
}

static u16 MGC_ReadQMU16(void __iomem *base, unsigned off)
{
	(void)base;
	(void)off;
	if (!mtk_musb || !mtk_musb->power)
		return (u16)(-EINVAL);
	return DQMU_QUE_ACTIVE;
}

static void MGC_WriteQMU32(void __iomem *base, unsigned off, u32 val)
{
	(void)base;
	(void)off;
	(void)val;
	check_clock(mtk_musb);
	g_mmio_writes++;
}

#define readl_poll_timeout_atomic(addr, val, cond, sleep_us, timeout_us) \
	({ (void)(addr); check_clock(mtk_musb); (val) = 0; 0; })

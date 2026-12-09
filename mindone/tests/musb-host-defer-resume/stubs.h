/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define BIT(n) (1U << (n))
#define IS_ENABLED(x) 0
#define __iomem
#define container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#define READ_ONCE(x) (*(volatile typeof(x) *)&(x))
#define WRITE_ONCE(x, val) do { *(volatile typeof(x) *)&(x) = (val); } while (0)
#define USB_PORT_STAT_CONNECTION 0x0001
#define USB_PORT_STAT_SUSPEND 0x0004
#define MUSB_PORT_STAT_RESUME (1U << 31)
#define MUSB_DEVCTL 0x60
#define MUSB_DEVCTL_HM 0x04
#define MUSB_DEVCTL_VBUS 0x18
#define MUSB_POWER 0x01
#define MUSB_POWER_SUSPENDM 0x01
#define MUSB_POWER_RESUME 0x04
#define MUSB_OPSTATE 0x68
#define MUSB_OPSTATE_HOST_WAIT_DEV 0x01
#define MUSB_INTRUSB 0x0a
#define MUSB_INTR_RESUME 0x02
#define MUSB_INTR_RESET 0x04
#define MUSB_INTR_CONNECT 0x10
#define MUSB_INTR_DISCONNECT 0x20
#define MUSB_INTR_SESSREQ 0x40
#define MUSB_INTR_VBUSERROR 0x80
#define HCD_FLAG_WAKEUP_PENDING 4
#define USB_QUIRK_DISCONNECT_SUSPEND BIT(13)
#define USB_DPIDLE_SUSPEND 1
#define USB_DPIDLE_RESUME 2
#define BUS_NOTIFY_ADD_DEVICE 1
#define BUS_NOTIFY_REMOVED_DEVICE 2
#define NOTIFY_DONE 0

enum usb_otg_state {
	OTG_STATE_UNDEFINED = 0,
	OTG_STATE_A_HOST,
	OTG_STATE_A_SUSPEND,
};

enum usb_device_state {
	USB_STATE_NOTATTACHED = 0,
	USB_STATE_CONFIGURED,
	USB_STATE_SUSPENDED,
};

typedef struct { int v; } atomic_t;
static inline int atomic_read(const atomic_t *a) { return a->v; }

struct bus_type { const char *name; };
struct device;

struct dev_pm_ops {
	int (*prepare)(struct device *dev);
	void (*complete)(struct device *dev);
	int (*suspend)(struct device *dev);
	int (*resume)(struct device *dev);
	int (*freeze)(struct device *dev);
	int (*thaw)(struct device *dev);
	int (*poweroff)(struct device *dev);
	int (*restore)(struct device *dev);
	int (*runtime_suspend)(struct device *dev);
	int (*runtime_resume)(struct device *dev);
	int (*runtime_idle)(struct device *dev);
};

struct dev_pm_domain {
	struct dev_pm_ops ops;
};

struct device_type {
	const struct dev_pm_ops *pm;
};

struct dev_pm_info {
	bool rpm_suspended;
	bool runtime_auto;
	int disable_depth;
	atomic_t usage_count;
	atomic_t child_count;
};

struct device {
	const struct bus_type *bus;
	const struct device_type *type;
	struct dev_pm_domain *pm_domain;
	struct dev_pm_info power;
	bool registered;
	bool bound;
	int lock_depth;
	void *drvdata;
};

struct notifier_block {
	int (*notifier_call)(struct notifier_block *nb, unsigned long action, void *data);
};

struct usb_interface_descriptor { int bNumInterfaces; };
struct usb_interface {
	struct device dev;
	bool needs_binding;
};
struct usb_host_config {
	struct usb_interface_descriptor desc;
	struct usb_interface *interface[4];
};

struct usb_bus {
	struct usb_device *root_hub;
};

struct usb_device {
	struct device dev;
	struct usb_bus *bus;
	struct usb_device *parent;
	enum usb_device_state state;
	bool reset_resume;
	bool do_remote_wakeup;
	bool port_is_suspended;
	int maxchild;
	u32 quirks;
	struct usb_host_config *actconfig;
	struct usb_device *children[2];
};

struct usb_otg { enum usb_otg_state state; };
struct usb_phy { struct usb_otg *otg; };
struct device_node { int dummy; };

struct usb_hcd {
	struct usb_bus self;
	unsigned long flags;
	struct musb *musb;
};

struct musb {
	void __iomem *mregs;
	void __iomem *spm_base;
	int spm_irq;
	int nIrq;
	struct usb_phy *xceiv;
	u32 port1_status;
	bool host_suspend;
	bool host_active;
	int lock;
	struct notifier_block usb_bus_nb;
	const struct bus_type *usb_bus;
	const struct device_type *usb_dev_type;
	bool usb_bus_nb_registered;
	bool defer_usb_resume;
	bool usb_resume_deferred;
	bool pm_host_suspended;
	unsigned long defer_resume_count;
	unsigned long full_resume_count;
	struct usb_hcd *hcd;
};

static bool host_defer_resume = true;
static unsigned long host_defer_resume_count;
static unsigned long host_full_resume_count;
static bool mtk_usb_power;

static u8 mmio_regs[0x100];
static u32 spm_regs[0x800 / 4];
static unsigned int fake_wake_irq;
static int wakeup_event_calls;
static struct device *last_wakeup_dev;
static int bus_reg_calls;
static int bus_unreg_calls;
static int usb_type_suspend_calls;
static int usb_type_resume_calls;
static int usb_type_complete_calls;
static int rpm_set_suspended_calls;
static int clk_prepare_calls;
static int clk_unprepare_calls;
static int clk_enable_calls;
static int clk_disable_calls;

#define DBG(level, fmt, ...) do { (void)(level); } while (0)
#define WARNING(fmt, ...) do {} while (0)
#define ERR(fmt, ...) do {} while (0)
#define spin_lock_irqsave(l, f) do { (void)(l); (f) = 0; } while (0)
#define spin_unlock_irqrestore(l, f) do { (void)(l); (void)(f); } while (0)
#define test_bit(nr, addr) (((*(addr)) & (1UL << (nr))) != 0)
#define usb_hub_for_each_child(hdev, port1, child) \
	for ((port1) = 1; (port1) <= 2; (port1)++) \
		if (((child) = (hdev)->children[(port1) - 1]) != NULL)

static struct musb *dev_to_musb(struct device *dev) { return (struct musb *)dev->drvdata; }
static struct usb_device *to_usb_device(struct device *dev) { return container_of(dev, struct usb_device, dev); }
static struct usb_hcd *bus_to_hcd(struct usb_bus *bus) { return container_of(bus, struct usb_hcd, self); }
static struct musb *hcd_to_musb(struct usb_hcd *hcd) { return hcd->musb; }
static struct usb_hcd *musb_to_hcd(struct musb *musb) { return musb->hcd; }
static bool is_host_active(struct musb *musb) { return musb->host_active; }
static u8 musb_readb(void __iomem *base, unsigned offset) { return ((u8 *)base)[offset]; }
static u32 readl(void __iomem *addr) { return *(u32 *)addr; }
static unsigned int pm_wakeup_irq(void) { return fake_wake_irq; }
static void pm_wakeup_dev_event(struct device *dev, unsigned int msec, bool hard) { (void)msec; (void)hard; last_wakeup_dev = dev; wakeup_event_calls++; }
static bool pm_runtime_status_suspended(struct device *dev) { return dev->power.rpm_suspended; }
static void pm_runtime_disable(struct device *dev) { dev->power.disable_depth++; }
static void pm_runtime_enable(struct device *dev) { assert(dev->power.disable_depth > 0); dev->power.disable_depth--; }
static int pm_runtime_set_suspended(struct device *dev) { assert(dev->power.disable_depth > 0); dev->power.rpm_suspended = true; rpm_set_suspended_calls++; return 0; }
static bool device_is_registered(struct device *dev) { return dev->registered; }
static bool device_is_bound(struct device *dev) { return dev->bound; }
static void device_lock(struct device *dev) { dev->lock_depth++; }
static void device_unlock(struct device *dev) { assert(dev->lock_depth > 0); dev->lock_depth--; }
static void dev_pm_domain_set(struct device *dev, struct dev_pm_domain *pd) { dev->pm_domain = pd; }
static int bus_register_notifier(const struct bus_type *bus, struct notifier_block *nb) { (void)bus; (void)nb; bus_reg_calls++; return 0; }
static int bus_unregister_notifier(const struct bus_type *bus, struct notifier_block *nb) { (void)bus; (void)nb; bus_unreg_calls++; return 0; }
static struct device_node *of_find_compatible_node(struct device_node *from, const char *type, const char *compat) { (void)from; (void)type; (void)compat; return NULL; }
static void __iomem *of_iomap(struct device_node *np, int index) { (void)np; (void)index; return NULL; }
static int of_irq_get(struct device_node *np, int index) { (void)np; (void)index; return -1; }
static void of_node_put(struct device_node *np) { (void)np; }
static void iounmap(void __iomem *addr) { (void)addr; }
static void usb_hal_dpidle_request(int mode) { (void)mode; }
static void musb_platform_enable_wakeup(struct musb *m) { (void)m; }
static void musb_platform_disable_wakeup(struct musb *m) { (void)m; }
static void musb_platform_prepare_clk(struct musb *m) { (void)m; clk_prepare_calls++; }
static void musb_platform_unprepare_clk(struct musb *m) { (void)m; clk_unprepare_calls++; }
static void musb_platform_enable_clk(struct musb *m) { (void)m; clk_enable_calls++; }
static void musb_platform_disable_clk(struct musb *m) { (void)m; clk_disable_calls++; }
static void musb_save_context(struct musb *m) { (void)m; }
static void musb_restore_context(struct musb *m) { (void)m; }
static void usb_phy_context_save(void) {}
static void usb_phy_context_restore(void) {}
static void mt_usb_clock_prepare(void) {}
static void mt_usb_clock_unprepare(void) {}
static bool usb_pre_clock(bool enable) { (void)enable; return 0; }

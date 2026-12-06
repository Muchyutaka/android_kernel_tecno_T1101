/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
static int fake_usb_suspend(struct device *dev)
{
	struct usb_device *udev = to_usb_device(dev);

	usb_type_suspend_calls++;
	udev->state = USB_STATE_SUSPENDED;
	if (udev->parent)
		udev->port_is_suspended = true;
	return 0;
}

static int fake_usb_resume(struct device *dev)
{
	struct usb_device *udev = to_usb_device(dev);

	usb_type_resume_calls++;
	udev->state = USB_STATE_CONFIGURED;
	dev->power.rpm_suspended = false;
	return 0;
}

static void fake_usb_complete(struct device *dev)
{
	(void)dev;
	usb_type_complete_calls++;
}

static const struct dev_pm_ops fake_usb_type_pm = {
	.suspend = fake_usb_suspend,
	.resume = fake_usb_resume,
	.complete = fake_usb_complete,
};

static const struct device_type fake_usb_dev_type = { .pm = &fake_usb_type_pm };
static const struct device_type fake_usb_intf_type = { .pm = NULL };
static const struct bus_type fake_usb_bus = { .name = "usb" };

struct fixture {
	struct musb musb;
	struct device musb_dev;
	struct usb_hcd hcd;
	struct usb_otg otg;
	struct usb_phy phy;
	struct usb_device rhdev;
	struct usb_host_config rh_cfg;
	struct usb_interface rh_intf;
	struct usb_device child;
	struct usb_host_config child_cfg;
	struct usb_interface child_intf;
};

static void reset_fixture(struct fixture *f)
{
	memset(f, 0, sizeof(*f));
	memset(mmio_regs, 0, sizeof(mmio_regs));
	memset(spm_regs, 0, sizeof(spm_regs));
	host_defer_resume = true;
	host_defer_resume_count = 0;
	host_full_resume_count = 0;
	fake_wake_irq = 340;
	wakeup_event_calls = 0;
	last_wakeup_dev = NULL;
	bus_reg_calls = 0;
	bus_unreg_calls = 0;
	usb_type_suspend_calls = 0;
	usb_type_resume_calls = 0;
	usb_type_complete_calls = 0;
	rpm_set_suspended_calls = 0;
	clk_prepare_calls = 0;
	clk_unprepare_calls = 0;
	clk_enable_calls = 0;
	clk_disable_calls = 0;

	f->phy.otg = &f->otg;
	f->otg.state = OTG_STATE_A_SUSPEND;
	f->hcd.musb = &f->musb;
	f->hcd.self.root_hub = &f->rhdev;

	f->musb.mregs = mmio_regs;
	f->musb.spm_base = spm_regs;
	f->musb.spm_irq = 197;
	f->musb.nIrq = 148;
	f->musb.xceiv = &f->phy;
	f->musb.hcd = &f->hcd;
	f->musb.host_suspend = true;
	f->musb.host_active = true;
	f->musb.port1_status = USB_PORT_STAT_CONNECTION | USB_PORT_STAT_SUSPEND;
	f->musb_dev.drvdata = &f->musb;

	mmio_regs[MUSB_DEVCTL] = MUSB_DEVCTL_HM | MUSB_DEVCTL_VBUS;
	mmio_regs[MUSB_POWER] = MUSB_POWER_SUSPENDM;
	mmio_regs[MUSB_OPSTATE] = 0x05;
	mmio_regs[MUSB_INTRUSB] = 0;

	f->rhdev.dev.bus = &fake_usb_bus;
	f->rhdev.dev.type = &fake_usb_dev_type;
	f->rhdev.dev.registered = true;
	f->rhdev.dev.power.rpm_suspended = true;
	f->rhdev.dev.power.runtime_auto = true;
	f->rhdev.dev.power.usage_count.v = 1;
	f->rhdev.dev.power.disable_depth = 1;
	f->rhdev.bus = &f->hcd.self;
	f->rhdev.state = USB_STATE_SUSPENDED;
	f->rhdev.do_remote_wakeup = true;
	f->rhdev.actconfig = &f->rh_cfg;
	f->rh_cfg.desc.bNumInterfaces = 1;
	f->rh_cfg.interface[0] = &f->rh_intf;
	f->rh_intf.dev.registered = true;
	f->rh_intf.dev.power.rpm_suspended = true;
	f->rh_intf.dev.power.usage_count.v = 1;
	f->rhdev.children[0] = &f->child;

	f->child.dev.bus = &fake_usb_bus;
	f->child.dev.type = &fake_usb_dev_type;
	f->child.dev.registered = true;
	f->child.dev.power.rpm_suspended = false;
	f->child.dev.power.runtime_auto = false;
	f->child.dev.power.usage_count.v = 2;
	f->child.dev.power.disable_depth = 1;
	f->child.bus = &f->hcd.self;
	f->child.parent = &f->rhdev;
	f->child.state = USB_STATE_CONFIGURED;
	f->child.do_remote_wakeup = true;
	f->child.actconfig = &f->child_cfg;
	f->child_cfg.desc.bNumInterfaces = 1;
	f->child_cfg.interface[0] = &f->child_intf;
	f->child_intf.dev.registered = true;
	f->child_intf.dev.power.rpm_suspended = true;
	f->child_intf.dev.power.usage_count.v = 1;
}

static void run_cycle(struct fixture *f)
{
	assert(musb_usb_pm_suspend(&f->child.dev) == 0);
	assert(musb_usb_pm_suspend(&f->rhdev.dev) == 0);
	assert(musb_suspend_noirq(&f->musb_dev) == 0);
	assert(musb_resume_noirq(&f->musb_dev) == 0);
	assert(musb_usb_pm_resume(&f->rhdev.dev) == 0);
	assert(musb_usb_pm_resume(&f->child.dev) == 0);
	musb_usb_pm_complete(&f->child.dev);
	musb_usb_pm_complete(&f->rhdev.dev);
}

int main(int argc, char **argv)
{
	struct fixture f;

	assert(argc == 2);
	if (!strcmp(argv[1], "defer-wlan-wakeup")) {
		reset_fixture(&f);
		run_cycle(&f);
		assert(rpm_set_suspended_calls == 1);
		assert(usb_type_suspend_calls == 2);
		assert(usb_type_resume_calls == 0);
		assert(usb_type_complete_calls == 2);
		assert(f.musb.defer_resume_count == 1);
		assert(host_defer_resume_count == 1);
		assert(f.musb.full_resume_count == 0);
		assert(f.child.state == USB_STATE_SUSPENDED);
		assert(f.rhdev.state == USB_STATE_SUSPENDED);
		assert(!f.musb.defer_usb_resume);
		assert(!f.musb.usb_resume_deferred);
	} else if (!strcmp(argv[1], "usb-spm-wake-full-resume")) {
		reset_fixture(&f);
		fake_wake_irq = 197;
		spm_regs[MT6789_SPM_BK_WAKE_EVENT / 4] = BIT(14);
		run_cycle(&f);
		assert(wakeup_event_calls == 1 && last_wakeup_dev == &f.rhdev.dev);
		assert(usb_type_resume_calls == 2);
		assert(f.musb.defer_resume_count == 0);
		assert(f.musb.full_resume_count == 1);
		assert(f.child.state == USB_STATE_CONFIGURED);

		reset_fixture(&f);
		fake_wake_irq = 340;
		spm_regs[MT6789_SPM_WAKEUP_STA / 4] = BIT(15);
		run_cycle(&f);
		assert(wakeup_event_calls == 0);
		assert(usb_type_resume_calls == 2);
		assert(f.musb.defer_resume_count == 0);
		assert(f.musb.full_resume_count == 1);
	} else if (!strcmp(argv[1], "fail-open-missing-spm-or-irq")) {
		reset_fixture(&f);
		f.musb.spm_base = NULL;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		fake_wake_irq = 0;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		fake_wake_irq = 197;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		fake_wake_irq = 148;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);
	} else if (!strcmp(argv[1], "fail-open-hw-and-usb-state")) {
		reset_fixture(&f);
		mmio_regs[MUSB_INTRUSB] = MUSB_INTR_RESUME;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		mmio_regs[MUSB_INTRUSB] = MUSB_INTR_DISCONNECT;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		f.hcd.flags = 1UL << HCD_FLAG_WAKEUP_PENDING;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		mmio_regs[MUSB_OPSTATE] = MUSB_OPSTATE_HOST_WAIT_DEV;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		f.child.do_remote_wakeup = false;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		f.child_intf.dev.power.usage_count.v = 2;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		f.child.dev.power.usage_count.v = 3;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		f.child.maxchild = 4;
		run_cycle(&f);
		assert(usb_type_resume_calls == 2 && f.musb.defer_resume_count == 0);

		reset_fixture(&f);
		assert(musb_usb_pm_suspend(&f.child.dev) == 0);
		assert(musb_usb_pm_suspend(&f.rhdev.dev) == 0);
		assert(musb_suspend_noirq(&f.musb_dev) == 0);
		assert(musb_resume_noirq(&f.musb_dev) == 0);
		assert(musb_usb_pm_resume(&f.rhdev.dev) == 0);
		f.child.state = USB_STATE_CONFIGURED;
		f.child.dev.power.rpm_suspended = false;
		assert(musb_usb_pm_resume(&f.child.dev) == 0);
		assert(usb_type_resume_calls == 0);
		musb_usb_pm_complete(&f.child.dev);
		musb_usb_pm_complete(&f.rhdev.dev);
	} else if (!strcmp(argv[1], "fail-open-module-param-off")) {
		reset_fixture(&f);
		host_defer_resume = false;
		assert(musb_usb_pm_suspend(&f.child.dev) == 0);
		assert(musb_usb_pm_suspend(&f.rhdev.dev) == 0);
		assert(musb_suspend_noirq(&f.musb_dev) == 0);
		assert(musb_resume_noirq(&f.musb_dev) == 0);
		assert(!f.musb.defer_usb_resume);
		assert(musb_usb_pm_resume(&f.rhdev.dev) == 0);
		assert(musb_usb_pm_resume(&f.child.dev) == 0);
		musb_usb_pm_complete(&f.child.dev);
		musb_usb_pm_complete(&f.rhdev.dev);
		assert(rpm_set_suspended_calls == 0);
		assert(usb_type_resume_calls == 2);
		assert(f.musb.defer_resume_count == 0);
		assert(f.musb.full_resume_count == 1);
	} else if (!strcmp(argv[1], "bus-notify-scope")) {
		struct usb_bus foreign_bus = { 0 };
		struct usb_device foreign_dev = { 0 };
		struct device intf_dev = { 0 };

		reset_fixture(&f);
		f.rhdev.dev.registered = true;
		musb_usb_pm_register(&f.musb, &f.rhdev);
		assert(bus_reg_calls == 1 && f.musb.usb_bus_nb_registered);
		assert(f.rhdev.dev.pm_domain == &musb_usb_pm_domain);

		musb_usb_bus_notify(&f.musb.usb_bus_nb, BUS_NOTIFY_ADD_DEVICE, &f.child.dev);
		assert(f.child.dev.pm_domain == &musb_usb_pm_domain);

		foreign_dev.dev.type = &fake_usb_dev_type;
		foreign_dev.bus = &foreign_bus;
		musb_usb_bus_notify(&f.musb.usb_bus_nb, BUS_NOTIFY_ADD_DEVICE, &foreign_dev.dev);
		assert(foreign_dev.dev.pm_domain == NULL);

		intf_dev.type = &fake_usb_intf_type;
		musb_usb_bus_notify(&f.musb.usb_bus_nb, BUS_NOTIFY_ADD_DEVICE, &intf_dev);
		assert(intf_dev.pm_domain == NULL);

		musb_usb_bus_notify(&f.musb.usb_bus_nb, BUS_NOTIFY_REMOVED_DEVICE, &f.child.dev);
		assert(f.child.dev.pm_domain == NULL);

		musb_usb_pm_unregister(&f.musb);
		assert(bus_unreg_calls == 1 && !f.musb.usb_bus_nb_registered);
		assert(f.rhdev.dev.pm_domain == NULL && f.rhdev.dev.lock_depth == 0);
		assert(f.child.dev.pm_domain == NULL && f.child.dev.lock_depth == 0);
	} else if (!strcmp(argv[1], "asymmetric-role-flip-noirq")) {
		reset_fixture(&f);
		f.musb.host_suspend = true;
		f.musb.host_active = true;
		assert(musb_suspend_noirq(&f.musb_dev) == 0);
		assert(f.musb.pm_host_suspended);
		assert(clk_unprepare_calls == 1 && clk_disable_calls == 1);
		f.musb.host_active = false;
		assert(musb_resume_noirq(&f.musb_dev) == 0);
		assert(!f.musb.pm_host_suspended);
		assert(clk_prepare_calls == 1 && clk_enable_calls == 1);
		assert(clk_prepare_calls == clk_unprepare_calls);

		reset_fixture(&f);
		f.musb.host_suspend = true;
		f.musb.host_active = false;
		assert(musb_suspend_noirq(&f.musb_dev) == 0);
		assert(!f.musb.pm_host_suspended);
		assert(clk_prepare_calls == 1 && clk_unprepare_calls == 1);
		f.musb.host_active = true;
		assert(musb_resume_noirq(&f.musb_dev) == 0);
		assert(clk_prepare_calls == clk_unprepare_calls);
		assert(clk_enable_calls == clk_disable_calls);
	} else {
		fprintf(stderr, "unknown case: %s\n", argv[1]);
		return 2;
	}
	printf("PASS %s\n", argv[1]);
	return 0;
}

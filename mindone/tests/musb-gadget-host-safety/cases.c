/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */

static void reset_counters(void)
{
	g_mmio_reads = g_mmio_writes = g_ep_selects = g_flush_qmu = 0;
	g_musb_stops = g_hnp_stops = g_vbus_draws = g_try_idles = 0;
	g_sync_irqs = g_unprepare_clks = g_reconnects = g_givebacks = 0;
	g_power_reg = MUSB_POWER_ENSUSPEND;
	g_flip_to_host_on_giveback = false;
	g_power_off_on_giveback = false;
	g_unclocked_mmio_hit = false;
	g_spin_held = 0;
}

static void init_musb(struct musb *m, struct usb_phy *phy, struct usb_otg *otg)
{
	memset(m, 0, sizeof(*m));
	memset(phy, 0, sizeof(*phy));
	memset(otg, 0, sizeof(*otg));
	phy->otg = otg;
	m->xceiv = phy;
	m->mregs = (void *)0x2000;
	m->nr_endpoints = 2;
	for (int i = 0; i < 2; i++) {
		m->endpoints[i].epnum = i;
		m->endpoints[i].max_packet_sz_tx = 512;
		m->endpoints[i].max_packet_sz_rx = 512;
		m->endpoints[i].ep_in.musb = m;
		m->endpoints[i].ep_in.hw_ep = &m->endpoints[i];
		m->endpoints[i].ep_in.current_epnum = i;
		m->endpoints[i].ep_in.is_in = 1;
		INIT_LIST_HEAD(&m->endpoints[i].ep_in.req_list);
		m->endpoints[i].ep_out.musb = m;
		m->endpoints[i].ep_out.hw_ep = &m->endpoints[i];
		m->endpoints[i].ep_out.current_epnum = i;
		m->endpoints[i].ep_out.is_in = 0;
		INIT_LIST_HEAD(&m->endpoints[i].ep_out.req_list);
	}
	mtk_musb = m;
}

int main(void)
{
	struct musb m;
	struct usb_phy phy;
	struct usb_otg otg;
	struct usb_gadget_driver drv = { .function = "adb", .max_speed = USB_SPEED_HIGH };
	struct musb_request req;

	reset_counters();
	init_musb(&m, &phy, &otg);
	m.is_host = true;
	m.power = true;
	m.is_active = 1;
	m.is_ready = true;
	m.softconnect = 1;
	m.gadget_driver = &drv;
	otg.state = OTG_STATE_A_HOST;
	otg.gadget = &m.g;
	list_add_tail(&req.list, &m.endpoints[1].ep_in.req_list);

	assert(musb_gadget_pullup(&m.g, 0) == 0);
	assert(m.softconnect == 0);
	assert(musb_gadget_stop(&m.g) == 0);
	assert(m.is_host == true);
	assert(m.power == true);
	assert(m.is_active == 1);
	assert(otg.state == OTG_STATE_A_HOST);
	assert(m.gadget_driver == NULL);
	assert(otg.gadget == NULL);
	assert(g_musb_stops == 0);
	assert(g_mmio_reads == 0 && g_mmio_writes == 0);
	assert(g_ep_selects == 0 && g_flush_qmu == 0);
	assert(g_hnp_stops == 0 && g_vbus_draws == 0 && g_try_idles == 0);
	assert(g_unprepare_clks == 0);
	assert(g_givebacks == 1 && req.request.status == -ESHUTDOWN);

	assert(musb_gadget_start(&m.g, &drv) == 0);
	assert(m.is_active == 1 && otg.state == OTG_STATE_A_HOST);
	assert(m.gadget_driver == &drv);
	assert(musb_gadget_pullup(&m.g, 1) == 0);
	assert(m.softconnect == 1);
	assert(g_mmio_reads == 0 && g_mmio_writes == 0 && g_reconnects == 0);
	assert(musb_gadget_get_frame(&m.g) == -ESHUTDOWN);

	reset_counters();
	init_musb(&m, &phy, &otg);
	m.is_host = false;
	m.power = true;
	m.is_active = 1;
	m.is_ready = true;
	m.softconnect = 1;
	m.g.speed = USB_SPEED_HIGH;
	m.gadget_driver = &drv;
	otg.state = OTG_STATE_B_PERIPHERAL;
	otg.gadget = &m.g;
	list_add_tail(&req.list, &m.endpoints[1].ep_in.req_list);

	assert(musb_gadget_stop(&m.g) == 0);
	assert(g_musb_stops == 1);
	assert(g_unclocked_mmio_hit == false);
	assert(g_ep_selects > 0 && g_flush_qmu > 0);
	assert(g_sync_irqs == 1 && g_unprepare_clks == 1);
	assert(m.power == false && m.is_active == 0 && m.is_ready == false);
	assert(otg.state == OTG_STATE_UNDEFINED);
	assert(g_givebacks == 1);

	assert(musb_gadget_start(&m.g, &drv) == 0);
	assert(musb_gadget_pullup(&m.g, 1) == 0);
	assert(m.softconnect == 1 && m.is_ready == true && g_reconnects == 1);

	reset_counters();
	init_musb(&m, &phy, &otg);
	m.is_host = false;
	m.power = false;
	m.softconnect = 1;
	m.gadget_driver = &drv;
	list_add_tail(&req.list, &m.endpoints[1].ep_in.req_list);

	assert(musb_gadget_stop(&m.g) == 0);
	assert(g_unclocked_mmio_hit == false);
	assert(g_mmio_reads == 0 && g_mmio_writes == 0 && g_ep_selects == 0 && g_flush_qmu == 0);
	assert(g_musb_stops == 0 && g_unprepare_clks == 0);
	assert(g_givebacks == 1);
	mtk_qmu_stop(1, 0);
	mtk_qmu_stop(1, 1);
	assert(g_unclocked_mmio_hit == false && g_mmio_writes == 0);

	reset_counters();
	init_musb(&m, &phy, &otg);
	m.is_host = false;
	m.power = true;
	m.is_active = 1;
	m.is_ready = true;
	m.softconnect = 1;
	m.gadget_driver = &drv;
	otg.state = OTG_STATE_B_PERIPHERAL;
	g_flip_to_host_on_giveback = true;
	list_add_tail(&req.list, &m.endpoints[0].ep_in.req_list);

	assert(musb_gadget_stop(&m.g) == 0);
	assert(m.is_host == true && m.power == true && m.is_active == 1);
	assert(otg.state == OTG_STATE_A_HOST);
	assert(g_musb_stops == 0 && g_unprepare_clks == 0);

	puts("PASS musb-gadget-host-safety scenarios A/B/C/D + mid-nuke role flip + unclocked qmu_stop");
	return 0;
}

// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <mindone/dsi-panel-select.h>

static struct device_node g_chosen = { .name = "chosen", .available = 1 };
static const char *g_bootargs = NULL;
static int g_has_chosen = 1;
static struct device_node g_endpoint = { .name = "dsi_out", .available = 1 };

struct device_node *of_find_node_by_path(const char *path)
{
	if (g_has_chosen && strcmp(path, "/chosen") == 0) {
		g_chosen.refcnt++;
		return &g_chosen;
	}
	return NULL;
}

int of_property_read_string(const struct device_node *np, const char *propname, const char **out_string)
{
	if (np == &g_chosen && strcmp(propname, "bootargs") == 0 && g_bootargs != NULL) {
		*out_string = g_bootargs;
		return 0;
	}
	return -1;
}

void of_node_put(struct device_node *node)
{
	if (!node)
		return;
	node->refcnt--;
	assert(node->refcnt >= 0);
}

struct device_node *of_get_next_available_child(const struct device_node *node, struct device_node *prev)
{
	struct device_node *cur = prev ? prev->next_sibling : node->first_child;
	if (prev)
		of_node_put(prev);
	while (cur && !cur->available)
		cur = cur->next_sibling;
	if (cur)
		cur->refcnt++;
	return cur;
}

int of_device_is_compatible(const struct device_node *device, const char *compat)
{
	return device && device->compat && strcmp(device->compat, compat) == 0;
}

struct device_node *of_graph_get_next_endpoint(const struct device_node *parent, struct device_node *prev)
{
	if (!parent || prev || !g_endpoint.remote)
		return NULL;
	g_endpoint.refcnt++;
	return &g_endpoint;
}

struct device_node *of_graph_get_remote_port_parent(const struct device_node *node)
{
	if (node != &g_endpoint || !g_endpoint.remote)
		return NULL;
	g_endpoint.remote->refcnt++;
	return g_endpoint.remote;
}

int main(void)
{
	struct device_node p3 = { .name = "panel3@0", .compat = "sd5302h,dsi,vdo,amoled", .available = 1 };
	struct device_node p2 = { .name = "panel2@0", .compat = "ch13721c,dsi,vdo,amoled", .available = 1, .next_sibling = &p3 };
	struct device_node p1 = { .name = "panel1@0", .compat = "ch13726a,boe,mipi4,hdp,vdo", .available = 1, .next_sibling = &p2 };
	struct device_node dsi = { .name = "dsi@14013000", .available = 1, .first_child = &p1 };
	struct device_node *got;

	g_has_chosen = 1;
	g_endpoint.remote = &p3;
	g_bootargs = "8250.nr_uarts=4 lcm=1-sd5302h_fhd1240_dsi_vdo_amoled_ocp2133 arm64.nomte";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p3);
	of_node_put(got);

	g_endpoint.remote = &p2;
	g_bootargs = "bootopt=64S3 lcm=1-sd5302h_fhd1240_dsi_vdo_amoled_ocp2133";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p3);
	of_node_put(got);

	g_endpoint.remote = &p1;
	g_bootargs = "lcm=1-sd5302h_fhd1240_dsi_vdo_amoled_ocp2133";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p3);
	of_node_put(got);

	g_endpoint.remote = &p3;
	g_bootargs = "foo=1 lcm=1-ch13721c_fhd_dsi_vdo_amoled_ocp2133 bar=2";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p2);
	of_node_put(got);

	g_endpoint.remote = &p3;
	g_bootargs = "lcm=1-panel_alpha_ch13726a_vdo_120hz_hfp";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p1);
	of_node_put(got);

	g_endpoint.remote = &p1;
	g_bootargs = "nolcm=1-ch13721c_fhd lcm=12-sd5302h_fhd1240_dsi_vdo_amoled_ocp2133";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p3);
	of_node_put(got);

	g_endpoint.remote = &p3;
	g_bootargs = "8250.nr_uarts=4 arm64.nomte";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p3);
	of_node_put(got);

	g_endpoint.remote = &p2;
	g_bootargs = "lcm=1-unknown_future_panel";
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p2);
	of_node_put(got);

	g_has_chosen = 0;
	g_endpoint.remote = &p3;
	got = mindone_dsi_get_active_panel(&dsi);
	assert(got == &p3);
	of_node_put(got);

	assert(g_chosen.refcnt == 0);
	assert(g_endpoint.refcnt == 0);
	assert(p1.refcnt == 0 && p2.refcnt == 0 && p3.refcnt == 0);
	puts("PASS C harness (9 cases, refcounts balanced)");
	return 0;
}

// SPDX-License-Identifier: GPL-2.0
#ifndef _MINDONE_DSI_PANEL_SELECT_H
#define _MINDONE_DSI_PANEL_SELECT_H

#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/string.h>

static inline const char *mindone_lcm_compat_from_bootargs(void)
{
	struct device_node *chosen;
	const char *bootargs;
	const char *p;
	const char *lcm = NULL;
	const char *compat = NULL;
	size_t len = 0;

	chosen = of_find_node_by_path("/chosen");
	if (!chosen)
		return NULL;

	if (of_property_read_string(chosen, "bootargs", &bootargs)) {
		of_node_put(chosen);
		return NULL;
	}

	p = bootargs;
	while ((p = strstr(p, "lcm=")) != NULL) {
		if (p == bootargs || p[-1] == ' ' || p[-1] == '\t') {
			lcm = p + 4;
			while (lcm[len] && lcm[len] != ' ' && lcm[len] != '\t' &&
			       lcm[len] != '\r' && lcm[len] != '\n')
				len++;
			break;
		}
		p += 4;
	}

	if (lcm) {
		size_t i = 0;

		while (i < len && lcm[i] >= '0' && lcm[i] <= '9')
			i++;
		if (i > 0 && i < len && lcm[i] == '-') {
			lcm += i + 1;
			len -= i + 1;
		}

		if (len >= 7 && !strncmp(lcm, "sd5302h", 7))
			compat = "sd5302h,dsi,vdo,amoled";
		else if (len >= 8 && !strncmp(lcm, "ch13721c", 8))
			compat = "ch13721c,dsi,vdo,amoled";
		else if (len >= 20 && !strncmp(lcm, "panel_alpha_ch13726a", 20))
			compat = "ch13726a,boe,mipi4,hdp,vdo";
	}

	of_node_put(chosen);
	return compat;
}

static inline struct device_node *mindone_dsi_get_active_panel(struct device_node *dsi_node)
{
	const char *compat;
	struct device_node *child;
	struct device_node *endpoint;
	struct device_node *remote_node;

	if (!dsi_node)
		return NULL;

	compat = mindone_lcm_compat_from_bootargs();
	if (compat) {
		for_each_available_child_of_node(dsi_node, child) {
			if (of_device_is_compatible(child, compat))
				return child;
		}
	}

	endpoint = of_graph_get_next_endpoint(dsi_node, NULL);
	if (!endpoint)
		return NULL;

	remote_node = of_graph_get_remote_port_parent(endpoint);
	of_node_put(endpoint);
	return remote_node;
}

#endif

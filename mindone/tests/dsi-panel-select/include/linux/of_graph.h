// SPDX-License-Identifier: GPL-2.0
#ifndef _LINUX_OF_GRAPH_H
#define _LINUX_OF_GRAPH_H
#include <linux/of.h>
struct device_node *of_graph_get_next_endpoint(const struct device_node *parent, struct device_node *prev);
struct device_node *of_graph_get_remote_port_parent(const struct device_node *node);
#endif

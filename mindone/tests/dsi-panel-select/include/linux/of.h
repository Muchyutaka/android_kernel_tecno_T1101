// SPDX-License-Identifier: GPL-2.0
#ifndef _LINUX_OF_H
#define _LINUX_OF_H
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

struct device_node {
	const char *name;
	const char *compat;
	int available;
	int refcnt;
	struct device_node *next_sibling;
	struct device_node *first_child;
	struct device_node *remote;
};

struct device_node *of_find_node_by_path(const char *path);
int of_property_read_string(const struct device_node *np, const char *propname, const char **out_string);
struct device_node *of_get_next_available_child(const struct device_node *node, struct device_node *prev);
int of_device_is_compatible(const struct device_node *device, const char *compat);
void of_node_put(struct device_node *node);

#define for_each_available_child_of_node(parent, child) \
	for (child = of_get_next_available_child(parent, NULL); child != NULL; \
	     child = of_get_next_available_child(parent, child))

#endif

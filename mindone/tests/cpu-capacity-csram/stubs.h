/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#ifndef CPU_CAPACITY_CSRAM_STUBS_H
#define CPU_CAPACITY_CSRAM_STUBS_H

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef unsigned long long phys_addr_t;
typedef unsigned short umode_t;

#define __iomem
#define __init
#define __exit
#define __rcu
#define GFP_KERNEL 0
#define NR_CPUS 8
#define CSRAM_MODEL_BASE 0x11bc00ULL
#define CSRAM_MODEL_SIZE 0x1400ULL

#define EXPORT_SYMBOL_GPL(sym)
#define MODULE_AUTHOR(s)
#define MODULE_DESCRIPTION(s)
#define MODULE_LICENSE(s)
#define MODULE_SOFTDEP(s)
#define module_init(fn) int (*cpu_capacity_test_init)(void) = (fn);
#define module_exit(fn) void (*cpu_capacity_test_exit)(void) = (fn);

extern int (*cpu_capacity_test_init)(void);
extern void (*cpu_capacity_test_exit)(void);

extern unsigned int nr_cpu_ids;

struct cpumask {
	unsigned long bits[1];
};

#define cpumask_bits(maskp) ((maskp)->bits)
#define to_cpumask(bitmap) ((struct cpumask *)(bitmap))
#define cpumask_pr_args(maskp) nr_cpu_ids, cpumask_bits(maskp)
#define for_each_possible_cpu(cpu) for ((cpu) = 0; (cpu) < (int)nr_cpu_ids; (cpu)++)
#define for_each_cpu(cpu, mask) \
	for ((cpu) = 0; (cpu) < (int)nr_cpu_ids; (cpu)++) if (cpumask_test_cpu((cpu), (mask)))

bool cpumask_test_cpu(int cpu, const struct cpumask *mask);
int cpumask_first(const struct cpumask *mask);
void cpumask_copy(struct cpumask *dst, const struct cpumask *src);

extern unsigned long cpu_scale_percpu[NR_CPUS];
#define per_cpu(var, cpu) (var##_percpu[(cpu)])

void rebuild_sched_domains(void);
void rcu_read_lock(void);
void rcu_read_unlock(void);

struct em_perf_state {
	unsigned long performance;
	unsigned long frequency;
	unsigned long power;
	unsigned long cost;
	unsigned long flags;
};

struct em_perf_domain {
	int nr_perf_states;
	int min_perf_state;
	int max_perf_state;
	unsigned long flags;
	unsigned long cpus[1];
};

struct em_perf_domain *em_cpu_get(int cpu);
struct em_perf_state *em_perf_state_from_pd(struct em_perf_domain *pd);

void *kcalloc(size_t n, size_t size, int flags);
void kfree(const void *ptr);

void __iomem *ioremap(phys_addr_t offset, size_t size);
void iounmap(void __iomem *addr);
u16 ioread16(const void __iomem *addr);

struct device_node;
struct device_node *of_find_node_by_name(struct device_node *from, const char *name);
void of_node_put(struct device_node *node);
int of_property_read_u32(const struct device_node *node, const char *name, u32 *out);
int of_property_read_u32_index(const struct device_node *node, const char *name,
			       u32 index, u32 *out);

struct inode;
struct file;
struct seq_file;
struct proc_dir_entry;

struct proc_ops {
	int (*proc_open)(struct inode *, struct file *);
	long (*proc_read)(struct file *, char *, size_t, long long *);
	long long (*proc_lseek)(struct file *, long long, int);
	int (*proc_release)(struct inode *, struct file *);
};

struct proc_dir_entry *proc_mkdir(const char *name, struct proc_dir_entry *parent);
struct proc_dir_entry *proc_create(const char *name, umode_t mode,
				   struct proc_dir_entry *parent,
				   const struct proc_ops *ops);
void proc_remove(struct proc_dir_entry *de);
int single_open(struct file *file, int (*show)(struct seq_file *, void *), void *data);
int single_release(struct inode *inode, struct file *file);
long seq_read(struct file *file, char *buf, size_t size, long long *pos);
long long seq_lseek(struct file *file, long long offset, int whence);
void seq_printf(struct seq_file *m, const char *fmt, ...);

void model_pr_info(const char *fmt, ...);
#define pr_info(...) model_pr_info(__VA_ARGS__)

#endif

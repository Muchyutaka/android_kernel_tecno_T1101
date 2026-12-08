/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#include "stubs.h"

#define MAX_DOMAINS 4
#define MAX_STATES 160
#define MAX_ALLOCS 64
#define MAX_MAPS 4
#define LONG_BITS (8 * sizeof(unsigned long))

unsigned long pd_get_opp_capacity(int cpu, int opp);

unsigned int nr_cpu_ids = NR_CPUS;
unsigned long cpu_scale_percpu[NR_CPUS];

struct device_node {
	int token;
};
struct inode {
	int token;
};
struct file {
	int token;
};
struct seq_file {
	int token;
};
struct proc_dir_entry {
	int token;
};

static int failures;

static void fail(const char *fmt, ...)
{
	va_list ap;

	fputs("FAIL: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	failures++;
}

static void bail(const char *fmt, ...)
{
	va_list ap;

	fputs("MODEL: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	exit(3);
}

static void expect_long(const char *what, long got, long want)
{
	if (got != want)
		fail("%s: got %ld, want %ld", what, got, want);
}

static void expect_text(const char *what, const char *got, const char *want)
{
	if (strcmp(got, want))
		fail("%s:\n--- got ---\n%s--- want ---\n%s---", what, got, want);
}

static void *alloc_slots[MAX_ALLOCS];
static int alloc_live;
static int kcalloc_calls;
static int model_fail_kcalloc_at;

void *kcalloc(size_t n, size_t size, int flags)
{
	void *ptr;
	int i;

	(void)flags;
	if (!size)
		bail("kcalloc(%zu, %zu)", n, size);
	kcalloc_calls++;
	if (model_fail_kcalloc_at && kcalloc_calls == model_fail_kcalloc_at)
		return NULL;
	ptr = calloc(n ? n : 1, size);
	if (!ptr)
		bail("host out of memory");
	for (i = 0; i < MAX_ALLOCS; i++) {
		if (!alloc_slots[i]) {
			alloc_slots[i] = ptr;
			alloc_live++;
			return ptr;
		}
	}
	bail("allocation table full");
	return NULL;
}

void kfree(const void *ptr)
{
	int i;

	if (!ptr)
		return;
	for (i = 0; i < MAX_ALLOCS; i++) {
		if (alloc_slots[i] == ptr) {
			alloc_slots[i] = NULL;
			alloc_live--;
			free((void *)ptr);
			return;
		}
	}
	bail("kfree of an untracked pointer");
}

static u8 model_csram[CSRAM_MODEL_SIZE];
static int model_fail_ioremap;
static struct {
	void *ptr;
	size_t size;
} maps[MAX_MAPS];
static int map_live;

static void csram_write16(size_t off, u16 value)
{
	if (off + 2 > CSRAM_MODEL_SIZE)
		bail("csram_write16 past the CSRAM resource");
	model_csram[off] = (u8)(value & 0xff);
	model_csram[off + 1] = (u8)(value >> 8);
}

void __iomem *ioremap(phys_addr_t offset, size_t size)
{
	void *ptr;
	int i;

	if (model_fail_ioremap)
		return NULL;
	if (offset < CSRAM_MODEL_BASE ||
	    offset + size > CSRAM_MODEL_BASE + CSRAM_MODEL_SIZE)
		bail("ioremap %#llx+%#zx leaves the cpuhvfs CSRAM resource",
		     offset, size);
	ptr = malloc(size);
	if (!ptr)
		bail("host out of memory");
	memcpy(ptr, model_csram + (size_t)(offset - CSRAM_MODEL_BASE), size);
	for (i = 0; i < MAX_MAPS; i++) {
		if (!maps[i].ptr) {
			maps[i].ptr = ptr;
			maps[i].size = size;
			map_live++;
			return ptr;
		}
	}
	bail("mapping table full");
	return NULL;
}

void iounmap(void __iomem *addr)
{
	int i;

	for (i = 0; i < MAX_MAPS; i++) {
		if (maps[i].ptr == addr) {
			maps[i].ptr = NULL;
			map_live--;
			free(addr);
			return;
		}
	}
	bail("iounmap of an unmapped address");
}

u16 ioread16(const void __iomem *addr)
{
	const u8 *byte = addr;

	return (u16)(byte[0] | ((u16)byte[1] << 8));
}

bool cpumask_test_cpu(int cpu, const struct cpumask *mask)
{
	if (cpu < 0 || cpu >= (int)nr_cpu_ids)
		bail("cpumask_test_cpu(%d) outside [0, %u)", cpu, nr_cpu_ids);
	return (mask->bits[0] >> cpu) & 1UL;
}

int cpumask_first(const struct cpumask *mask)
{
	unsigned int cpu;

	for (cpu = 0; cpu < nr_cpu_ids; cpu++) {
		if ((mask->bits[0] >> cpu) & 1UL)
			return (int)cpu;
	}
	return (int)nr_cpu_ids;
}

void cpumask_copy(struct cpumask *dst, const struct cpumask *src)
{
	dst->bits[0] = src->bits[0];
}

static int rebuild_calls;
static int rcu_depth;

void rebuild_sched_domains(void)
{
	rebuild_calls++;
}

void rcu_read_lock(void)
{
	rcu_depth++;
}

void rcu_read_unlock(void)
{
	if (--rcu_depth < 0)
		bail("unbalanced rcu_read_unlock");
}

struct domain_model {
	int nr_states;
	unsigned long cpu_mask;
	struct em_perf_state states[MAX_STATES];
	struct em_perf_domain pd;
};

static struct domain_model domains[MAX_DOMAINS];
static int domain_count;
static int model_em_null_cpu = -1;

static void set_domain(int idx, unsigned long cpu_mask, int nr_states,
		       const unsigned long *freqs)
{
	int i;

	if (idx < 0 || idx >= MAX_DOMAINS || nr_states > MAX_STATES)
		bail("set_domain(%d, %d)", idx, nr_states);
	domains[idx].cpu_mask = cpu_mask;
	domains[idx].nr_states = nr_states;
	for (i = 0; i < nr_states; i++)
		domains[idx].states[i].frequency = freqs ? freqs[i] :
			(unsigned long)(i + 1) * 10000;
	domains[idx].pd.nr_perf_states = nr_states;
	domains[idx].pd.cpus[0] = cpu_mask;
	if (idx + 1 > domain_count)
		domain_count = idx + 1;
}

struct em_perf_domain *em_cpu_get(int cpu)
{
	int i;

	if (cpu == model_em_null_cpu)
		return NULL;
	for (i = 0; i < domain_count; i++) {
		if ((domains[i].cpu_mask >> cpu) & 1UL)
			return &domains[i].pd;
	}
	return NULL;
}

struct em_perf_state *em_perf_state_from_pd(struct em_perf_domain *pd)
{
	int i;

	if (rcu_depth <= 0)
		bail("em_perf_state_from_pd() without rcu_read_lock()");
	for (i = 0; i < domain_count; i++) {
		if (&domains[i].pd == pd)
			return domains[i].states;
	}
	bail("em_perf_state_from_pd() of an unknown domain");
	return NULL;
}

static struct device_node eas_node = { 1 };
static int node_finds;
static int node_puts;
static int hide_csram_base;
static int hide_offs_cap;
static int hide_thermal_limit;
static const u32 thermal_limit_cells[3] = { 0x1208, 0x120c, 0x1210 };

struct device_node *of_find_node_by_name(struct device_node *from, const char *name)
{
	if (from)
		bail("of_find_node_by_name(from != NULL)");
	if (strcmp(name, "eas_info"))
		bail("unexpected node lookup: %s", name);
	node_finds++;
	return &eas_node;
}

void of_node_put(struct device_node *node)
{
	if (node != &eas_node)
		bail("of_node_put() of an unknown node");
	node_puts++;
}

int of_property_read_u32(const struct device_node *node, const char *name, u32 *out)
{
	if (node != &eas_node)
		bail("of_property_read_u32() on an unknown node");
	if (!strcmp(name, "csram-base")) {
		if (hide_csram_base)
			return -EINVAL;
		*out = (u32)CSRAM_MODEL_BASE;
		return 0;
	}
	if (!strcmp(name, "offs-cap")) {
		if (hide_offs_cap)
			return -EINVAL;
		*out = 0xfa0;
		return 0;
	}
	bail("unexpected property read: %s", name);
	return -EINVAL;
}

int of_property_read_u32_index(const struct device_node *node, const char *name,
			       u32 index, u32 *out)
{
	if (node != &eas_node)
		bail("of_property_read_u32_index() on an unknown node");
	if (strcmp(name, "offs-thermal-limit"))
		bail("unexpected indexed property read: %s", name);
	if (hide_thermal_limit)
		return -EINVAL;
	if (index >= 3)
		return -EOVERFLOW;
	*out = thermal_limit_cells[index];
	return 0;
}

static struct proc_dir_entry model_dir = { 1 };
static struct proc_dir_entry model_file = { 2 };
static int proc_mkdir_calls;
static int proc_create_calls;
static int proc_remove_calls;
static int dir_removed;
static int fail_proc_mkdir;
static int fail_proc_create;
static const struct proc_ops *captured_ops;
static int (*captured_show)(struct seq_file *, void *);

struct proc_dir_entry *proc_mkdir(const char *name, struct proc_dir_entry *parent)
{
	if (parent)
		bail("proc_mkdir() below an unexpected parent");
	if (strcmp(name, "mtk_scheduler"))
		bail("unexpected proc directory: %s", name);
	proc_mkdir_calls++;
	return fail_proc_mkdir ? NULL : &model_dir;
}

struct proc_dir_entry *proc_create(const char *name, umode_t mode,
				   struct proc_dir_entry *parent,
				   const struct proc_ops *ops)
{
	if (strcmp(name, "pd_capacity_tbl"))
		bail("unexpected proc file: %s", name);
	if (parent != &model_dir)
		bail("proc_create() outside /proc/mtk_scheduler");
	if (mode != 0644)
		fail("proc_create mode: got %o, want 644", mode);
	proc_create_calls++;
	captured_ops = ops;
	return fail_proc_create ? NULL : &model_file;
}

void proc_remove(struct proc_dir_entry *de)
{
	proc_remove_calls++;
	if (de == &model_dir)
		dir_removed++;
	else if (de)
		bail("proc_remove() of an unknown entry");
}

static char seq_buf[16384];
static size_t seq_len;

static void seq_put(const char *text)
{
	size_t n = strlen(text);

	if (seq_len + n + 1 >= sizeof(seq_buf))
		bail("seq buffer overflow");
	memcpy(seq_buf + seq_len, text, n);
	seq_len += n;
	seq_buf[seq_len] = '\0';
}

static bool bit_set(const unsigned long *bits, unsigned int i)
{
	return (bits[i / LONG_BITS] >> (i % LONG_BITS)) & 1UL;
}

static void render_list(char *out, size_t cap, unsigned int nbits,
			const unsigned long *bits)
{
	unsigned int i, j;
	size_t o = 0;
	int first = 1;

	out[0] = '\0';
	for (i = 0; i < nbits; i++) {
		if (!bit_set(bits, i))
			continue;
		j = i;
		while (j + 1 < nbits && bit_set(bits, j + 1))
			j++;
		o += (size_t)snprintf(out + o, cap - o, first ? "%u" : ",%u", i);
		if (j > i)
			o += (size_t)snprintf(out + o, cap - o, "-%u", j);
		first = 0;
		i = j;
	}
}

void seq_printf(struct seq_file *m, const char *fmt, ...)
{
	char piece[512];
	va_list ap;
	size_t i = 0;

	if (!m)
		bail("seq_printf() on a NULL seq_file");
	va_start(ap, fmt);
	while (fmt[i]) {
		if (fmt[i] != '%') {
			piece[0] = fmt[i];
			piece[1] = '\0';
			seq_put(piece);
			i++;
			continue;
		}
		if (!strncmp(fmt + i, "%lu", 3)) {
			snprintf(piece, sizeof(piece), "%lu", va_arg(ap, unsigned long));
			i += 3;
		} else if (!strncmp(fmt + i, "%d", 2)) {
			snprintf(piece, sizeof(piece), "%d", va_arg(ap, int));
			i += 2;
		} else if (!strncmp(fmt + i, "%u", 2)) {
			snprintf(piece, sizeof(piece), "%u", va_arg(ap, unsigned int));
			i += 2;
		} else if (!strncmp(fmt + i, "%*pbl", 5)) {
			unsigned int nbits = (unsigned int)va_arg(ap, int);
			const unsigned long *bits = va_arg(ap, const unsigned long *);

			render_list(piece, sizeof(piece), nbits, bits);
			i += 5;
		} else {
			bail("unsupported seq_printf conversion: %s", fmt + i);
		}
		seq_put(piece);
	}
	va_end(ap);
}

int single_open(struct file *file, int (*show)(struct seq_file *, void *), void *data)
{
	if (!file)
		bail("single_open() on a NULL file");
	if (data)
		bail("single_open() with unexpected private data");
	captured_show = show;
	return 0;
}

int single_release(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;
	return 0;
}

long seq_read(struct file *file, char *buf, size_t size, long long *pos)
{
	(void)file;
	(void)buf;
	(void)size;
	(void)pos;
	return 0;
}

long long seq_lseek(struct file *file, long long offset, int whence)
{
	(void)file;
	(void)offset;
	(void)whence;
	return 0;
}

void model_pr_info(const char *fmt, ...)
{
	char sink[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(sink, sizeof(sink), fmt, ap);
	va_end(ap);
}

static const char *read_proc_table(void)
{
	struct inode inode = { 3 };
	struct file file = { 4 };
	struct seq_file seq = { 5 };

	if (!captured_ops)
		bail("no proc_ops captured");
	if (captured_ops->proc_read != seq_read ||
	    captured_ops->proc_lseek != seq_lseek ||
	    captured_ops->proc_release != single_release)
		fail("pd_capacity_tbl proc_ops are not the seq_file helpers");
	seq_len = 0;
	seq_buf[0] = '\0';
	if (captured_ops->proc_open(&inode, &file))
		bail("proc_open() failed");
	if (!captured_show)
		bail("single_open() captured no show callback");
	if (captured_show(&seq, NULL))
		bail("pd_capacity_tbl show failed");
	return seq_buf;
}

static const unsigned long d0_freqs[4] = { 500000, 1000000, 1500000, 2000000 };
static const u16 d0_caps[4] = { 400, 300, 200, 100 };
static const unsigned long d1_freqs[3] = { 800000, 1600000, 2200000 };
static const u16 d1_caps[3] = { 1024, 700, 350 };

static const char two_domain_table[] =
	"Pd table: 0\n"
	"cpus: 0-5\n"
	"nr_caps: 4\n"
	"0: 400, 2000000\n"
	"1: 300, 1500000\n"
	"2: 200, 1000000\n"
	"3: 100, 500000\n"
	"Pd table: 1\n"
	"cpus: 6-7\n"
	"nr_caps: 3\n"
	"0: 1024, 2200000\n"
	"1: 700, 1600000\n"
	"2: 350, 800000\n";

static size_t put_table(size_t off, const u16 *caps, int n, u16 terminator)
{
	int i;

	for (i = 0; i < n; i++) {
		csram_write16(off, caps[i]);
		off += 2;
	}
	csram_write16(off, terminator);
	return off + 2;
}

static void setup_two_domains(void)
{
	size_t off = 0xfa0;

	set_domain(0, 0x3f, 4, d0_freqs);
	set_domain(1, 0xc0, 3, d1_freqs);
	off = put_table(off, d0_caps, 4, 100);
	put_table(off, d1_caps, 3, 350);
}

static void expect_clean_teardown(void)
{
	expect_long("live kcalloc allocations", alloc_live, 0);
	expect_long("live ioremap mappings", map_live, 0);
	expect_long("rcu nesting", rcu_depth, 0);
	expect_long("of_node_put calls", node_puts, node_finds);
}

static int done(const char *name)
{
	if (failures)
		return 1;
	printf("PASS %s\n", name);
	return 0;
}

static int case_decode_two_domains(void)
{
	int cpu;

	setup_two_domains();
	expect_long("init", cpu_capacity_test_init(), 0);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 1);
	expect_long("proc_create calls", proc_create_calls, 1);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 1);
	expect_long("rcu nesting", rcu_depth, 0);
	expect_text("pd_capacity_tbl", read_proc_table(), two_domain_table);
	for (cpu = 0; cpu < 6; cpu++)
		expect_long("cpu_scale (little)", (long)cpu_scale_percpu[cpu], 400);
	for (cpu = 6; cpu < 8; cpu++)
		expect_long("cpu_scale (big)", (long)cpu_scale_percpu[cpu], 1024);
	cpu_capacity_test_exit();
	expect_long("proc_remove calls", proc_remove_calls, 1);
	expect_clean_teardown();
	return done("decode-two-domains");
}

static int case_optional_thermal_limit(void)
{
	hide_thermal_limit = 1;
	setup_two_domains();
	expect_long("init without offs-thermal-limit", cpu_capacity_test_init(), 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 1);
	expect_text("pd_capacity_tbl", read_proc_table(), two_domain_table);
	expect_long("cpu_scale cpu0", (long)cpu_scale_percpu[0], 400);
	expect_long("cpu_scale cpu7", (long)cpu_scale_percpu[7], 1024);
	cpu_capacity_test_exit();
	expect_clean_teardown();
	return done("optional-thermal-limit");
}

static int case_require_csram_base(void)
{
	hide_csram_base = 1;
	setup_two_domains();
	expect_long("init without csram-base", cpu_capacity_test_init(), -EINVAL);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("require-csram-base");
}

static int case_require_offs_cap(void)
{
	hide_offs_cap = 1;
	setup_two_domains();
	expect_long("init without offs-cap", cpu_capacity_test_init(), -EINVAL);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("require-offs-cap");
}

static int case_reject_ascending_cap(void)
{
	static const u16 caps[4] = { 100, 200, 300, 400 };
	size_t off = 0xfa0;

	set_domain(0, 0x3f, 4, d0_freqs);
	set_domain(1, 0xc0, 3, d1_freqs);
	off = put_table(off, caps, 4, 400);
	put_table(off, d1_caps, 3, 350);
	expect_long("init with an ascending capacity table",
		    cpu_capacity_test_init(), -EINVAL);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("reject-ascending-cap");
}

static int case_reject_zero_cap(void)
{
	static const u16 caps[4] = { 400, 300, 0, 0 };
	size_t off = 0xfa0;

	set_domain(0, 0x3f, 4, d0_freqs);
	set_domain(1, 0xc0, 3, d1_freqs);
	off = put_table(off, caps, 4, 0);
	put_table(off, d1_caps, 3, 350);
	expect_long("init with a zero capacity entry",
		    cpu_capacity_test_init(), -EINVAL);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("reject-zero-cap");
}

static int case_reject_bad_terminator(void)
{
	size_t off = 0xfa0;

	set_domain(0, 0x3f, 4, d0_freqs);
	set_domain(1, 0xc0, 3, d1_freqs);
	off = put_table(off, d0_caps, 4, 99);
	put_table(off, d1_caps, 3, 350);
	expect_long("init with a mismatched table terminator",
		    cpu_capacity_test_init(), -EINVAL);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("reject-bad-terminator");
}

static int case_reject_window_overflow(void)
{
	u16 caps[128];
	int i;

	for (i = 0; i < 128; i++)
		caps[i] = (u16)(128 - i);
	set_domain(0, 0x3f, 128, NULL);
	set_domain(1, 0xc0, 3, d1_freqs);
	put_table(0xfa0, caps, 128, 1);
	expect_long("init with a table that fills the whole window",
		    cpu_capacity_test_init(), -EINVAL);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("reject-window-overflow");
}

static int case_equal_caps_plateau(void)
{
	static const u16 caps[4] = { 400, 400, 200, 200 };
	static const char table[] =
		"Pd table: 0\n"
		"cpus: 0-7\n"
		"nr_caps: 4\n"
		"0: 400, 1500000\n"
		"1: 400, 1500000\n"
		"2: 200, 500000\n"
		"3: 200, 500000\n";

	set_domain(0, 0xff, 4, d0_freqs);
	put_table(0xfa0, caps, 4, 200);
	expect_long("init with equal neighbouring capacities",
		    cpu_capacity_test_init(), 0);
	expect_text("pd_capacity_tbl", read_proc_table(), table);
	expect_long("cpu_scale cpu0", (long)cpu_scale_percpu[0], 400);
	expect_long("cpu_scale cpu7", (long)cpu_scale_percpu[7], 400);
	cpu_capacity_test_exit();
	expect_clean_teardown();
	return done("equal-caps-plateau");
}

static int case_reject_too_many_domains(void)
{
	static const u16 caps[2] = { 200, 100 };
	static const unsigned long masks[4] = { 0x3, 0xc, 0x30, 0xc0 };
	size_t off = 0xfa0;
	int i;

	for (i = 0; i < 4; i++)
		set_domain(i, masks[i], 2, NULL);
	for (i = 0; i < 3; i++)
		off = put_table(off, caps, 2, 100);
	expect_long("init with more domains than the table holds",
		    cpu_capacity_test_init(), -EINVAL);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("reject-too-many-domains");
}

static int case_reject_empty_domain(void)
{
	set_domain(0, 0x3f, 0, NULL);
	set_domain(1, 0xc0, 3, d1_freqs);
	put_table(0xfa0, d1_caps, 3, 350);
	expect_long("init with a domain that has no performance states",
		    cpu_capacity_test_init(), -EINVAL);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("reject-empty-domain");
}

static int case_opp_and_cpu_bounds(void)
{
	setup_two_domains();
	expect_long("init", cpu_capacity_test_init(), 0);
	expect_long("opp 0 of cpu0", (long)pd_get_opp_capacity(0, 0), 400);
	expect_long("opp 3 of cpu0", (long)pd_get_opp_capacity(0, 3), 100);
	expect_long("opp 2 of cpu5", (long)pd_get_opp_capacity(5, 2), 200);
	expect_long("opp 0 of cpu6", (long)pd_get_opp_capacity(6, 0), 1024);
	expect_long("opp 2 of cpu7", (long)pd_get_opp_capacity(7, 2), 350);
	expect_long("negative opp clamps high", (long)pd_get_opp_capacity(0, -1), 400);
	expect_long("overflowing opp clamps high", (long)pd_get_opp_capacity(0, 4), 400);
	expect_long("overflowing opp clamps high (big)",
		    (long)pd_get_opp_capacity(6, 3), 1024);
	expect_long("negative cpu", (long)pd_get_opp_capacity(-1, 0), 0);
	expect_long("cpu at nr_cpu_ids", (long)pd_get_opp_capacity(NR_CPUS, 0), 0);
	expect_long("cpu past nr_cpu_ids", (long)pd_get_opp_capacity(NR_CPUS + 9, 0), 0);
	cpu_capacity_test_exit();
	expect_clean_teardown();
	return done("opp-and-cpu-bounds");
}

static int case_no_energy_model(void)
{
	setup_two_domains();
	model_em_null_cpu = 0;
	expect_long("init without an energy model", cpu_capacity_test_init(), -ENODEV);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("no-energy-model");
}

static int case_fault_ioremap(void)
{
	setup_two_domains();
	model_fail_ioremap = 1;
	expect_long("init with a failing ioremap", cpu_capacity_test_init(), -ENOMEM);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("fault-ioremap");
}

static int case_fault_kcalloc_caps(void)
{
	setup_two_domains();
	model_fail_kcalloc_at = 1;
	expect_long("init with a failing caps allocation",
		    cpu_capacity_test_init(), -ENOMEM);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("fault-kcalloc-caps");
}

static int case_fault_kcalloc_util(void)
{
	setup_two_domains();
	model_fail_kcalloc_at = 2;
	expect_long("init with a failing util allocation",
		    cpu_capacity_test_init(), -ENOMEM);
	expect_long("proc_mkdir calls", proc_mkdir_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("fault-kcalloc-util");
}

static int case_fault_proc_mkdir(void)
{
	setup_two_domains();
	fail_proc_mkdir = 1;
	expect_long("init with a failing proc_mkdir", cpu_capacity_test_init(), -ENOMEM);
	expect_long("proc_create calls", proc_create_calls, 0);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("fault-proc-mkdir");
}

static int case_fault_proc_create(void)
{
	setup_two_domains();
	fail_proc_create = 1;
	expect_long("init with a failing proc_create", cpu_capacity_test_init(), -ENOMEM);
	expect_long("proc_create calls", proc_create_calls, 1);
	expect_long("mtk_scheduler removed", dir_removed, 1);
	expect_long("rebuild_sched_domains calls", rebuild_calls, 0);
	expect_clean_teardown();
	return done("fault-proc-create");
}

int main(int argc, char **argv)
{
	if (argc != 2)
		return 2;
	if (!strcmp(argv[1], "decode-two-domains"))
		return case_decode_two_domains();
	if (!strcmp(argv[1], "optional-thermal-limit"))
		return case_optional_thermal_limit();
	if (!strcmp(argv[1], "require-csram-base"))
		return case_require_csram_base();
	if (!strcmp(argv[1], "require-offs-cap"))
		return case_require_offs_cap();
	if (!strcmp(argv[1], "reject-ascending-cap"))
		return case_reject_ascending_cap();
	if (!strcmp(argv[1], "reject-zero-cap"))
		return case_reject_zero_cap();
	if (!strcmp(argv[1], "reject-bad-terminator"))
		return case_reject_bad_terminator();
	if (!strcmp(argv[1], "reject-window-overflow"))
		return case_reject_window_overflow();
	if (!strcmp(argv[1], "equal-caps-plateau"))
		return case_equal_caps_plateau();
	if (!strcmp(argv[1], "reject-too-many-domains"))
		return case_reject_too_many_domains();
	if (!strcmp(argv[1], "reject-empty-domain"))
		return case_reject_empty_domain();
	if (!strcmp(argv[1], "opp-and-cpu-bounds"))
		return case_opp_and_cpu_bounds();
	if (!strcmp(argv[1], "no-energy-model"))
		return case_no_energy_model();
	if (!strcmp(argv[1], "fault-ioremap"))
		return case_fault_ioremap();
	if (!strcmp(argv[1], "fault-kcalloc-caps"))
		return case_fault_kcalloc_caps();
	if (!strcmp(argv[1], "fault-kcalloc-util"))
		return case_fault_kcalloc_util();
	if (!strcmp(argv[1], "fault-proc-create"))
		return case_fault_proc_create();
	if (!strcmp(argv[1], "fault-proc-mkdir"))
		return case_fault_proc_mkdir();
	return 2;
}

/* SPDX-License-Identifier: GPL-2.0 */
/* SPDX-FileCopyrightText: 2026 The LineageOS Project */
#define CHECK(cond, msg) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "FAIL: %s\n", msg); \
			return 1; \
		} \
	} while (0)

#define RB_LEN 32768U
#define WRITTEN_MAX 65536U

static union tee_log_ctrl g_ctl;
static char g_rb[RB_LEN];
static struct klog g_klog;
static char g_written[WRITTEN_MAX];
static uint32_t g_written_len;
static char g_snapshot[RB_LEN];

static const char BENIGN_LOAD[] =
	"load TA a23d6235-2700-5bfd-a7584a1a91429efb failed with 0xffff0008";
static const char BENIGN_META[] =
	"internal_read_meta_file:1353: open ree file failed with 0xffff0008";

static const char * const SHORT_HEADERS[] = {
	"[12.3]: <t(0)> KERN: ",
	"[00000012.345678]: <tkcoretee(0x1234)> KERN: ERR ",
	"[0000000000012345]: <ta_mgmt(0)> KERN: ERR ",
};

static const char * const NON_KERN_HEADERS[] = {
	"[12.3]: <t(0)> USER: ",
	"[12.3]: <t(0)> KERNEL: ",
	"[12.3] <t(0)> KERN: ",
	"12.3]: <t(0)> KERN: ",
};

static const char * const FORWARDED_BODIES[] = {
	"load TA 511ead0a-1111-2222-3333444455556666 failed with 0xffff0008",
	"load TA a23d6235-2700-5bfd-a7584a1a91429efb failed with 0xffff000c",
	"load TA a23d6235-2700-5bfd-a7584a1a91429efc failed with 0xffff0008",
	"load TA a23d6235-2700-5bfd-a7584a1a91429efb failed with 0x0",
	"internal_read_meta_file:1353: open ree file failed with 0xffff000c",
	"internal_read_meta_file:1354: open ree file failed with 0xffff0008",
	"internal_read_meta_file: open ree file failed with 0xffff0008",
	"open ree file failed with 0xffff0008",
	"ERR assertion failed in tee_ta_mgmt",
	"panic in secure world",
	"load TA failed with 0xffff0008",
};

static uint32_t rng_state = 0x2545f491U;

static uint32_t xorshift32(void)
{
	uint32_t x = rng_state;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

static void rb_reset(void)
{
	memset(&g_ctl, 0, sizeof(g_ctl));
	memset(g_rb, 0, sizeof(g_rb));
	memset(&g_klog, 0, sizeof(g_klog));
	memset(g_written, 0, sizeof(g_written));
	g_written_len = 0;
	g_ctl.info.tee_buf_size = RB_LEN;
	g_klog.log_ctl = &g_ctl;
	g_klog.tee_rb = g_rb;
	g_klog.tee_rb_len = RB_LEN;
	g_capture_count = 0;
	g_capture_overflow = 0;
	g_warn_count = 0;
}

static void rb_write(const char *text)
{
	uint32_t i;
	uint32_t n = (uint32_t)strlen(text);

	if (g_ctl.info.tee_write_seq + n >= RB_LEN ||
	    g_written_len + n >= WRITTEN_MAX) {
		fprintf(stderr, "FAIL: ring buffer fixture overflow\n");
		exit(1);
	}
	for (i = 0; i < n; i++)
		g_rb[(g_ctl.info.tee_write_seq + i) % RB_LEN] = text[i];
	g_ctl.info.tee_write_seq += n;
	memcpy(&g_written[g_written_len], text, n);
	g_written_len += n;
}

static void rb_line(const char *header, const char *body, const char *pad)
{
	rb_write(header);
	rb_write(body);
	if (pad != NULL)
		rb_write(pad);
	rb_write("\n");
}

static void drain(void)
{
	memcpy(g_snapshot, g_rb, sizeof(g_snapshot));
	if (g_ctl.info.tee_read_seq != g_ctl.info.tee_write_seq)
		log_rb(&g_klog);
}

static int captured_contains(const char *needle)
{
	unsigned int i;

	for (i = 0; i < g_capture_count; i++) {
		if (strstr(g_captured[i], needle) != NULL)
			return 1;
	}
	return 0;
}

static int captured_are_ring_bytes(void)
{
	unsigned int i;

	for (i = 0; i < g_capture_count; i++) {
		char copy[CAPTURE_LEN];
		size_t length;

		strcpy(copy, g_captured[i]);
		length = strlen(copy);
		if (length >= 5 && strcmp(&copy[length - 5], "<...>") == 0)
			copy[length - 5] = '\0';
		if (copy[0] != '\0' && strstr(g_written, copy) == NULL)
			return 0;
	}
	return 1;
}

static int ring_intact(void)
{
	return memcmp(g_snapshot, g_rb, sizeof(g_snapshot)) == 0;
}

int main(void)
{
	char pad[256];
	char body[512];
	unsigned int h, b, i;

	CHECK(ARRAY_SIZE(klog_benign_probe) == 2,
	      "exactly two benign probe patterns are expected");
	CHECK(strcmp(klog_benign_probe[0], BENIGN_LOAD) == 0,
	      "first benign pattern changed");
	CHECK(strcmp(klog_benign_probe[1], BENIGN_META) == 0,
	      "second benign pattern changed");
	CHECK(klog_line_is_benign_probe(BENIGN_LOAD),
	      "the companion TA load failure must be recognised");
	CHECK(klog_line_is_benign_probe(BENIGN_META),
	      "the companion meta file failure must be recognised");
	CHECK(!klog_line_is_benign_probe(""),
	      "the empty line must not be recognised");

	for (h = 0; h < ARRAY_SIZE(SHORT_HEADERS); h++) {
		const char *header = SHORT_HEADERS[h];

		CHECK(strlen(header) + strlen(BENIGN_LOAD) <= LINE_LENGTH,
		      "fixture header must keep the benign line in one chunk");

		rb_reset();
		for (i = 0; i < 41; i++) {
			rb_line(header, BENIGN_META, NULL);
			rb_line(header, BENIGN_LOAD, NULL);
		}
		drain();
		CHECK(g_capture_count == 0,
		      "the 41x companion TA probe burst must not reach dmesg");
		CHECK(ring_intact(), "log_rb must not modify the ring buffer");

		rb_reset();
		for (b = 0; b < ARRAY_SIZE(FORWARDED_BODIES); b++)
			rb_line(header, FORWARDED_BODIES[b], NULL);
		drain();
		CHECK(g_capture_count == ARRAY_SIZE(FORWARDED_BODIES),
		      "every other KERN error must still reach dmesg");
		for (b = 0; b < ARRAY_SIZE(FORWARDED_BODIES); b++)
			CHECK(captured_contains(FORWARDED_BODIES[b]),
			      "a non-benign KERN error was muted");
		CHECK(captured_are_ring_bytes(),
		      "forwarded text must come from the ring buffer");

		rb_reset();
		rb_line(header, BENIGN_LOAD, NULL);
		rb_line(header, "ERR real TA load failure", NULL);
		rb_line(header, BENIGN_META, NULL);
		rb_line(header, "ERR second real failure", NULL);
		drain();
		CHECK(g_capture_count == 2,
		      "suppression must not leak into the next line");
		CHECK(captured_contains("ERR real TA load failure") &&
		      captured_contains("ERR second real failure"),
		      "both real failures must be forwarded");
		CHECK(!captured_contains("a23d6235") &&
		      !captured_contains("internal_read_meta_file"),
		      "no benign probe text may reach dmesg");
	}

	for (h = 0; h < ARRAY_SIZE(NON_KERN_HEADERS); h++) {
		rb_reset();
		rb_line(NON_KERN_HEADERS[h], "ERR something", NULL);
		drain();
		CHECK(g_capture_count == 0,
		      "a line without a KERN: tag must not be forwarded");
	}

	memset(pad, 'x', sizeof(pad));
	pad[sizeof(pad) - 1] = '\0';

	rb_reset();
	rb_line(SHORT_HEADERS[1], BENIGN_LOAD, pad);
	drain();
	CHECK(!captured_contains("a23d6235"),
	      "an over-long benign line must not leak the UUID");
	CHECK(!captured_contains("0xffff0008"),
	      "an over-long benign line must not leak the status");
	CHECK(captured_are_ring_bytes(),
	      "forwarded text must come from the ring buffer");

	rb_reset();
	rb_line(SHORT_HEADERS[1], "ERR long real failure ", pad);
	drain();
	CHECK(g_capture_count >= 2,
	      "an over-long real failure must still be chunked out");
	CHECK(captured_contains("ERR long real failure"),
	      "an over-long real failure must still be forwarded");

	memset(body, 0, sizeof(body));
	memset(body, 'x', 100);
	strcat(body, BENIGN_LOAD);
	rb_reset();
	rb_line(SHORT_HEADERS[1], body, NULL);
	drain();
	CHECK(!captured_contains("a23d6235"),
	      "a trailing benign payload must not leak the UUID");
	CHECK(!captured_contains("0xffff0008"),
	      "a trailing benign payload must not leak the status");

	rb_reset();
	rb_line(SHORT_HEADERS[1], BENIGN_LOAD, NULL);
	rb_line("", "panic: headerless secure-world trace", NULL);
	drain();
	CHECK(g_capture_count == 1 &&
	      captured_contains("panic: headerless secure-world trace"),
	      "newline must clear suppress before a headerless line");

	rb_reset();
	rb_line(SHORT_HEADERS[1], BENIGN_LOAD, pad);
	rb_line("", "panic: after overlong benign line", NULL);
	drain();
	CHECK(g_capture_count == 1 &&
	      captured_contains("panic: after overlong benign line"),
	      "overlong benign continuation must stay muted while next headerless line forwards");

	rb_reset();
	rb_write(SHORT_HEADERS[1]);
	rb_write(BENIGN_LOAD);
	rb_write("xxxxx");
	rb_line(SHORT_HEADERS[0], "ERR real error after missing newline", NULL);
	drain();
	CHECK(g_capture_count == 1 &&
	      captured_contains("ERR real error after missing newline"),
	      "a new header after a 120-byte benign chunk must reset suppress");

	rb_reset();
	g_klog.forward = true;
	g_klog.suppress = true;
	rb_line("", "panic: after ring overrun", NULL);
	g_ctl.info.tee_write_seq += RB_LEN + 64U;
	g_rb[(g_ctl.info.tee_write_seq - 1U) % RB_LEN] = '\n';
	memcpy(&g_rb[(g_ctl.info.tee_write_seq - RB_LEN) % RB_LEN],
	       "panic: post-overrun line\n", 25);
	log_rb(&g_klog);
	CHECK(captured_contains("---- interrupted"),
	      "overrun must emit the interrupted marker");
	CHECK(captured_contains("panic: post-overrun line"),
	      "overrun must clear suppress before forwarding headerless text");

	rb_reset();
	for (i = 0; i < 41; i++) {
		rb_line(SHORT_HEADERS[1], BENIGN_META, NULL);
		rb_line(SHORT_HEADERS[1], BENIGN_LOAD, NULL);
	}
	drain();
	CHECK(g_capture_count == 0, "the probe burst must stay muted");
	{
		struct ulog ulog;
		char user[RB_LEN + 1];
		size_t length;

		memset(&ulog, 0, sizeof(ulog));
		memset(user, 0, sizeof(user));
		ulog.klog = &g_klog;
		length = ulog_rb(&g_klog, &ulog, user, RB_LEN);
		CHECK(length == g_written_len,
		      "/proc/tkcore/tkcore_log must still deliver every byte");
		user[length] = '\0';
		CHECK(strstr(user, BENIGN_LOAD) != NULL,
		      "the ring buffer must still hold the load failure");
		CHECK(strstr(user, BENIGN_META) != NULL,
		      "the ring buffer must still hold the meta failure");
		CHECK(memcmp(user, g_written, length) == 0,
		      "the ring buffer must be delivered verbatim");
		CHECK(g_warn_count == 0, "the proc reader must not warn");
	}

	for (i = 0; i < 20000; i++) {
		unsigned int lines = 1 + (xorshift32() % 12U);
		unsigned int line;
		unsigned int benign = 0;

		rb_reset();
		for (line = 0; line < lines; line++) {
			uint32_t pick = xorshift32();
			const char *header;
			const char *text;
			unsigned int padding = pick % 3U ? 0 : 1 + (pick % 7U) * 8U;

			if ((pick >> 8) & 1)
				header = SHORT_HEADERS[(pick >> 9) %
						       ARRAY_SIZE(SHORT_HEADERS)];
			else
				header = NON_KERN_HEADERS[(pick >> 9) %
						ARRAY_SIZE(NON_KERN_HEADERS)];

			switch ((pick >> 16) % 4U) {
			case 0:
				text = BENIGN_LOAD;
				break;
			case 1:
				text = BENIGN_META;
				break;
			default:
				text = FORWARDED_BODIES[(pick >> 20) %
						ARRAY_SIZE(FORWARDED_BODIES)];
				break;
			}
			if (text == BENIGN_LOAD || text == BENIGN_META)
				benign++;
			memset(pad, 'y', padding);
			pad[padding] = '\0';
			rb_line(header, text, padding ? pad : NULL);
		}
		drain();
		CHECK(!captured_contains(BENIGN_LOAD),
		      "fuzz leaked the companion TA load failure");
		CHECK(!captured_contains(BENIGN_META),
		      "fuzz leaked the companion meta file failure");
		CHECK(captured_are_ring_bytes(),
		      "fuzz forwarded text that is not in the ring buffer");
		CHECK(ring_intact(), "fuzz modified the ring buffer");
		CHECK(g_capture_overflow == 0, "fuzz capture overflowed");
		(void)benign;
	}

	printf("PASS tkcore-klog\n");
	return 0;
}

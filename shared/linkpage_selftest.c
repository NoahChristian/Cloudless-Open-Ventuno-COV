/*
 * linkpage selftest - most of these cases exist to show a refusal.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * What has to hold for a page read out in chunks to be one page:
 *
 *   a chunk naming an older render, or another page, is refused
 *   a render that does not fit refuses, and leaves no earlier render current
 *   the render number never wraps to 0, which means "render now"
 *   the largest chunk still fits one frame, through the real verb table
 *
 * And for the template: a value is escaped, an unknown variable and an
 * unsupported directive are visible in the page and counted, and a
 * directive never closed is left as text.
 */

#include "linkpage.h"

#include <string.h>

#include "linkframe.h"
#include "linkverb.h"

const char *linkp_selftest_failed_case = NULL;

#define CHECK(cond, name)                                         \
	do {                                                      \
		if (!(cond)) {                                    \
			if (linkp_selftest_failed_case == NULL) { \
				linkp_selftest_failed_case = (name); \
			}                                         \
			fails++;                                  \
		}                                                 \
	} while (0)

static int look(void *ctx, const char *name, char *buf, size_t cap)
{
	const char *v = NULL;

	(void)ctx;
	if (strcmp(name, "fw") == 0) {
		v = "0.2.0";
	} else if (strcmp(name, "evil") == 0) {
		v = "<b>&\"'</b>";
	} else if (strcmp(name, "long") == 0) {
		/* Claims more than it wrote, as snprintf does when it cuts. */
		memset(buf, 'x', cap);
		return (int)cap + 50;
	} else if (strcmp(name, "empty") == 0) {
		v = "";
	}
	if (v == NULL) {
		return -1;
	}
	size_t n = strlen(v);

	if (n > cap) {
		n = cap;
	}
	memcpy(buf, v, n);
	return (int)n;
}

static long render_str(const char *t, char *out, size_t cap, struct linkp_counters *c)
{
	long n = linkp_render((const uint8_t *)t, strlen(t), look, NULL,
	                      (uint8_t *)out, cap, c);

	if (n >= 0 && (size_t)n < cap) {
		out[n] = '\0';
	}
	return n;
}

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static uint16_t args_for(uint8_t *a, uint16_t render, uint16_t offset, const char *name)
{
	size_t n = strlen(name);

	a[0] = (uint8_t)(render & 0xFFu);
	a[1] = (uint8_t)(render >> 8);
	a[2] = (uint8_t)(offset & 0xFFu);
	a[3] = (uint8_t)(offset >> 8);
	memcpy(&a[4], name, n);
	return (uint16_t)(4u + n);
}

static size_t sent_bytes;

static void capture(void *ctx, const uint8_t *data, size_t n)
{
	(void)ctx;
	(void)data;
	sent_bytes += n;
}

static int template_cases(void)
{
	int fails = 0;
	char out[512];
	struct linkp_counters c;

	memset(&c, 0, sizeof(c));
	CHECK(render_str("<p>plain</p>", out, sizeof(out), &c) == 12 &&
	      strcmp(out, "<p>plain</p>") == 0, "plain text is copied unchanged");
	CHECK(render_str("v<!--#echo var=\"fw\" -->.", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "v0.2.0.") == 0, "an echo is replaced by its value");
	CHECK(render_str("<!--#echo  var=\"fw\"-->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "0.2.0") == 0, "spacing inside a directive is free");
	CHECK(render_str("<!--#echo var=\"evil\" -->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "&lt;b&gt;&amp;&quot;&#39;&lt;/b&gt;") == 0,
	      "a value is escaped for HTML");
	CHECK(render_str("[<!--#echo var=\"empty\" -->]", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "[]") == 0, "an empty value renders as nothing");
	CHECK(render_str("<!--#echo var=\"nope\" -->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "(none)") == 0 && c.unknown_vars == 1u,
	      "an unknown variable shows as (none) and is counted");
	CHECK(render_str("a<!--#include file=\"x\" -->b", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "a" LINKP_ERROR_TEXT "b") == 0 && c.bad_directives == 1u,
	      "an unsupported directive shows the error text and is counted");
	CHECK(render_str("<!--#echo var=fw -->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, LINKP_ERROR_TEXT) == 0 && c.bad_directives == 2u,
	      "an echo without quotes is refused");
	CHECK(render_str("<!--#echo var=\"fw\" x -->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, LINKP_ERROR_TEXT) == 0, "trailing words in an echo are refused");
	CHECK(render_str("<!--#echo var=\"a/b\" -->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, LINKP_ERROR_TEXT) == 0, "a variable name outside [A-Za-z0-9_] is refused");
	CHECK(render_str("x<!--#echo var=\"fw\"", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "x<!--#echo var=\"fw\"") == 0, "a directive never closed stays text");
	CHECK(render_str("<!-- plain comment -->", out, sizeof(out), &c) > 0 &&
	      strcmp(out, "<!-- plain comment -->") == 0, "an ordinary comment is not a directive");
	CHECK(render_str("<!--#echo var=\"long\" -->", out, sizeof(out), &c) == (long)LINKP_VALUE_MAX,
	      "a value longer than the lookup buffer is cut at the buffer");
	CHECK(render_str("v<!--#echo var=\"fw\" -->", out, 6, &c) == 6,
	      "a render that exactly fits is accepted");
	CHECK(render_str("v<!--#echo var=\"fw\" -->", out, 5, &c) == -1,
	      "a render one byte too big is refused");
	CHECK(render_str("<!--#echo var=\"evil\" -->", out, 10, &c) == -1,
	      "escaping counts against the buffer");
	return fails;
}

static const char BIG_TMPL_HEAD[] = "<html><!--#echo var=\"fw\" -->";

static int verb_cases(void)
{
	int fails = 0;
	static uint8_t big[2600];
	static uint8_t snap[4096];
	static uint8_t whole[4096];
	static uint8_t ref[4096];
	static uint8_t out[LINKF_MAX_PAYLOAD - 3u];
	uint8_t a[64];
	struct linkp_state s;
	size_t out_len;
	uint16_t n;
	uint8_t st;
	long ref_len;

	memcpy(big, BIG_TMPL_HEAD, sizeof(BIG_TMPL_HEAD) - 1u);
	memset(big + sizeof(BIG_TMPL_HEAD) - 1u, 'p', sizeof(big) - (sizeof(BIG_TMPL_HEAD) - 1u));

	const struct linkp_page pages[] = {
		{ "index", big, sizeof(big) },
		{ "small", (const uint8_t *)"hi", 2u },
		{ "huge", big, sizeof(big) },
	};

	CHECK(linkp_init(&s, pages, 3, look, NULL, snap, 65536u) == -1,
	      "a snapshot past 16-bit offsets is refused");
	CHECK(linkp_init(&s, pages, 3, look, NULL, snap, sizeof(snap)) == 0, "init");
	ref_len = linkp_render(big, sizeof(big), look, NULL, ref, sizeof(ref), NULL);

	/* Read the whole page, chunk by chunk, and compare to one render. */
	n = args_for(a, 0, 0, "index");
	st = linkp_verb(&s, a, n, out, sizeof(out), &out_len);
	CHECK(st == LINKV_S_OK && out_len == LINKP_REPLY_HDR + LINKP_CHUNK_MAX,
	      "render 0 returns the first full chunk");
	uint16_t render = le16(&out[0]);
	uint16_t total = le16(&out[2]);
	size_t got = 0;

	CHECK(render != 0u && (long)total == ref_len && le16(&out[4]) == 0u,
	      "the reply names the render, the total and offset 0");
	while (st == LINKV_S_OK && got < total) {
		size_t bytes = out_len - LINKP_REPLY_HDR;

		if (bytes == 0u || got + bytes > sizeof(whole)) {
			break;
		}
		memcpy(whole + got, &out[LINKP_REPLY_HDR], bytes);
		got += bytes;
		n = args_for(a, render, (uint16_t)got, "index");
		st = linkp_verb(&s, a, n, out, sizeof(out), &out_len);
	}
	CHECK(got == total && memcmp(whole, ref, got) == 0,
	      "the chunks reassemble to exactly one render");
	CHECK(st == LINKV_S_OK && out_len == LINKP_REPLY_HDR,
	      "offset == total returns no bytes, not a refusal");

	n = args_for(a, render, (uint16_t)(total + 1u), "index");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS,
	      "an offset past the end is refused");
	n = args_for(a, render, 0, "small");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_FAILED,
	      "the current render number with another page is refused as stale");

	/* The same page again: only the number tells the two renders apart. */
	n = args_for(a, 0, 0, "index");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_OK &&
	      le16(&out[0]) != render, "a new render gets a new number");
	n = args_for(a, render, LINKP_CHUNK_MAX, "index");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_FAILED &&
	      s.counters.stale == 2u,
	      "a chunk naming an older render of the same page is refused and counted");

	n = args_for(a, 0, 5, "index");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS,
	      "render 0 with an offset is refused");
	n = args_for(a, 0, 0, "absent");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS &&
	      out_len == 12u && memcmp(out, "no such page", 12) == 0,
	      "an unknown page is refused with its reason");
	n = args_for(a, 0, 0, "Index");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS,
	      "a page name with a capital is refused");
	n = args_for(a, 0, 0, "../x");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS,
	      "a page name with a slash is refused");
	n = args_for(a, 0, 0, "abcdefghijabcdefghijabcdefghijabc");
	CHECK(linkp_verb(&s, a, n, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS,
	      "a 33-character page name is refused");
	CHECK(linkp_verb(&s, a, 4, out, sizeof(out), &out_len) == LINKV_S_BAD_ARGS,
	      "a request with no name is refused");

	/* A render that does not fit, after a good one. */
	struct linkp_state t;
	static uint8_t tiny[1024];

	CHECK(linkp_init(&t, pages, 3, look, NULL, tiny, sizeof(tiny)) == 0, "init tiny");
	n = args_for(a, 0, 0, "small");
	CHECK(linkp_verb(&t, a, n, out, sizeof(out), &out_len) == LINKV_S_OK, "small renders");
	uint16_t good = le16(&out[0]);

	n = args_for(a, 0, 0, "huge");
	CHECK(linkp_verb(&t, a, n, out, sizeof(out), &out_len) == LINKV_S_TOO_BIG &&
	      t.counters.too_big == 1u, "a page past the buffer is refused and counted");
	n = args_for(a, good, 0, "small");
	CHECK(linkp_verb(&t, a, n, out, sizeof(out), &out_len) == LINKV_S_FAILED,
	      "after a failed render, the earlier render is no longer current");

	/* The number never wraps to 0. */
	t.issued = 0xFFFFu;
	n = args_for(a, 0, 0, "small");
	CHECK(linkp_verb(&t, a, n, out, sizeof(out), &out_len) == LINKV_S_OK &&
	      le16(&out[0]) == 1u, "the render number wraps from 65535 to 1, not 0");
	return fails;
}

/* The largest chunk, through the real verb table, still fits one frame. */
static struct linkp_state frame_state;

static uint8_t frame_verb(void *ctx, const uint8_t *args, uint16_t args_len,
                          uint8_t *out, size_t out_cap, size_t *out_len)
{
	(void)ctx;
	return linkp_verb(&frame_state, args, args_len, out, out_cap, out_len);
}

static int frame_cases(void)
{
	int fails = 0;
	static uint8_t page[3000];
	static uint8_t snap[4096];
	static uint8_t scratch[LINKF_MAX_FRAME];
	const struct linkp_page pages[] = { { "index", page, sizeof(page) } };
	const struct linkv_row rows[] = { { 0x02u, LINKV_OPEN, "page", frame_verb } };
	const struct linkv_table table = { rows, 1u, NULL, NULL };
	uint8_t req[2u + 4u + 5u];

	memset(page, 'q', sizeof(page));
	(void)linkp_init(&frame_state, pages, 1, look, NULL, snap, sizeof(snap));
	req[0] = 0x02u;
	req[1] = 9u;
	(void)args_for(&req[2], 0, 0, "index");
	sent_bytes = 0;
	(void)linkv_handle(&table, NULL, LINKV_T_REQUEST, req, sizeof(req),
	                   capture, NULL, scratch, sizeof(scratch));
	CHECK(sent_bytes == LINKF_OVERHEAD_EXT + 3u + LINKP_REPLY_HDR + LINKP_CHUNK_MAX,
	      "a full chunk goes out as one extended frame");
	return fails;
}

int linkp_selftest(void)
{
	int fails = 0;

	linkp_selftest_failed_case = NULL;
	fails += template_cases();
	fails += verb_cases();
	fails += frame_cases();
	return fails;
}

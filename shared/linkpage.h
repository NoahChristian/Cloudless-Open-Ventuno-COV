/*
 * linkpage - the `page` verb: a server-side-include template, rendered with
 * this device's live values and read out in chunks.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Each `<!--#echo var="NAME" -->` in an HTML template is replaced by NAME's
 * value, escaped for HTML. A page is rendered ONCE into a snapshot and read
 * out by offset under that render's number, so it is never stitched
 * together from two renders.
 *
 *   request   args: render(2) offset(2) name...      little-endian
 *             render 0 means "render now"; its offset must be 0
 *   reply OK  data: render(2) total(2) offset(2) bytes...
 *
 * Platform-free standard C: no clock, no allocation, no input or output.
 * Refusals and why: docs/notes/shared/linkpage.md, "Refusals".
 */

#ifndef LINKPAGE_H
#define LINKPAGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Request header before the name, and reply header before the bytes. */
#define LINKP_REQ_HDR   4u
#define LINKP_REPLY_HDR 6u

/*
 * The most page bytes one reply carries. A reply frame's payload is
 * verb(1) seq(1) status(1) then the data, and the data is this header plus
 * the bytes, so 3 + 6 + 1000 = 1009 stays inside linkframe's 1016.
 */
#define LINKP_CHUNK_MAX 1000u

/* A page name: 1 to 32 of [a-z0-9-]. */
#define LINKP_NAME_MAX 32u

/* A variable name in a directive, and the most one value expands to before
 * escaping. */
#define LINKP_VAR_MAX   32u
#define LINKP_VALUE_MAX 128u

/* What a directive this renderer does not support becomes, as Apache's
 * own server-side includes print it. */
#define LINKP_ERROR_TEXT "[an error occurred while processing this directive]"

/*
 * Write NAME's current value, unescaped, into buf[0 .. cap-1]. Return its
 * length, or -1 if there is no such variable. A value longer than cap is
 * cut at cap.
 */
typedef int (*linkp_lookup_fn)(void *ctx, const char *name,
                               char *buf, size_t cap);

struct linkp_page {
	const char *name;
	const uint8_t *tmpl;
	size_t tmpl_len;
};

struct linkp_counters {
	uint32_t renders;
	uint32_t unknown_vars;  /* rendered as "(none)" */
	uint32_t bad_directives;
	uint32_t stale;         /* chunk requests naming an old render */
	uint32_t too_big;
};

struct linkp_state {
	const struct linkp_page *pages;
	size_t page_count;
	linkp_lookup_fn lookup;
	void *lookup_ctx;

	uint8_t *snap;          /* the current render */
	size_t snap_cap;        /* at most 65535: offsets are 16-bit */
	size_t snap_len;
	const struct linkp_page *snap_page;
	uint16_t render;        /* the current render's number; 0: none */
	uint16_t issued;        /* the last number handed out */
	struct linkp_counters counters;
};

/*
 * Render `tmpl` into out[0 .. cap-1]. Returns the length, or -1 if it does
 * not fit. Counts unknown variables and unsupported directives into c,
 * which may be NULL.
 */
long linkp_render(const uint8_t *tmpl, size_t tmpl_len,
                  linkp_lookup_fn lookup, void *ctx,
                  uint8_t *out, size_t cap, struct linkp_counters *c);

/* Bind the verb to its pages, lookup and snapshot buffer. Returns 0, or -1
 * for a missing buffer or one past 65535 bytes. */
int linkp_init(struct linkp_state *s,
               const struct linkp_page *pages, size_t page_count,
               linkp_lookup_fn lookup, void *lookup_ctx,
               uint8_t *snap, size_t snap_cap);

/* The verb, with `ctx` a struct linkp_state; a linkv_fn. */
uint8_t linkp_verb(void *ctx, const uint8_t *args, uint16_t args_len,
                   uint8_t *out, size_t out_cap, size_t *out_len);

int linkp_selftest(void);
extern const char *linkp_selftest_failed_case;

#ifdef __cplusplus
}
#endif

#endif /* LINKPAGE_H */

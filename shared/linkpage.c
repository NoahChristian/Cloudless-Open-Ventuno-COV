/*
 * linkpage - the `page` verb. See linkpage.h and docs/notes/shared/linkpage.md.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "linkpage.h"

#include <string.h>

#include "linkverb.h"

static const char OPEN[] = "<!--#";
static const char CLOSE[] = "-->";
static const char NONE[] = "(none)";

/* Appends n bytes, or returns -1 when they do not fit. */
static int put(uint8_t *out, size_t cap, size_t *len, const void *src, size_t n)
{
	if (n > cap - *len) {
		return -1;
	}
	memcpy(out + *len, src, n);
	*len += n;
	return 0;
}

/* Appends a value, escaped for HTML text and attribute values both. */
static int put_escaped(uint8_t *out, size_t cap, size_t *len, const char *v, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		const char *rep = NULL;

		switch (v[i]) {
		case '&': rep = "&amp;"; break;
		case '<': rep = "&lt;"; break;
		case '>': rep = "&gt;"; break;
		case '"': rep = "&quot;"; break;
		case '\'': rep = "&#39;"; break;
		default: break;
		}
		if (rep != NULL) {
			if (put(out, cap, len, rep, strlen(rep)) != 0) {
				return -1;
			}
		} else if (put(out, cap, len, &v[i], 1) != 0) {
			return -1;
		}
	}
	return 0;
}

static const uint8_t *find(const uint8_t *p, const uint8_t *end, const char *s)
{
	size_t n = strlen(s);

	while ((size_t)(end - p) >= n) {
		if (memcmp(p, s, n) == 0) {
			return p;
		}
		p++;
	}
	return NULL;
}

static int is_space(uint8_t c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int is_var_char(uint8_t c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (c >= '0' && c <= '9') || c == '_';
}

/*
 * The variable name in a directive body, which must be exactly
 * `echo var="NAME"` with optional spaces around it. Returns the name's
 * length with *name set, or 0 when the body is anything else.
 */
static size_t parse_echo(const uint8_t *p, const uint8_t *end, const uint8_t **name)
{
	static const char ECHO[] = "echo";
	static const char VAR[] = "var=\"";
	const uint8_t *n;

	if ((size_t)(end - p) < sizeof(ECHO) - 1u || memcmp(p, ECHO, sizeof(ECHO) - 1u) != 0) {
		return 0;
	}
	p += sizeof(ECHO) - 1u;
	if (p == end || !is_space(*p)) {
		return 0;
	}
	while (p < end && is_space(*p)) {
		p++;
	}
	if ((size_t)(end - p) < sizeof(VAR) - 1u || memcmp(p, VAR, sizeof(VAR) - 1u) != 0) {
		return 0;
	}
	p += sizeof(VAR) - 1u;
	n = p;
	while (p < end && is_var_char(*p)) {
		p++;
	}
	if (p == n || (size_t)(p - n) > LINKP_VAR_MAX || p == end || *p != '"') {
		return 0;
	}
	*name = n;
	size_t len = (size_t)(p - n);

	for (p++; p < end; p++) {
		if (!is_space(*p)) {
			return 0;
		}
	}
	return len;
}

long linkp_render(const uint8_t *tmpl, size_t tmpl_len,
                  linkp_lookup_fn lookup, void *ctx,
                  uint8_t *out, size_t cap, struct linkp_counters *c)
{
	const uint8_t *p = tmpl;
	const uint8_t *end = tmpl + tmpl_len;
	size_t len = 0;

	if (tmpl == NULL || out == NULL) {
		return -1;
	}
	while (p < end) {
		const uint8_t *open = find(p, end, OPEN);
		const uint8_t *body;
		const uint8_t *close;
		const uint8_t *name = NULL;
		size_t name_len;

		/* No directive left, or one never closed: the rest is text. */
		close = open != NULL ? find(open + sizeof(OPEN) - 1u, end, CLOSE) : NULL;
		if (open == NULL || close == NULL) {
			if (put(out, cap, &len, p, (size_t)(end - p)) != 0) {
				return -1;
			}
			break;
		}
		if (put(out, cap, &len, p, (size_t)(open - p)) != 0) {
			return -1;
		}
		body = open + sizeof(OPEN) - 1u;
		name_len = parse_echo(body, close, &name);
		if (name_len == 0) {
			if (c != NULL) {
				c->bad_directives++;
			}
			if (put(out, cap, &len, LINKP_ERROR_TEXT, sizeof(LINKP_ERROR_TEXT) - 1u) != 0) {
				return -1;
			}
		} else {
			char var[LINKP_VAR_MAX + 1u];
			char value[LINKP_VALUE_MAX];
			int n = -1;

			memcpy(var, name, name_len);
			var[name_len] = '\0';
			if (lookup != NULL) {
				n = lookup(ctx, var, value, sizeof(value));
			}
			if (n < 0) {
				if (c != NULL) {
					c->unknown_vars++;
				}
				if (put(out, cap, &len, NONE, sizeof(NONE) - 1u) != 0) {
					return -1;
				}
			} else {
				size_t vn = (size_t)n < sizeof(value) ? (size_t)n : sizeof(value);

				if (put_escaped(out, cap, &len, value, vn) != 0) {
					return -1;
				}
			}
		}
		p = close + sizeof(CLOSE) - 1u;
	}
	return (long)len;
}

int linkp_init(struct linkp_state *s,
               const struct linkp_page *pages, size_t page_count,
               linkp_lookup_fn lookup, void *lookup_ctx,
               uint8_t *snap, size_t snap_cap)
{
	if (s == NULL || snap == NULL || snap_cap == 0u || snap_cap > 65535u) {
		return -1;
	}
	memset(s, 0, sizeof(*s));
	s->pages = pages;
	s->page_count = page_count;
	s->lookup = lookup;
	s->lookup_ctx = lookup_ctx;
	s->snap = snap;
	s->snap_cap = snap_cap;
	return 0;
}

static uint8_t refuse(uint8_t status, const char *why,
                      uint8_t *out, size_t out_cap, size_t *out_len)
{
	size_t n = strlen(why);

	if (n > out_cap) {
		n = out_cap;
	}
	memcpy(out, why, n);
	*out_len = n;
	return status;
}

static int name_ok(const uint8_t *n, size_t len)
{
	if (len == 0u || len > LINKP_NAME_MAX) {
		return 0;
	}
	for (size_t i = 0; i < len; i++) {
		uint8_t ch = n[i];

		if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-')) {
			return 0;
		}
	}
	return 1;
}

static const struct linkp_page *find_page(const struct linkp_state *s,
                                          const uint8_t *n, size_t len)
{
	for (size_t i = 0; i < s->page_count; i++) {
		const char *pn = s->pages[i].name;

		if (pn != NULL && strlen(pn) == len && memcmp(pn, n, len) == 0) {
			return &s->pages[i];
		}
	}
	return NULL;
}

uint8_t linkp_verb(void *ctx, const uint8_t *args, uint16_t args_len,
                   uint8_t *out, size_t out_cap, size_t *out_len)
{
	struct linkp_state *s = (struct linkp_state *)ctx;
	const struct linkp_page *page;
	const uint8_t *name;
	size_t name_len;
	uint16_t render;
	uint16_t offset;
	size_t chunk;

	*out_len = 0;
	if (s == NULL || out_cap < LINKP_REPLY_HDR) {
		return refuse(LINKV_S_FAILED, "page verb not set up", out, out_cap, out_len);
	}
	if (args == NULL || args_len < LINKP_REQ_HDR + 1u) {
		return refuse(LINKV_S_BAD_ARGS, "request too short", out, out_cap, out_len);
	}
	render = (uint16_t)(args[0] | (args[1] << 8));
	offset = (uint16_t)(args[2] | (args[3] << 8));
	name = &args[LINKP_REQ_HDR];
	name_len = (size_t)args_len - LINKP_REQ_HDR;
	if (!name_ok(name, name_len)) {
		return refuse(LINKV_S_BAD_ARGS, "bad page name", out, out_cap, out_len);
	}
	page = find_page(s, name, name_len);
	if (page == NULL) {
		return refuse(LINKV_S_BAD_ARGS, "no such page", out, out_cap, out_len);
	}

	if (render == 0u) {
		long n;

		if (offset != 0u) {
			return refuse(LINKV_S_BAD_ARGS, "render 0 needs offset 0",
			              out, out_cap, out_len);
		}
		/* A new number before the render, so a failed render leaves no
		 * earlier number current: its snapshot was overwritten. */
		s->issued = (uint16_t)(s->issued + 1u);
		if (s->issued == 0u) {
			s->issued = 1u;
		}
		s->render = 0u;
		s->snap_page = NULL;
		n = linkp_render(page->tmpl, page->tmpl_len, s->lookup, s->lookup_ctx,
		                 s->snap, s->snap_cap, &s->counters);
		if (n < 0) {
			s->counters.too_big++;
			return refuse(LINKV_S_TOO_BIG, "page does not fit the render buffer",
			              out, out_cap, out_len);
		}
		s->counters.renders++;
		s->snap_len = (size_t)n;
		s->snap_page = page;
		s->render = s->issued;
		render = s->render;
	} else if (render != s->render || page != s->snap_page) {
		s->counters.stale++;
		return refuse(LINKV_S_FAILED, "stale render; ask again with render 0",
		              out, out_cap, out_len);
	}

	if (offset > s->snap_len) {
		return refuse(LINKV_S_BAD_ARGS, "offset past the end", out, out_cap, out_len);
	}
	chunk = s->snap_len - offset;
	if (chunk > LINKP_CHUNK_MAX) {
		chunk = LINKP_CHUNK_MAX;
	}
	if (chunk > out_cap - LINKP_REPLY_HDR) {
		chunk = out_cap - LINKP_REPLY_HDR;
	}
	out[0] = (uint8_t)(render & 0xFFu);
	out[1] = (uint8_t)(render >> 8);
	out[2] = (uint8_t)(s->snap_len & 0xFFu);
	out[3] = (uint8_t)(s->snap_len >> 8);
	out[4] = (uint8_t)(offset & 0xFFu);
	out[5] = (uint8_t)(offset >> 8);
	memcpy(&out[LINKP_REPLY_HDR], &s->snap[offset], chunk);
	*out_len = LINKP_REPLY_HDR + chunk;
	return LINKV_S_OK;
}

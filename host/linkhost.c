/*
 * linkhost - the Linux end of the link. See linkhost.h.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "linkhost.h"

#include <string.h>

#include "linkverb.h"

static void put_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

/*
 * One record. A file that refuses a write stops being written to: a
 * recording with a hole in the middle would decode as a stream that lost
 * bytes, and the loss would be the file's, not the link's.
 */
static void record(struct lh_host *h, uint32_t dir, const uint8_t *data, size_t n)
{
	uint8_t hdr[LH_CAP_HDR];
	uint64_t t;

	if (h->cap == NULL) {
		return;
	}
	t = h->tp.now_ns(h->tp.ctx);
	put_le32(&hdr[0], (uint32_t)n | dir);
	put_le32(&hdr[4], (uint32_t)t);
	put_le32(&hdr[8], (uint32_t)(t >> 32));
	if (fwrite(hdr, 1, sizeof(hdr), h->cap) != sizeof(hdr) ||
	    (n != 0u && fwrite(data, 1, n, h->cap) != n)) {
		h->c.cap_failures++;
		h->cap = NULL;
		return;
	}
	h->c.cap_records++;
}

static int on_frame(void *ctx, uint8_t type, const uint8_t *p, uint16_t len)
{
	struct lh_host *h = ctx;

	if (type == LINKV_T_REPLY) {
		if (h->waiting && !h->got && len >= 3u && p[0] == h->want_verb &&
		    p[1] == h->want_seq) {
			h->got = 1;
			h->status = p[2];
			h->body_len = (size_t)len - 3u;
			memcpy(h->body, &p[3], h->body_len);
			h->c.replies++;
			if (h->arm_fn != NULL) {
				lh_stream(h, h->arm_stream, h->arm_fn, h->arm_ctx);
			}
		} else {
			h->c.stale_replies++;
		}
		return 1;
	}
	if (type == LINKST_T_CHUNK) {
		size_t off;

		if (h->chunk_fn == NULL) {
			h->c.stale_chunks++;
			return 1;
		}
		off = linkst_rx_feed(&h->st, p, len);
		if (off != 0u) {
			uint32_t seq = (uint32_t)p[1] | ((uint32_t)p[2] << 8) |
				       ((uint32_t)p[3] << 16) | ((uint32_t)p[4] << 24);

			h->chunk_fn(h->chunk_ctx, seq, &p[off], (size_t)len - off);
		}
		return 1;
	}
	return 0;
}

int lh_init(struct lh_host *h, const struct lh_transport *tp)
{
	if (h == NULL || tp == NULL || tp->send == NULL || tp->pump == NULL ||
	    tp->now_ns == NULL) {
		return LH_E_ARG;
	}
	memset(h, 0, sizeof(*h));
	h->tp = *tp;
	if (linkf_rx_init(&h->rx, h->rxbuf, sizeof(h->rxbuf), on_frame, h) != LINKF_OK) {
		return LH_E_ARG;
	}
	return LH_OK;
}

int lh_record(struct lh_host *h, FILE *f)
{
	h->cap = NULL;
	if (f == NULL) {
		return LH_OK;
	}
	if (fwrite(LH_CAP_MAGIC, 1, LH_CAP_MAGIC_LEN, f) != LH_CAP_MAGIC_LEN) {
		h->c.cap_failures++;
		return LH_E_ARG;
	}
	h->cap = f;
	return LH_OK;
}

void lh_stream(struct lh_host *h, uint8_t stream, lh_chunk_fn fn, void *ctx)
{
	linkst_rx_init(&h->st, stream);
	h->chunk_fn = fn;
	h->chunk_ctx = ctx;
	h->arm_fn = NULL;
}

void lh_stream_on_reply(struct lh_host *h, uint8_t stream, lh_chunk_fn fn, void *ctx)
{
	h->chunk_fn = NULL;
	h->arm_stream = stream;
	h->arm_fn = fn;
	h->arm_ctx = ctx;
}

void lh_received(struct lh_host *h, const uint8_t *data, size_t n)
{
	record(h, 0u, data, n);
	h->c.in_transfers++;
	h->c.in_bytes += n;
	if (n == 0u) {
		h->c.in_empty++;
		return;
	}
	if (n > h->c.in_largest) {
		h->c.in_largest = (uint32_t)n;
	}
	linkf_rx_feed(&h->rx, data, n);
}

int lh_pump(struct lh_host *h, int timeout_ms)
{
	int n = h->tp.pump(h->tp.ctx, h, timeout_ms);

	return n < 0 ? LH_E_TRANSPORT : n;
}

int lh_send(struct lh_host *h, const uint8_t *data, size_t n)
{
	record(h, LH_CAP_OUT, data, n);
	if (h->tp.send(h->tp.ctx, data, n) != 0) {
		return LH_E_TRANSPORT;
	}
	h->c.out_transfers++;
	h->c.out_bytes += n;
	return LH_OK;
}

int lh_call(struct lh_host *h, uint8_t verb, const uint8_t *args, size_t args_len,
            int timeout_ms, uint8_t *status, uint8_t *body, size_t body_cap,
            size_t *body_len)
{
	uint8_t payload[LINKF_MAX_PAYLOAD];
	uint8_t frame[LINKF_MAX_FRAME];
	size_t flen = 0;
	uint64_t deadline;
	int err;

	if (status == NULL || (args == NULL && args_len != 0u)) {
		return LH_E_ARG;
	}
	if (args_len > sizeof(payload) - 2u) {
		return LH_E_TOO_BIG;
	}
	h->seq = (uint8_t)(h->seq + 1u);
	payload[0] = verb;
	payload[1] = h->seq;
	if (args_len != 0u) {
		memcpy(&payload[2], args, args_len);
	}
	if (linkf_encode(LINKV_T_REQUEST, payload, args_len + 2u, frame, sizeof(frame),
			 &flen) != LINKF_OK) {
		return LH_E_TOO_BIG;
	}
	h->waiting = 1;
	h->got = 0;
	h->want_verb = verb;
	h->want_seq = h->seq;
	err = lh_send(h, frame, flen);
	deadline = h->tp.now_ns(h->tp.ctx) + (uint64_t)(timeout_ms < 0 ? 0 : timeout_ms) * 1000000u;
	while (err == LH_OK && !h->got) {
		uint64_t now = h->tp.now_ns(h->tp.ctx);
		uint64_t left_ms;

		if (now >= deadline) {
			err = LH_E_TIMEOUT;
			break;
		}
		left_ms = (deadline - now + 999999u) / 1000000u;
		if (lh_pump(h, left_ms > 1000u ? 1000 : (int)left_ms) < 0) {
			err = LH_E_TRANSPORT;
		}
	}
	h->waiting = 0;
	h->arm_fn = NULL;
	if (err != LH_OK) {
		return err;
	}
	*status = h->status;
	if (body != NULL) {
		size_t n = h->body_len < body_cap ? h->body_len : body_cap;

		memcpy(body, h->body, n);
		if (body_len != NULL) {
			*body_len = n;
		}
	} else if (body_len != NULL) {
		*body_len = 0;
	}
	return LH_OK;
}

/*
 * linkstream - numbered chunks. See linkstream.h and
 * docs/notes/shared/linkstream.md.
 *
 * SPDX-License-Identifier: MIT
 */

#include "linkstream.h"

#include <string.h>

void linkst_tx_init(struct linkst_tx *t, uint8_t stream)
{
	memset(t, 0, sizeof(*t));
	t->stream = stream;
}

size_t linkst_tx_build(struct linkst_tx *t, const uint8_t *data, size_t n,
                       uint8_t *out, size_t cap)
{
	uint32_t s = t->next_seq;

	if (out == NULL || cap < LINKST_HDR || n > cap - LINKST_HDR ||
	    (n > 0u && data == NULL)) {
		return 0;
	}
	out[0] = t->stream;
	out[1] = (uint8_t)(s & 0xFFu);
	out[2] = (uint8_t)((s >> 8) & 0xFFu);
	out[3] = (uint8_t)((s >> 16) & 0xFFu);
	out[4] = (uint8_t)(s >> 24);
	if (n > 0u) {
		memcpy(&out[LINKST_HDR], data, n);
	}
	return LINKST_HDR + n;
}

void linkst_tx_sent(struct linkst_tx *t)
{
	t->sent++;
	t->next_seq++;
}

void linkst_tx_dropped(struct linkst_tx *t)
{
	t->dropped++;
	t->next_seq++;
}

void linkst_rx_init(struct linkst_rx *r, uint8_t stream)
{
	memset(r, 0, sizeof(*r));
	r->stream = stream;
}

size_t linkst_rx_feed(struct linkst_rx *r, const uint8_t *payload, size_t len)
{
	uint32_t seq;

	if (payload == NULL || len < LINKST_HDR || payload[0] != r->stream) {
		r->foreign++;
		return 0;
	}
	seq = (uint32_t)payload[1] | ((uint32_t)payload[2] << 8) |
	      ((uint32_t)payload[3] << 16) | ((uint32_t)payload[4] << 24);
	r->received++;
	if (!r->started) {
		/* The first chunk seen sets the origin: a reader that joins
		 * late has lost nothing it was there for. */
		r->started = 1;
		r->expect = seq + 1u;
		return LINKST_HDR;
	}
	/* Unsigned difference, so the 32-bit wrap needs no special case. */
	uint32_t ahead = seq - r->expect;

	if (ahead < 0x80000000u) {
		r->lost += ahead;
		r->expect = seq + 1u;
	} else {
		r->late++;
	}
	return LINKST_HDR;
}

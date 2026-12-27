/*
 * linkstream - numbered chunks. See linkstream.h and
 * docs/notes/shared/linkstream.md.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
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

size_t linkst_tx_build_test(struct linkst_tx *t, size_t n, uint8_t *out, size_t cap)
{
	uint32_t s = t->next_seq;

	if (out == NULL || cap < LINKST_HDR || n > cap - LINKST_HDR) {
		return 0;
	}
	out[0] = t->stream;
	out[1] = (uint8_t)(s & 0xFFu);
	out[2] = (uint8_t)((s >> 8) & 0xFFu);
	out[3] = (uint8_t)((s >> 16) & 0xFFu);
	out[4] = (uint8_t)(s >> 24);
	linkst_fill(&out[LINKST_HDR], n, s);
	return LINKST_HDR + n;
}

/*
 * Each byte of w plus the same byte of k, wrapping within the byte. Where
 * the processor has the Arm SIMD32 instructions, as the Cortex-M33 of the
 * microcontroller unit (MCU) does, that is one UADD8. Elsewhere, the Linux
 * side among them: the low
 * seven bits of each pair cannot carry out of their byte, and bit 7 is
 * their sum's bit 7 with both bit 7s put back by exclusive or.
 */
#if defined(__ARM_FEATURE_SIMD32) && __ARM_FEATURE_SIMD32
#include <arm_acle.h>
#define WORD_ADDS "UADD8"
static inline uint32_t add_bytes(uint32_t w, uint32_t k)
{
	return __uadd8(w, k);
}
#else
#define WORD_ADDS "portable"
static inline uint32_t add_bytes(uint32_t w, uint32_t k)
{
	return ((w & 0x7F7F7F7Fu) + (k & 0x7F7F7F7Fu)) ^ ((w ^ k) & 0x80808080u);
}
#endif

#define K4  0x04040404u
#define K8  0x08080808u
#define K12 0x0C0C0C0Cu
#define K16 0x10101010u

const char *linkst_word_adds(void)
{
	return WORD_ADDS;
}

/* Four bytes from b up, laid out byte by byte so the processor's byte
 * order does not matter. */
static uint32_t first_word(uint8_t b)
{
	const uint8_t first[4] = { b, (uint8_t)(b + 1u), (uint8_t)(b + 2u), (uint8_t)(b + 3u) };
	uint32_t w;

	memcpy(&w, first, sizeof(w));
	return w;
}

/* Sixteen bytes a pass, the four words each from the same one, so no add
 * waits on the one before it. */
void linkst_fill(uint8_t *out, size_t n, uint32_t seq)
{
	uint8_t b = (uint8_t)seq;
	size_t j = 0;

	while (j < n && ((uintptr_t)&out[j] & 3u) != 0u) {
		out[j++] = b++;
	}
	if (n - j >= 4u) {
		uint32_t w = first_word(b);

		while (n - j >= 16u) {
			const uint32_t w1 = add_bytes(w, K4);
			const uint32_t w2 = add_bytes(w, K8);
			const uint32_t w3 = add_bytes(w, K12);

			/* Four word stores, each straight to the buffer. */
			memcpy(&out[j], &w, 4u);
			memcpy(&out[j + 4u], &w1, 4u);
			memcpy(&out[j + 8u], &w2, 4u);
			memcpy(&out[j + 12u], &w3, 4u);
			w = add_bytes(w, K16);
			j += 16u;
		}
		while (n - j >= 4u) {
			memcpy(&out[j], &w, sizeof(w));
			w = add_bytes(w, K4);
			j += 4u;
		}
		b = (uint8_t)(seq + j);
	}
	while (j < n) {
		out[j++] = b++;
	}
}

size_t linkst_check(const uint8_t *d, size_t n, uint32_t seq)
{
	uint8_t b = (uint8_t)seq;
	size_t j = 0;

	while (j < n && ((uintptr_t)&d[j] & 3u) != 0u) {
		if (d[j] != b) {
			return j;
		}
		j++;
		b++;
	}
	if (n - j >= 4u) {
		uint32_t w = first_word(b);

		while (n - j >= 16u) {
			uint32_t g0;
			uint32_t g1;
			uint32_t g2;
			uint32_t g3;

			memcpy(&g0, &d[j], 4u);
			memcpy(&g1, &d[j + 4u], 4u);
			memcpy(&g2, &d[j + 8u], 4u);
			memcpy(&g3, &d[j + 12u], 4u);
			if (((g0 ^ w) | (g1 ^ add_bytes(w, K4)) | (g2 ^ add_bytes(w, K8)) |
			     (g3 ^ add_bytes(w, K12))) != 0u) {
				break;
			}
			w = add_bytes(w, K16);
			j += 16u;
		}
		while (n - j >= 4u) {
			uint32_t g;

			memcpy(&g, &d[j], sizeof(g));
			if (g != w) {
				break;
			}
			w = add_bytes(w, K4);
			j += 4u;
		}
		b = (uint8_t)(seq + j);
	}
	/* What is left, or the word that differed, a byte at a time, so the
	 * place returned is the byte's. */
	while (j < n) {
		if (d[j] != b) {
			return j;
		}
		j++;
		b++;
	}
	return n;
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

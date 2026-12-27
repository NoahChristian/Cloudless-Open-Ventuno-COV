/*
 * acqframe selftest - every shape a frame carries, read back the ordinary way.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * For every channel count, width and signedness, and every set count from
 * one to the most a frame carries, a frame is written the way the MCU writes
 * one and read the way every reader does: linkframe's parser, the chunk
 * header, acq_decode(). Each must give back every value and flag written,
 * with its samples, its flags and its end on word boundaries. Two frames
 * written back to back must both arrive, and one set past the most must be
 * refused. A converter's codes put by acqf_put_u16() must read back with
 * each set flagged by the rule it states.
 */

#include "acqframe.h"

#include <string.h>

#include "acq.h"
#include "linkframe.h"
#include "linkstream.h"

const char *acqf_selftest_failed_case = NULL;

#define CHECK(cond, name)                                       \
	do {                                                    \
		if (!(cond)) {                                  \
			if (acqf_selftest_failed_case == NULL) { \
				acqf_selftest_failed_case = (name); \
			}                                       \
			fails++;                                \
		}                                               \
	} while (0)

#define STREAM 3u

struct got {
	int frames;
	uint8_t type;
	uint16_t len;
	uint8_t payload[LINKF_MAX_PAYLOAD];
};

static int on_frame(void *ctx, uint8_t type, const uint8_t *payload, uint16_t len)
{
	struct got *g = ctx;

	g->frames++;
	g->type = type;
	g->len = len;
	memcpy(g->payload, payload, len);
	return 1;
}

/* A value for sample k of this width, both rails among the first two. */
static int32_t value(uint8_t width, uint8_t is_unsigned, uint32_t k)
{
	uint32_t mask = width == 4u ? 0xFFFFFFFFu : ((1u << (8u * width)) - 1u);
	uint32_t r = (k * 2654435761u) & mask;

	if (k == 0u) {
		r = is_unsigned != 0u ? 0u : (mask >> 1) + 1u;   /* the lowest */
	} else if (k == 1u) {
		r = is_unsigned != 0u ? mask : mask >> 1;        /* the highest */
	}
	if (is_unsigned != 0u || width == 4u) {
		return (int32_t)r;
	}
	return width == 2u ? (int32_t)(int16_t)(uint16_t)r : (int32_t)(int8_t)(uint8_t)r;
}

static void put(uint8_t *p, uint8_t width, int32_t v)
{
	uint32_t u = (uint32_t)v;

	for (uint8_t i = 0; i < width; i++) {
		p[i] = (uint8_t)(u >> (8u * i));
	}
}

static uint8_t flag_for(uint32_t i)
{
	return i % 5u == 3u ? ACQ_F_CLIPPED : ACQ_F_GOOD;
}

/* Write one frame as the MCU does, starting at `out`. */
static void write_frame(const struct acqf_plan *p, uint8_t *out, uint32_t seq, uint8_t is_unsigned)
{
	uint32_t count = (uint32_t)p->sets * p->channels;

	acqf_open(p, out, seq, 0x0102030405060708u + seq, 1000u + seq);
	for (uint32_t k = 0; k < count; k++) {
		put(&out[p->samples_at + k * p->width], p->width, value(p->width, is_unsigned, k));
	}
	for (uint32_t i = 0; i < p->sets; i++) {
		out[p->flags_at + i] = flag_for(i);
	}
	acqf_seal(p, out);
}

/* What a reader makes of the payload: 1 when every field and value is the
 * one written. */
static int read_back(const struct got *g, const struct acqf_plan *p, uint32_t seq,
		     uint8_t is_unsigned, struct acq_block *b)
{
	uint32_t count = (uint32_t)p->sets * p->channels;
	uint32_t s;

	if (g->type != LINKST_T_CHUNK || g->len != p->payload || g->payload[0] != STREAM) {
		return 0;
	}
	s = (uint32_t)g->payload[1] | ((uint32_t)g->payload[2] << 8) |
	    ((uint32_t)g->payload[3] << 16) | ((uint32_t)g->payload[4] << 24);
	if (s != seq || acq_decode(b, &g->payload[LINKST_HDR], g->len - LINKST_HDR) != ACQ_OK) {
		return 0;
	}
	if (b->t_start_us != 0x0102030405060708u + seq || b->interval_us != 1000u + seq ||
	    b->sets != p->sets || b->channels != p->channels || b->width != p->width ||
	    b->is_unsigned != is_unsigned) {
		return 0;
	}
	for (uint32_t k = 0; k < count; k++) {
		if (b->sample[k] != value(p->width, is_unsigned, k)) {
			return 0;
		}
	}
	for (uint32_t i = 0; i < p->sets; i++) {
		if (b->flag[i] != flag_for(i)) {
			return 0;
		}
	}
	return 1;
}

/* A 12-bit converter's code for sample k: both rails, the codes beside them
 * and one past the top at every seventh sample up to the 28th, so that with
 * up to seven channels each sits in a set of its own; every other code is
 * clear of the rails. */
static uint16_t code(uint32_t k)
{
	static const uint16_t edge[5] = { 0u, 1u, 4094u, 4095u, 4096u };

	if (k % 7u == 0u && k / 7u < 5u) {
		return edge[k / 7u];
	}
	return (uint16_t)(2u + ((k * 2654435761u) >> 20) % 4092u);
}

/* acqf_put_u16() from a converter's buffer, read back the ordinary way: 1
 * when every value and flag is right and the count of flagged sets too. */
static int put_case(uint8_t ch, uint16_t sets, uint8_t *out, struct got *g, struct acq_block *b)
{
	static uint16_t src[ACQ_MAX_SAMPLES];
	static uint8_t rxbuf[LINKF_MAX_FRAME];
	struct linkf_rx rx;
	struct acqf_plan p;
	int flagged = 0;
	int n;

	if (acqf_plan(&p, STREAM, ch, 2u, 1u, sets) != ACQ_OK) {
		return 0;
	}
	for (uint32_t k = 0; k < (uint32_t)sets * ch; k++) {
		src[k] = code(k);
	}
	memset(out, 0xEE, LINKF_MAX_FRAME);
	acqf_open(&p, out, 9u, 5000u, 300u);
	n = acqf_put_u16(&p, out, src, 0u, 4095u);
	acqf_seal(&p, out);
	memset(g, 0, sizeof(*g));
	linkf_rx_init(&rx, rxbuf, sizeof(rxbuf), on_frame, g);
	linkf_rx_feed(&rx, out, p.frame);
	if (g->frames != 1 || acq_decode(b, &g->payload[LINKST_HDR], g->len - LINKST_HDR) != ACQ_OK ||
	    b->sets != sets || b->channels != ch || b->width != 2u || b->is_unsigned != 1u) {
		return 0;
	}
	for (uint16_t i = 0; i < sets; i++) {
		uint8_t want = ACQ_F_GOOD;

		for (uint8_t c = 0; c < ch; c++) {
			uint16_t v = src[(uint32_t)i * ch + c];

			if (b->sample[(uint32_t)i * ch + c] != v) {
				return 0;
			}
			if (v == 0u || v >= 4095u) {
				want = ACQ_F_CLIPPED;
			}
		}
		if (b->flag[i] != want) {
			return 0;
		}
		flagged += want != ACQ_F_GOOD;
	}
	return n == flagged;
}

int acqf_selftest(void)
{
	static const uint8_t widths[3] = { 1u, 2u, 4u };
	static uint32_t words[2u * LINKF_MAX_FRAME / 4u];
	static uint8_t rxbuf[LINKF_MAX_FRAME];
	static struct got g;
	static struct acq_block b;
	uint8_t *out = (uint8_t *)words;
	struct linkf_rx rx;
	struct acqf_plan p;
	int shapes_ok = 1;
	int words_ok = 1;
	int form_ok = 1;
	int read_ok = 1;
	int fails = 0;

	acqf_selftest_failed_case = NULL;

	for (uint8_t ch = 1u; ch <= ACQ_MAX_CHANNELS; ch++) {
		for (int w = 0; w < 3; w++) {
			uint16_t most = acqf_max_sets(ch, widths[w]);

			shapes_ok = shapes_ok && most > 0u &&
				    acqf_plan(&p, STREAM, ch, widths[w], 0u, (uint16_t)(most + 1u)) ==
					    ACQ_E_FULL;
			for (uint8_t u = 0u; u <= (widths[w] == 4u ? 0u : 1u); u++) {
				for (uint16_t sets = 1u; sets <= most; sets++) {
					if (acqf_plan(&p, STREAM, ch, widths[w], u, sets) != ACQ_OK) {
						shapes_ok = 0;
						continue;
					}
					words_ok = words_ok && p.frame % 4u == 0u &&
						   p.samples_at % 4u == 0u && p.flags_at % 4u == 0u &&
						   p.frame <= LINKF_MAX_FRAME;
					/* The header the plan chose is the one linkframe
					 * would choose for this payload. */
					form_ok = form_ok && linkf_encoded_size(p.payload) == p.frame &&
						  (p.head == 4u) == (p.payload <= LINKF_SHORT_MAX);
					/* Old bytes everywhere first: open and seal must
					 * write every byte that is not a sample or flag. */
					memset(out, 0xEE, LINKF_MAX_FRAME);
					write_frame(&p, out, sets, u);
					memset(&g, 0, sizeof(g));
					linkf_rx_init(&rx, rxbuf, sizeof(rxbuf), on_frame, &g);
					linkf_rx_feed(&rx, out, p.frame);
					read_ok = read_ok && g.frames == 1 &&
						  read_back(&g, &p, sets, u, &b);
				}
			}
		}
	}
	CHECK(shapes_ok, "every shape has a most, every count up to it plans, one more is refused");
	CHECK(words_ok, "every frame is whole words, with its samples and flags on a word");
	CHECK(form_ok, "every frame's header is the one linkframe gives its payload");
	CHECK(read_ok, "every frame reads back through linkframe and acq_decode, every value");

	/* The two shapes the MCU sends, named so the notes can cite them. */
	CHECK(acqf_max_sets(1u, 2u) == 330u && acqf_plan(&p, STREAM, 1u, 2u, 1u, 330u) == ACQ_OK &&
	      p.frame == 1020u && p.samples_at == 28u,
	      "one channel of 16-bit samples: 330 sets in a 1020-byte frame");
	CHECK(acqf_max_sets(2u, 2u) == 198u && acqf_plan(&p, STREAM, 2u, 2u, 1u, 198u) == ACQ_OK &&
	      p.frame == 1020u && p.samples_at == 28u,
	      "two channels of 16-bit samples: 198 sets in a 1020-byte frame");

	/* Back to back, as frames are packed into one transfer. */
	acqf_plan(&p, STREAM, 2u, 2u, 1u, 198u);
	write_frame(&p, out, 7u, 1u);
	write_frame(&p, &out[p.frame], 8u, 1u);
	memset(&g, 0, sizeof(g));
	linkf_rx_init(&rx, rxbuf, sizeof(rxbuf), on_frame, &g);
	linkf_rx_feed(&rx, out, 2u * p.frame);
	CHECK(g.frames == 2 && read_back(&g, &p, 8u, 1u, &b),
	      "two frames back to back both arrive, the second intact");

	/* Straight from a converter's buffer, as the MCU fills a frame. */
	CHECK(put_case(1u, 330u, out, &g, &b) && put_case(2u, 198u, out, &g, &b),
	      "a converter's codes reach the frame, a set flagged when any code is at a rail");
	CHECK(put_case(3u, 11u, out, &g, &b) && put_case(7u, 5u, out, &g, &b),
	      "three or more channels, the general loop, flag a set by the same rule");
	CHECK(put_case(1u, 5u, out, &g, &b) && put_case(3u, 1u, out, &g, &b),
	      "an odd count of 16-bit samples still reads back, its round-up bytes zero");
	acqf_plan(&p, STREAM, 1u, 1u, 1u, 8u);
	CHECK(acqf_put_u16(&p, out, (const uint16_t *)words, 0u, 4095u) == -1,
	      "MUST REFUSE to put 16-bit codes in a block of 1-byte samples");
	acqf_plan(&p, STREAM, 1u, 2u, 0u, 8u);
	CHECK(acqf_put_u16(&p, out, (const uint16_t *)words, 0u, 4095u) == -1,
	      "MUST REFUSE to put unsigned codes in a block of signed samples");
	acqf_plan(&p, STREAM, 1u, 2u, 1u, 8u);
	CHECK(acqf_put_u16(&p, out, (const uint16_t *)words, 4095u, 4095u) == -1,
	      "MUST REFUSE a range with nothing inside it");

	CHECK(acqf_plan(&p, STREAM, 1u, 2u, 1u, 0u) == ACQ_E_ARG, "MUST REFUSE a block of no sets");
	CHECK(acqf_plan(&p, STREAM, ACQ_MAX_CHANNELS + 1u, 2u, 0u, 1u) == ACQ_E_ARG,
	      "MUST REFUSE more channels than a block holds");
	CHECK(acqf_plan(&p, STREAM, 1u, 4u, 1u, 1u) == ACQ_E_ARG,
	      "MUST REFUSE unsigned 4-byte samples");
	CHECK(acqf_plan(&p, STREAM, 1u, 3u, 0u, 1u) == ACQ_E_ARG, "MUST REFUSE a 3-byte width");
	return fails;
}

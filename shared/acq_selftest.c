/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * acq selftest - one case per invariant, and the refusals are the point.
 *
 * The four invariants in acq.h are each checked by a case that FAILS if the
 * obvious shortcut were taken instead:
 *
 *   1  measured interval     a block closed over a span different from the
 *                            nominal one must report the real span
 *   2  represented, not      a reconstructed set must still occupy its
 *      skipped              position, and be flagged
 *   3  rejected, not scaled  an implausible span must be refused AND its
 *                            time must appear in the gap total
 *   4  producer never waits  a put over an unread block must succeed and
 *                            count the loss
 *
 * Plus the one that protects the decoder: a block arriving from a different
 * version must not be able to make this build index past its own arrays.
 */

#include "acq.h"

#include <string.h>

const char *acq_selftest_failed_case = NULL;

#define CHECK(cond, name)                                      \
	do {                                                   \
		if (!(cond)) {                                 \
			if (acq_selftest_failed_case == NULL) { \
				acq_selftest_failed_case = (name); \
			}                                      \
			fails++;                               \
		}                                              \
	} while (0)

int acq_selftest(void)
{
	static struct acq_block b;
	static struct acq_block c;
	static struct acq_slot slot;
	static uint8_t wire[2048];
	struct acq_stats stats;
	struct acq_limits limits;
	struct acq_synth_cfg cfg;
	struct acq_source src;
	int32_t vals[ACQ_MAX_CHANNELS];
	size_t n;
	uint16_t i;
	int rc;
	int filled_seen;
	int fails = 0;

	acq_selftest_failed_case = NULL;

	memset(&stats, 0, sizeof(stats));
	limits.min_interval_us = 1000u;      /* 1 ms */
	limits.max_interval_us = 100000u;    /* 100 ms */

	/* ---- a block is built and closed ------------------------------- */
	CHECK(acq_begin(&b, 1000000u, 4u) == ACQ_OK, "begin accepts four channels");
	CHECK(acq_begin(&b, 0u, 0u) == ACQ_E_ARG, "MUST REFUSE zero channels");
	CHECK(acq_begin(&b, 0u, ACQ_MAX_CHANNELS + 1u) == ACQ_E_ARG,
	      "MUST REFUSE more channels than it can hold");

	acq_begin(&b, 1000000u, 2u);
	vals[0] = 100;
	vals[1] = -100;
	for (i = 0; i < 10u; i++) {
		CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_OK, "push accepts a set");
	}
	CHECK(b.sets == 10u, "ten sets were held");

	/* MUST REFUSE: past capacity. Silently dropping would make a short
	 * block look like a complete one. */
	acq_begin(&b, 0u, 1u);
	for (i = 0; i < acq_sets_for(1u, 4u); i++) {
		CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_OK,
		      "a block takes every set its bytes allow");
	}
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_E_FULL,
	      "MUST REFUSE a set past capacity");

	/* MUST REFUSE: past the byte bound with eight channels, where each set
	 * costs 33 bytes. One more set would make a block no frame carries. */
	CHECK(acq_begin(&b, 0u, ACQ_MAX_CHANNELS) == ACQ_OK,
	      "begin accepts the most channels");
	for (i = 0; i < acq_sets_for(ACQ_MAX_CHANNELS, 4u); i++) {
		CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_OK,
		      "an eight-channel block takes every set its bytes allow");
	}
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_E_FULL,
	      "MUST REFUSE a set past the byte bound");
	CHECK(acq_encode_pad(&b, 3u, wire, sizeof(wire), &n) == ACQ_OK &&
	      n <= ACQ_MAX_BYTES,
	      "a full eight-channel block fits one frame with the most padding");
	CHECK(acq_decode(&c, wire, n) == ACQ_OK && c.sets == b.sets &&
	      c.channels == ACQ_MAX_CHANNELS,
	      "a full eight-channel block round trips");
	/* A header claiming one set more, with bytes enough behind it, must be
	 * refused before anything is indexed. */
	acq_encode(&b, wire, sizeof(wire), &n);
	wire[12] = (uint8_t)(b.sets + 1u);
	wire[13] = 0u;
	CHECK(acq_decode(&c, wire, sizeof(wire)) == ACQ_E_ARG,
	      "MUST REFUSE a received block larger than one frame carries");

	/* ---- the bounds are exact -------------------------------------- */
	/* ACQ_MAX_SETS and ACQ_MAX_SAMPLES size the arrays, so a shape that
	 * could hold more than either would index past them. */
	CHECK(acq_sets_for(1u, 1u) == ACQ_MAX_SETS,
	      "ACQ_MAX_SETS is what one channel of one-byte samples holds");
	CHECK((uint32_t)acq_sets_for(ACQ_MAX_CHANNELS, 1u) * ACQ_MAX_CHANNELS ==
	      ACQ_MAX_SAMPLES,
	      "ACQ_MAX_SAMPLES is what eight channels of one-byte samples hold");
	{
		static const uint8_t widths[3] = { 1u, 2u, 4u };
		int within = 1;

		for (uint8_t ch = 1u; ch <= ACQ_MAX_CHANNELS; ch++) {
			for (int w = 0; w < 3; w++) {
				uint16_t s = acq_sets_for(ch, widths[w]);

				within = within && s > 0u && s <= ACQ_MAX_SETS &&
					 (uint32_t)s * ch <= ACQ_MAX_SAMPLES &&
					 acq_wire_size(s, ch, widths[w], 3u) <= ACQ_MAX_BYTES &&
					 acq_wire_size((uint16_t)(s + 1u), ch, widths[w], 3u) >
						 ACQ_MAX_BYTES;
			}
		}
		CHECK(within, "every shape's most sets fit, and one more does not");
	}
	/* A header claiming more samples than the arrays hold - 111 sets of
	 * eight one-byte samples - is refused on the count, whatever follows. */
	memset(wire, 0, sizeof(wire));
	wire[12] = 111u;
	wire[14] = ACQ_MAX_CHANNELS;
	wire[15] = acq_layout(1u, 0u, 0u);
	CHECK(acq_decode(&c, wire, sizeof(wire)) == ACQ_E_ARG,
	      "MUST REFUSE a received block past the sample bound");

	/* ---- sample widths and padding --------------------------------- */
	CHECK(acq_layout(4u, 0u, 0u) == 0x00u,
	      "4-byte signed samples with no padding are the original layout, 0");
	CHECK(acq_layout(2u, 1u, 3u) == 0x1Du, "the layout byte's fields are where acq.h says");
	CHECK(acq_layout(4u, 1u, 0u) == ACQ_L_INVALID, "MUST REFUSE unsigned 4-byte samples");
	CHECK(acq_layout(3u, 0u, 0u) == ACQ_L_INVALID, "MUST REFUSE a 3-byte width");
	CHECK(acq_layout(2u, 0u, 4u) == ACQ_L_INVALID, "MUST REFUSE four bytes of padding");
	CHECK(acq_begin_as(&b, 0u, 1u, 4u, 1u) == ACQ_E_ARG,
	      "MUST REFUSE to begin a block of unsigned 4-byte samples");
	CHECK(acq_begin_as(&b, 0u, 1u, 0u, 0u) == ACQ_E_ARG,
	      "MUST REFUSE to begin a block of no width");

	/* One channel of five unsigned 16-bit samples: 10 bytes, rounded to 12. */
	acq_begin_as(&b, 77u, 1u, 2u, 1u);
	{
		static const int32_t u16[5] = { 0, 1, 4095, 32768, 65535 };

		for (i = 0; i < 5u; i++) {
			CHECK(acq_push(&b, &u16[i], i == 2u ? ACQ_F_CLIPPED : ACQ_F_GOOD) == ACQ_OK,
			      "an unsigned 16-bit block takes 0 to 65535");
		}
		vals[0] = 65536;
		CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_E_RANGE && b.sets == 5u,
		      "MUST REFUSE 65536 in a 16-bit sample, adding nothing");
		vals[0] = -1;
		CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_E_RANGE && b.sets == 5u,
		      "MUST REFUSE a negative value in an unsigned sample");
		CHECK(acq_encode_pad(&b, 3u, wire, sizeof(wire), &n) == ACQ_OK &&
		      n == 16u + 3u + 12u + 5u,
		      "the encoding is header, padding, samples to a word, flags");
		CHECK(wire[15] == 0x1Du && wire[16] == 0u && wire[17] == 0u && wire[18] == 0u,
		      "the layout byte says what was written, and the padding is zero");
		CHECK(wire[19] == 0x00u && wire[20] == 0x00u && wire[27] == 0xFFu &&
		      wire[28] == 0xFFu && wire[29] == 0u && wire[30] == 0u,
		      "the samples follow the padding, little-endian, then zero to a word");
		CHECK(wire[33] == ACQ_F_CLIPPED, "the flags follow the samples' last word");
		CHECK(acq_decode(&c, wire, n) == ACQ_OK && c.width == 2u && c.is_unsigned == 1u &&
		      c.pad == 3u && c.sets == 5u &&
		      memcmp(c.sample, u16, sizeof(u16)) == 0 && c.flag[2] == ACQ_F_CLIPPED,
		      "an unsigned 16-bit block round trips, 65535 included");
		CHECK(acq_decode(&c, wire, n + 3u) == ACQ_OK,
		      "bytes after the flags are ignored");
		wire[17] = 1u;
		CHECK(acq_decode(&c, wire, n) == ACQ_E_ARG,
		      "MUST REFUSE padding that is not zero");
		wire[17] = 0u;
		wire[30] = 1u;
		CHECK(acq_decode(&c, wire, n) == ACQ_E_ARG,
		      "MUST REFUSE a sample word's spare bytes that are not zero");
		wire[30] = 0u;
		CHECK(acq_decode(&c, wire, n - 1u) == ACQ_E_ARG,
		      "MUST REFUSE a 16-bit block one byte short");
	}
	acq_begin_as(&b, 0u, 2u, 2u, 0u);
	vals[0] = -32768;
	vals[1] = 32767;
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_OK, "a signed 16-bit block takes its rails");
	vals[1] = 32768;
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_E_RANGE,
	      "MUST REFUSE 32768 in a signed 16-bit sample");
	CHECK(acq_encode(&b, wire, sizeof(wire), &n) == ACQ_OK &&
	      acq_decode(&c, wire, n) == ACQ_OK && c.is_unsigned == 0u &&
	      c.sample[0] == -32768 && c.sample[1] == 32767,
	      "a signed 16-bit block round trips its rails");
	acq_begin_as(&b, 0u, 3u, 1u, 0u);
	vals[0] = -128;
	vals[1] = 127;
	vals[2] = 0;
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_OK, "a signed 8-bit block takes its rails");
	vals[2] = 128;
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_E_RANGE,
	      "MUST REFUSE 128 in a signed 8-bit sample");
	CHECK(acq_encode_pad(&b, 1u, wire, sizeof(wire), &n) == ACQ_OK && n == 16u + 1u + 4u + 1u &&
	      acq_decode(&c, wire, n) == ACQ_OK && c.width == 1u && c.sample[0] == -128 &&
	      c.sample[1] == 127 && c.sample[2] == 0,
	      "a signed 8-bit block round trips its rails");
	acq_begin_as(&b, 0u, 1u, 1u, 1u);
	vals[0] = 255;
	CHECK(acq_push(&b, vals, ACQ_F_GOOD) == ACQ_OK && acq_encode(&b, wire, sizeof(wire), &n) ==
	      ACQ_OK && acq_decode(&c, wire, n) == ACQ_OK && c.sample[0] == 255,
	      "an unsigned 8-bit block round trips 255");
	/* A struct filled without acq_push() is checked by the encoder too. */
	c.width = 1u;
	c.is_unsigned = 1u;
	c.sample[0] = 256;
	CHECK(acq_encode(&c, wire, sizeof(wire), &n) == ACQ_E_RANGE,
	      "MUST REFUSE to encode a value its width cannot hold");
	wire[15] = 0x20u;
	CHECK(acq_decode(&c, wire, sizeof(wire)) == ACQ_E_ARG,
	      "MUST REFUSE a layout byte with a spare bit set");
	wire[15] = 0x03u;
	CHECK(acq_decode(&c, wire, sizeof(wire)) == ACQ_E_ARG,
	      "MUST REFUSE the width code no width has");
	wire[15] = ACQ_L_UNSIGNED;
	CHECK(acq_decode(&c, wire, sizeof(wire)) == ACQ_E_ARG,
	      "MUST REFUSE unsigned 4-byte samples");

	/* ---- INVARIANT 1: the interval is measured, not nominal -------- */
	/* The block is built as if 48 sets at 250 us (12 ms nominal), but
	 * closed over 13 ms. It must report 13, not 12. */
	acq_begin(&b, 1000000u, 1u);
	for (i = 0; i < 48u; i++) {
		acq_push(&b, vals, ACQ_F_GOOD);
	}
	rc = acq_close(&b, 1000000u + 13000u, &limits, &stats);
	CHECK(rc == ACQ_OK, "a plausible block closes");
	CHECK(b.interval_us == 13000u,
	      "INVARIANT 1: the block reports the MEASURED span, not the nominal one");
	CHECK(stats.blocks == 1u, "a closed block is counted");

	/* ---- INVARIANT 3: implausible spans are refused, not scaled ---- */
	memset(&stats, 0, sizeof(stats));
	acq_begin(&b, 1000000u, 1u);
	acq_push(&b, vals, ACQ_F_GOOD);
	rc = acq_close(&b, 1000000u + 500000u, &limits, &stats);  /* 500 ms */
	CHECK(rc == ACQ_E_INTERVAL,
	      "INVARIANT 3: MUST REFUSE a span past the upper bound");
	CHECK(b.interval_us == 0u,
	      "a refused block reports a zero interval, so a consumer dividing "
	      "by it gets an obvious error rather than a plausible rate");
	CHECK(stats.rejected == 1u, "a refusal is counted");
	CHECK(stats.gap_us == 500000u,
	      "INVARIANT 3: the refused time appears in the gap total");
	CHECK(stats.blocks == 0u, "a refused block is not counted as a block");

	/* too short, too */
	memset(&stats, 0, sizeof(stats));
	acq_begin(&b, 0u, 1u);
	acq_push(&b, vals, ACQ_F_GOOD);
	CHECK(acq_close(&b, 10u, &limits, &stats) == ACQ_E_INTERVAL,
	      "MUST REFUSE a span below the lower bound");
	CHECK(stats.gap_us == 10u, "the short refused time is also a gap");

	/* MUST REFUSE: time running backwards is not a small span */
	memset(&stats, 0, sizeof(stats));
	acq_begin(&b, 1000000u, 1u);
	acq_push(&b, vals, ACQ_F_GOOD);
	CHECK(acq_close(&b, 999999u, &limits, &stats) == ACQ_E_INTERVAL,
	      "MUST REFUSE a block whose end precedes its start");

	/* The same judgment without a struct, for blocks written into frames. */
	{
		uint32_t span = 7u;

		memset(&stats, 0, sizeof(stats));
		CHECK(acq_judge(1000000u, 1013000u, &limits, &stats, &span) == ACQ_OK &&
			      span == 13000u && stats.blocks == 1u,
		      "acq_judge passes a plausible span and reports it measured");
		CHECK(acq_judge(1000000u, 1500000u, &limits, &stats, &span) == ACQ_E_INTERVAL &&
			      span == 0u && stats.rejected == 1u && stats.gap_us == 500000u,
		      "acq_judge MUST REFUSE a span past the bound, and count its time as a gap");
		CHECK(acq_judge(1000000u, 999999u, &limits, &stats, &span) == ACQ_E_INTERVAL &&
			      span == 0u && stats.rejected == 2u,
		      "acq_judge MUST REFUSE time running backwards");
	}

	/* ---- the wire, round trip -------------------------------------- */
	acq_begin(&b, 0x1122334455667788u, 4u);
	for (i = 0; i < 48u; i++) {
		vals[0] = (int32_t)i;
		vals[1] = -(int32_t)i;
		vals[2] = (int32_t)i * 1000;
		vals[3] = -2147483647 + (int32_t)i;   /* near the negative rail */
		acq_push(&b, vals, (i == 7u) ? ACQ_F_FILLED : ACQ_F_GOOD);
	}
	acq_close(&b, 0x1122334455667788u + 12000u, &limits, &stats);

	CHECK(acq_encoded_size(&b) == 16u + 48u * 4u * 4u + 48u,
	      "the encoded size is header plus samples plus flags");
	CHECK(acq_encoded_size(&b) <= ACQ_MAX_BYTES,
	      "48 sets of four channels fit one frame");
	CHECK(acq_encode(&b, wire, sizeof(wire), &n) == ACQ_OK, "a block encodes");
	CHECK(acq_decode(&c, wire, n) == ACQ_OK, "and decodes");
	CHECK(c.t_start_us == b.t_start_us, "the 64-bit timestamp survives");
	CHECK(c.interval_us == b.interval_us, "the measured interval survives");
	CHECK(c.sets == b.sets && c.channels == b.channels, "the geometry survives");
	CHECK(memcmp(c.sample, b.sample, sizeof(int32_t) * 48u * 4u) == 0,
	      "every sample survives, including negative ones");
	CHECK(memcmp(c.flag, b.flag, 48u) == 0, "every provenance flag survives");

	/* MUST REFUSE: a buffer too small, rather than a partial block */
	CHECK(acq_encode(&b, wire, 8u, &n) == ACQ_E_NO_ROOM,
	      "MUST REFUSE to encode into a buffer that cannot hold the block");

	/* ---- the decoder must not trust the counts it is given --------- */
	/* A block from a different version could claim more than this build
	 * can hold. Trusting it would index past the arrays. */
	acq_encode(&b, wire, sizeof(wire), &n);
	wire[12] = 0xFFu;    /* sets = 65535 */
	wire[13] = 0xFFu;
	CHECK(acq_decode(&c, wire, n) == ACQ_E_ARG,
	      "MUST REFUSE a set count larger than this build can hold");

	acq_encode(&b, wire, sizeof(wire), &n);
	wire[14] = 99u;      /* channels = 99 */
	CHECK(acq_decode(&c, wire, n) == ACQ_E_ARG,
	      "MUST REFUSE a channel count larger than this build can hold");

	acq_encode(&b, wire, sizeof(wire), &n);
	CHECK(acq_decode(&c, wire, n - 1u) == ACQ_E_ARG,
	      "MUST REFUSE a block shorter than its own header claims");
	CHECK(acq_decode(&c, wire, 4u) == ACQ_E_ARG,
	      "MUST REFUSE a buffer too short to hold even a header");

	/* ---- INVARIANT 4: the producer never waits --------------------- */
	acq_slot_init(&slot);
	CHECK(acq_slot_take(&slot, &c) == 0, "an empty slot yields nothing");

	acq_begin(&b, 0u, 1u);
	acq_push(&b, vals, ACQ_F_GOOD);
	acq_slot_put(&slot, &b);
	CHECK(slot.overwritten == 0u, "the first put overwrites nothing");

	/* Put again without taking. This MUST succeed: if it blocked, the
	 * thread reading the converter would stop, the converter's buffer
	 * would overrun, and samples would be lost at the source with every
	 * timestamp after them shifted. */
	acq_slot_put(&slot, &b);
	CHECK(slot.overwritten == 1u,
	      "INVARIANT 4: a put over an unread block succeeds and counts the loss");
	acq_slot_put(&slot, &b);
	CHECK(slot.overwritten == 2u, "and keeps counting");

	CHECK(acq_slot_take(&slot, &c) == 1, "a full slot yields its block");
	CHECK(acq_slot_take(&slot, &c) == 0, "and is empty afterwards");

	/* ---- INVARIANT 2: the synthetic source represents gaps --------- */
	memset(&cfg, 0, sizeof(cfg));
	cfg.channels = 4u;
	cfg.sets_per_block = 48u;
	cfg.period_sets = 64u;
	cfg.amplitude = 1000000;
	cfg.fill_every = 16u;
	cfg.set_interval_us = 250u;

	src = acq_synth_source(&cfg);
	CHECK(src.start != NULL && src.fill != NULL, "the source is wired up");
	CHECK(src.start(src.ctx) == ACQ_OK, "the source starts");

	rc = src.fill(src.ctx, &b, 2000000u);
	CHECK(rc == 48, "the source fills a whole block");
	CHECK(b.channels == 4u, "with the configured channel count");

	filled_seen = 0;
	for (i = 0; i < b.sets; i++) {
		if ((b.flag[i] & ACQ_F_FILLED) != 0u) {
			filled_seen++;
		}
	}
	CHECK(filled_seen > 0,
	      "INVARIANT 2: a reconstructed set is present and flagged, so the "
	      "awkward path runs on every pass rather than only when something breaks");
	CHECK(b.sets == 48u,
	      "INVARIANT 2: a reconstructed set still OCCUPIES its position - the "
	      "block is full length, so consecutive samples stay consecutive in time");

	/* the counters see the filled sets when the block closes */
	memset(&stats, 0, sizeof(stats));
	acq_close(&b, 2000000u + 48u * 250u, &limits, &stats);
	CHECK(stats.filled_sets == (uint32_t)filled_seen,
	      "the filled sets are counted at close");

	/* the triangle is a known signal, so its range can be asserted */
	{
		int32_t lo = 2147483647;
		int32_t hi = -2147483648;
		size_t k;

		for (k = 0; k < (size_t)b.sets; k++) {
			int32_t v = b.sample[k * b.channels];

			if (v < lo) {
				lo = v;
			}
			if (v > hi) {
				hi = v;
			}
		}
		CHECK(hi <= cfg.amplitude && lo >= -cfg.amplitude,
		      "the synthetic signal stays inside its stated amplitude");
	}

	return fails;
}

/*
 * acq - implementation. See acq.h for the invariants.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "acq.h"

#include <string.h>

#define HDR_BYTES 16u
#define MAX_PAD   3u

/* ------------------------------------------------------------------ shape */

static int shape_ok(uint8_t channels, uint8_t width, uint8_t is_unsigned)
{
	return channels >= 1u && channels <= ACQ_MAX_CHANNELS &&
	       (width == 1u || width == 2u || width == 4u) &&
	       (is_unsigned == 0u || (is_unsigned == 1u && width != 4u));
}

/* Whether `v` survives the trip at this width and signedness unchanged. */
static int fits(int32_t v, uint8_t width, uint8_t is_unsigned)
{
	if (width == 4u) {
		return 1;
	}
	if (is_unsigned != 0u) {
		return v >= 0 && v <= (width == 2u ? 0xFFFF : 0xFF);
	}
	return width == 2u ? (v >= -32768 && v <= 32767) : (v >= -128 && v <= 127);
}

uint8_t acq_layout(uint8_t width, uint8_t is_unsigned, uint8_t pad)
{
	uint8_t code = width == 4u ? 0u : width == 2u ? 1u : 2u;

	if (!shape_ok(1u, width, is_unsigned) || pad > MAX_PAD) {
		return ACQ_L_INVALID;
	}
	return (uint8_t)(code | (is_unsigned != 0u ? ACQ_L_UNSIGNED : 0u) |
			 (pad << ACQ_L_PAD_SHIFT));
}

size_t acq_wire_size(uint16_t sets, uint8_t channels, uint8_t width, uint8_t pad)
{
	size_t s;

	if (!shape_ok(channels, width, 0u) || pad > MAX_PAD) {
		return 0u;
	}
	s = (size_t)sets * (size_t)channels * (size_t)width;
	return HDR_BYTES + pad + ((s + 3u) & ~(size_t)3u) + (size_t)sets;
}

uint16_t acq_sets_for(uint8_t channels, uint8_t width)
{
	size_t n;

	if (!shape_ok(channels, width, 0u)) {
		return 0u;
	}
	/* A set costs its samples and one flag. Rounding the samples up to a
	 * word only costs more, so this starts at or above the answer. */
	n = (ACQ_MAX_BYTES - HDR_BYTES - MAX_PAD) / ((size_t)channels * width + 1u);
	while (n > 0u && acq_wire_size((uint16_t)n, channels, width, MAX_PAD) > ACQ_MAX_BYTES) {
		n--;
	}
	return (uint16_t)n;
}

/* ------------------------------------------------------------------ block */

int acq_begin(struct acq_block *b, uint64_t t_start_us, uint8_t channels)
{
	return acq_begin_as(b, t_start_us, channels, 4u, 0u);
}

int acq_begin_as(struct acq_block *b, uint64_t t_start_us, uint8_t channels,
                 uint8_t width, uint8_t is_unsigned)
{
	if (b == NULL || !shape_ok(channels, width, is_unsigned)) {
		return ACQ_E_ARG;
	}
	/*
	 * The header only. Every reader of a block stops at `sets`, so samples
	 * and flags past it are never read; clearing them all was 832 bytes a
	 * block, where a one-channel block of 48 sets fills 256 of them.
	 * See docs/notes/shared/acq.md, "Starting a block".
	 */
	b->t_start_us = t_start_us;
	b->interval_us = 0u;
	b->sets = 0u;
	b->channels = channels;
	b->width = width;
	b->is_unsigned = is_unsigned;
	b->pad = 0u;
	return ACQ_OK;
}

int acq_push(struct acq_block *b, const int32_t *values, uint8_t flag)
{
	size_t base;
	size_t next;
	uint8_t c;

	if (b == NULL || values == NULL) {
		return ACQ_E_ARG;
	}
	next = acq_wire_size((uint16_t)(b->sets + 1u), b->channels, b->width, MAX_PAD);
	if (next == 0u) {
		return ACQ_E_ARG;
	}
	if (b->sets >= ACQ_MAX_SETS || next > ACQ_MAX_BYTES) {
		return ACQ_E_FULL;
	}
	for (c = 0; c < b->channels; c++) {
		if (!fits(values[c], b->width, b->is_unsigned)) {
			return ACQ_E_RANGE;
		}
	}

	base = (size_t)b->sets * (size_t)b->channels;
	for (c = 0; c < b->channels; c++) {
		b->sample[base + c] = values[c];
	}
	b->flag[b->sets] = flag;
	b->sets++;
	return ACQ_OK;
}

int acq_judge(uint64_t t_start_us, uint64_t t_end_us, const struct acq_limits *limits,
              struct acq_stats *stats, uint32_t *interval_us)
{
	uint64_t span;

	if (limits == NULL || interval_us == NULL) {
		return ACQ_E_ARG;
	}
	*interval_us = 0;
	if (t_end_us < t_start_us) {
		/* Time went backwards. Refusing is the only honest answer: a
		 * negative span is not a small span. */
		if (stats != NULL) {
			stats->rejected++;
		}
		return ACQ_E_INTERVAL;
	}

	span = t_end_us - t_start_us;

	/*
	 * INVARIANT 3. Outside the bounds, the block is refused and its time
	 * is added to gap_us.
	 *
	 * Scaling it would invent samples at positions nothing was measured
	 * at. Dropping it quietly is the one that does real damage: a consumer
	 * integrating these blocks - energy, charge, a count of events - would
	 * produce a total short by whatever happened during the missing span,
	 * with nothing in its output saying so. The reader of that total sees
	 * a lower load, not an incomplete measurement, and has no way to tell
	 * the difference. gap_us is what lets them tell.
	 */
	if (span < (uint64_t)limits->min_interval_us ||
	    span > (uint64_t)limits->max_interval_us) {
		if (stats != NULL) {
			stats->rejected++;
			stats->gap_us += span;
		}
		return ACQ_E_INTERVAL;
	}

	/* INVARIANT 1. The span that happened, from a counter the caller read,
	 * never the span that was intended. */
	*interval_us = (uint32_t)span;
	if (stats != NULL) {
		stats->blocks++;
	}
	return ACQ_OK;
}

int acq_close(struct acq_block *b, uint64_t t_end_us,
              const struct acq_limits *limits, struct acq_stats *stats)
{
	uint16_t i;
	int r;

	if (b == NULL || limits == NULL) {
		return ACQ_E_ARG;
	}
	r = acq_judge(b->t_start_us, t_end_us, limits, stats, &b->interval_us);
	if (r == ACQ_OK && stats != NULL) {
		for (i = 0; i < b->sets; i++) {
			if ((b->flag[i] & ACQ_F_FILLED) != 0u) {
				stats->filled_sets++;
			}
		}
	}
	return r;
}

/* --------------------------------------------------------------- the wire */

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xFFu);
	p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xFFu);
	p[1] = (uint8_t)((v >> 8) & 0xFFu);
	p[2] = (uint8_t)((v >> 16) & 0xFFu);
	p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void put64(uint8_t *p, uint64_t v)
{
	put32(p, (uint32_t)(v & 0xFFFFFFFFu));
	put32(p + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFu));
}

static uint16_t get16(const uint8_t *p)
{
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get64(const uint8_t *p)
{
	return (uint64_t)get32(p) | ((uint64_t)get32(p + 4) << 32);
}

size_t acq_encoded_size(const struct acq_block *b)
{
	if (b == NULL) {
		return 0;
	}
	return acq_wire_size(b->sets, b->channels, b->width, 0u);
}

int acq_encode(const struct acq_block *b, uint8_t *out, size_t cap, size_t *len)
{
	return acq_encode_pad(b, 0u, out, cap, len);
}

int acq_encode_pad(const struct acq_block *b, uint8_t pad, uint8_t *out, size_t cap,
                   size_t *len)
{
	size_t need;
	size_t n = 0;
	size_t count;
	size_t i;
	uint8_t layout;

	if (b == NULL || out == NULL) {
		return ACQ_E_ARG;
	}
	layout = acq_layout(b->width, b->is_unsigned, pad);
	need = acq_wire_size(b->sets, b->channels, b->width, pad);
	if (layout == ACQ_L_INVALID || need == 0u || need > ACQ_MAX_BYTES ||
	    b->sets > ACQ_MAX_SETS || !shape_ok(b->channels, b->width, b->is_unsigned)) {
		return ACQ_E_ARG;
	}
	count = (size_t)b->sets * (size_t)b->channels;
	/* Checked here as well as in acq_push(), for a block filled some other
	 * way: a value is refused before any byte is written, never cut down. */
	for (i = 0; i < count; i++) {
		if (!fits(b->sample[i], b->width, b->is_unsigned)) {
			return ACQ_E_RANGE;
		}
	}
	if (cap < need) {
		return ACQ_E_NO_ROOM;
	}

	put64(&out[0], b->t_start_us);
	put32(&out[8], b->interval_us);
	put16(&out[12], b->sets);
	out[14] = b->channels;
	out[15] = layout;
	n = HDR_BYTES;
	for (i = 0; i < pad; i++) {
		out[n++] = 0u;
	}

	for (i = 0; i < count; i++) {
		if (b->width == 4u) {
			put32(&out[n], (uint32_t)b->sample[i]);
		} else if (b->width == 2u) {
			put16(&out[n], (uint16_t)b->sample[i]);
		} else {
			out[n] = (uint8_t)b->sample[i];
		}
		n += b->width;
	}
	while ((n - HDR_BYTES - pad) % 4u != 0u) {
		out[n++] = 0u;
	}
	for (i = 0; i < (size_t)b->sets; i++) {
		out[n++] = b->flag[i];
	}

	if (len != NULL) {
		*len = n;
	}
	return ACQ_OK;
}

int acq_decode(struct acq_block *b, const uint8_t *in, size_t len)
{
	uint16_t sets;
	uint8_t channels;
	uint8_t layout;
	uint8_t width;
	uint8_t is_unsigned;
	uint8_t pad;
	size_t need;
	size_t count;
	size_t i;
	size_t n;

	if (b == NULL || in == NULL || len < HDR_BYTES) {
		return ACQ_E_ARG;
	}

	sets = get16(&in[12]);
	channels = in[14];
	layout = in[15];

	/*
	 * EVERY FIELD HERE IS INPUT, INCLUDING THE COUNTS. A block arrives
	 * over a link from something that may be a different version, so the
	 * counts are checked against what this build can hold BEFORE they are
	 * used to index anything. A length trusted without a bound is not a
	 * length, it is an instruction.
	 *
	 * A layout this build does not know is refused rather than read as the
	 * nearest one it does: read at the wrong width, every sample after the
	 * first is a different number.
	 */
	if ((layout & ~ACQ_L_KNOWN) != 0u || (layout & ACQ_L_WIDTH) == 3u) {
		return ACQ_E_ARG;
	}
	width = (uint8_t)(4u >> (layout & ACQ_L_WIDTH));
	is_unsigned = (layout & ACQ_L_UNSIGNED) != 0u ? 1u : 0u;
	pad = (uint8_t)((layout & ACQ_L_PAD) >> ACQ_L_PAD_SHIFT);
	if (!shape_ok(channels, width, is_unsigned)) {
		return ACQ_E_ARG;
	}
	if (sets > ACQ_MAX_SETS ||
	    (size_t)sets * (size_t)channels > ACQ_MAX_SAMPLES) {
		return ACQ_E_ARG;
	}
	need = acq_wire_size(sets, channels, width, pad);
	if (need > ACQ_MAX_BYTES || len < need) {
		return ACQ_E_ARG;
	}
	count = (size_t)sets * (size_t)channels;
	/* The padding must be zero. A writer that put its samples somewhere
	 * other than where its layout byte says shows up here as bytes that are
	 * not, rather than as samples shifted by a byte. */
	for (i = HDR_BYTES; i < HDR_BYTES + pad; i++) {
		if (in[i] != 0u) {
			return ACQ_E_ARG;
		}
	}
	for (i = HDR_BYTES + pad + count * width; i < need - sets; i++) {
		if (in[i] != 0u) {
			return ACQ_E_ARG;
		}
	}

	/* The header only, as in acq_begin_as(): nothing reads past `sets`. */
	b->t_start_us = get64(&in[0]);
	b->interval_us = get32(&in[8]);
	b->sets = sets;
	b->channels = channels;
	b->width = width;
	b->is_unsigned = is_unsigned;
	b->pad = pad;

	n = HDR_BYTES + pad;
	for (i = 0; i < count; i++) {
		if (width == 4u) {
			b->sample[i] = (int32_t)get32(&in[n]);
		} else if (width == 2u) {
			uint16_t v = get16(&in[n]);

			b->sample[i] = is_unsigned != 0u ? (int32_t)v : (int32_t)(int16_t)v;
		} else {
			b->sample[i] = is_unsigned != 0u ? (int32_t)in[n] : (int32_t)(int8_t)in[n];
		}
		n += width;
	}
	n = need - sets;
	for (i = 0; i < (size_t)sets; i++) {
		b->flag[i] = in[n++];
	}
	return ACQ_OK;
}

/* ------------------------------------------------------- the depth-one slot */

void acq_slot_init(struct acq_slot *s)
{
	if (s != NULL) {
		memset(s, 0, sizeof(*s));
	}
}

void acq_slot_put(struct acq_slot *s, const struct acq_block *b)
{
	if (s == NULL || b == NULL) {
		return;
	}
	/*
	 * INVARIANT 4. Never fails, never waits.
	 *
	 * The asymmetry is the argument. Blocking here would stall the thread
	 * reading the converter, so the converter's own buffer overruns and
	 * samples are lost AT THE SOURCE - unrecoverably, and the timestamps
	 * of everything after shift by however long the consumer took.
	 * Overwriting loses one already-captured block instead, which the
	 * counter below reports and a consumer can account for.
	 */
	if (s->full) {
		s->overwritten++;
	}
	s->blk = *b;
	s->full = 1;
}

int acq_slot_take(struct acq_slot *s, struct acq_block *out)
{
	if (s == NULL || out == NULL || !s->full) {
		return 0;
	}
	*out = s->blk;
	s->full = 0;
	return 1;
}

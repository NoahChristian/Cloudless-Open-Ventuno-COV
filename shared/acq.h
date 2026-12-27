/*
 * acq - the acquisition seam: blocks of samples, and what is true about them.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * A block says enough about itself that a consumer never asks the producer.
 * 1. THE INTERVAL IS MEASURED, NOT NOMINAL: the span taken from a counter.
 * 2. A MISSING CONVERSION IS REPRESENTED, NOT SKIPPED: every position has a
 *    sample and a provenance flag, so consecutive samples are consecutive.
 * 3. AN IMPLAUSIBLE INTERVAL IS REJECTED, NOT SCALED: it is refused and its
 *    time added to a visible gap total.
 * 4. THE PRODUCER NEVER WAITS FOR THE CONSUMER: a depth-one slot overwrites
 *    and counts what it overwrote.
 * Anything with memory - a filter, an integrator, a running statistic - is
 * computed where the samples are produced; only its result crosses the slot.
 * No allocation, no clock, no input or output: time arrives as an argument.
 * See docs/notes/shared/acq.md, "The seam and its four invariants".
 */

#ifndef ACQ_H
#define ACQ_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SIZED TO FIT ONE FRAME. A frame's payload is at most LINKF_MAX_PAYLOAD
 * (1016 bytes) and a stream chunk's header takes 5 of them, so a block's
 * whole encoding is at most ACQ_MAX_BYTES.
 *
 * THE BOUND IS ON BYTES. A block is full when one more set would take its
 * encoding past ACQ_MAX_BYTES with the most padding, so every block that can
 * be built fits one frame whatever its shape and sample width. ACQ_MAX_SETS
 * and ACQ_MAX_SAMPLES are the most that bound allows - one-byte samples on
 * one channel, and on eight - and the selftest checks both are exact.
 * See docs/notes/shared/acq.md, "Block sizing".
 */
#define ACQ_MAX_BYTES    1011u
#define ACQ_MAX_CHANNELS 8u
#define ACQ_MAX_SETS     496u
#define ACQ_MAX_SAMPLES  880u

/*
 * THE LAYOUT BYTE, the header's last. Every field zero is the layout blocks
 * had before the byte was used - 4-byte signed samples straight after the
 * header - so those blocks decode as they always did.
 *
 *   bits 0-1  sample width: 0 = 4 bytes, 1 = 2 bytes, 2 = 1 byte; 3 refused
 *   bit  2    the samples are unsigned; refused with 4-byte samples
 *   bits 3-4  zero bytes between the header and the first sample
 *   bits 5-7  zero; a block that sets one is refused
 *
 * The padding lets a writer put the first sample on a word boundary wherever
 * the block lands in its buffer, and copy the samples a word at a time.
 * See docs/notes/shared/acq.md, "Sample width and alignment".
 */
#define ACQ_L_WIDTH     0x03u
#define ACQ_L_UNSIGNED  0x04u
#define ACQ_L_PAD       0x18u
#define ACQ_L_PAD_SHIFT 3u
#define ACQ_L_KNOWN     0x1Fu
#define ACQ_L_INVALID   0xFFu   /* what acq_layout() returns for no layout */

/* One flag per SAMPLE SET, not per channel: the converter this is built for
 * samples all channels simultaneously, so a conversion is good or bad for the
 * whole set. A multiplexed front end would need per-channel flags and a
 * format change, which the layout byte's three spare bits leave room for. */
#define ACQ_F_GOOD     0x00u
#define ACQ_F_FILLED   0x01u  /* reconstructed, NOT acquired */
#define ACQ_F_CLIPPED  0x02u  /* at or beyond the converter's range */
#define ACQ_F_SUSPECT  0x04u  /* acquired, but the frame check failed */

struct acq_block {
	uint64_t t_start_us;   /* when the first set in this block was taken */
	uint32_t interval_us;  /* MEASURED span of the block; see invariant 1 */
	uint16_t sets;         /* sample sets held */
	uint8_t  channels;
	uint8_t  width;        /* bytes a sample takes on the wire: 1, 2 or 4 */
	uint8_t  is_unsigned;  /* 1: unsigned on the wire; widths 1 and 2 only */
	uint8_t  pad;          /* as decoded; an encoder writes the pad it is given */
	int32_t  sample[ACQ_MAX_SAMPLES];
	uint8_t  flag[ACQ_MAX_SETS];
};

/* Counters a consumer can read to find out what it is not being told. */
struct acq_stats {
	uint32_t blocks;           /* closed and plausible */
	uint32_t rejected;         /* closed and refused on interval grounds */
	uint64_t gap_us;           /* time inside rejected blocks; see invariant 3 */
	uint32_t filled_sets;      /* positions represented but not acquired */
	uint32_t overwritten;      /* blocks a slow consumer never saw */
};

/* Bounds on a plausible block span. A block outside these is refused. */
struct acq_limits {
	uint32_t min_interval_us;
	uint32_t max_interval_us;
};

/* ------------------------------------------------------------------ block */

#define ACQ_OK            0
#define ACQ_E_ARG       (-1)
#define ACQ_E_FULL      (-2)
#define ACQ_E_INTERVAL  (-3)   /* refused: outside the plausible bounds */
#define ACQ_E_NO_ROOM   (-4)
#define ACQ_E_RANGE     (-5)   /* a value the block's sample width cannot hold */

/* Begin a block of 4-byte signed samples. channels must be
 * 1..ACQ_MAX_CHANNELS. */
int acq_begin(struct acq_block *b, uint64_t t_start_us, uint8_t channels);

/* Begin a block whose samples take `width` bytes on the wire - 1, 2 or 4 -
 * and are unsigned when is_unsigned is 1, which widths 1 and 2 allow. */
int acq_begin_as(struct acq_block *b, uint64_t t_start_us, uint8_t channels,
                 uint8_t width, uint8_t is_unsigned);

/*
 * Add one sample set. `values` holds `channels` samples; `flag` is its
 * provenance.
 *
 * There is no way to add a set WITHOUT a flag, on purpose. An interface that
 * let a caller omit provenance would be an interface whose callers omit it.
 *
 * A value the block's width cannot hold is refused with ACQ_E_RANGE and the
 * set is not added: an encoder that cut it down to fit would send a
 * different number with nothing to say so.
 */
int acq_push(struct acq_block *b, const int32_t *values, uint8_t flag);

/*
 * Close a block at t_end_us and judge it.
 *
 * Returns ACQ_OK and fills in the measured interval, or ACQ_E_INTERVAL when
 * the span is outside the limits - in which case the block is NOT usable and
 * its time has been added to stats->gap_us. The caller must not treat a
 * refused block as data.
 */
int acq_close(struct acq_block *b, uint64_t t_end_us,
              const struct acq_limits *limits, struct acq_stats *stats);

/*
 * acq_close()'s judgment, for a block that is not in a struct acq_block: a
 * producer that writes its blocks straight into frames (shared/acqframe.h).
 * The same limits and counts; the measured span goes to *interval_us, and
 * is 0 when the block is refused.
 */
int acq_judge(uint64_t t_start_us, uint64_t t_end_us, const struct acq_limits *limits,
              struct acq_stats *stats, uint32_t *interval_us);

/* --------------------------------------------------------------- the wire */

/*
 * Serialize for the link. Little-endian throughout, matching the frame layer.
 *
 *   t_start_us  u64    interval_us u32    sets u16
 *   channels    u8     layout      u8
 *   pad         0 to 3 zero bytes, as the layout byte says
 *   sample      sets x channels at the layout's width, interleaved by set,
 *               then zero bytes to a multiple of four
 *   flag        u8 x sets
 *
 * A reader ignores bytes after the flags, so a writer may add some to start
 * the next frame on a word boundary.
 */

/* The layout byte for this width, signedness and padding, or ACQ_L_INVALID. */
uint8_t acq_layout(uint8_t width, uint8_t is_unsigned, uint8_t pad);

/* The bytes a block of this shape encodes to with `pad`. 0 for a shape no
 * block may have. */
size_t acq_wire_size(uint16_t sets, uint8_t channels, uint8_t width, uint8_t pad);

/* The most sets a block of this shape holds; 0 for a shape no block may
 * have. */
uint16_t acq_sets_for(uint8_t channels, uint8_t width);

/* acq_encode() writes no padding; acq_encode_pad() writes `pad` bytes of it.
 * acq_encoded_size() is the size without. */
size_t acq_encoded_size(const struct acq_block *b);
int acq_encode(const struct acq_block *b, uint8_t *out, size_t cap, size_t *len);
int acq_encode_pad(const struct acq_block *b, uint8_t pad, uint8_t *out, size_t cap,
                   size_t *len);
int acq_decode(struct acq_block *b, const uint8_t *in, size_t len);

/* ------------------------------------------------- the depth-one slot */

/*
 * One block, latest wins. See invariant 4.
 *
 * acq_slot_put NEVER FAILS and never waits. That is the contract: the
 * acquisition path must not be able to block on a consumer, so a put over an
 * unread block replaces it and increments a counter. Losing an intermediate
 * block and saying so is correct; stalling the converter is not.
 */
struct acq_slot {
	struct acq_block blk;
	int full;
	uint32_t overwritten;
};

void acq_slot_init(struct acq_slot *s);
void acq_slot_put(struct acq_slot *s, const struct acq_block *b);
int acq_slot_take(struct acq_slot *s, struct acq_block *out);

/* ------------------------------------------------------------ the source */

/*
 * What a converter looks like from above. A later project replaces the
 * implementation; nothing above this line changes.
 *
 * fill() returns the number of sets written, or a negative ACQ_E_*. It is
 * handed the block to fill rather than returning one, so the caller owns the
 * memory and this stays allocation-free.
 */
struct acq_source {
	const char *name;
	int (*start)(void *ctx);
	int (*fill)(void *ctx, struct acq_block *b, uint64_t now_us);
	void *ctx;
};

/*
 * A synthetic source, so everything above the seam can be exercised before a
 * converter exists - and afterwards, when a test needs a signal whose answer
 * is already known.
 *
 * It generates a triangle so that a consumer's arithmetic can be checked
 * against a closed form, and injects a filled set every `fill_every` sets
 * (0 to never) so the represented-not-skipped path is exercised by default
 * rather than only when something breaks.
 */
struct acq_synth_cfg {
	uint8_t channels;
	uint16_t sets_per_block;
	uint32_t period_sets;    /* triangle period, in sample sets */
	int32_t amplitude;
	uint16_t fill_every;     /* inject a FILLED set this often; 0 = never */
	uint32_t set_interval_us;
};

void acq_synth_init(struct acq_synth_cfg *cfg);
struct acq_source acq_synth_source(struct acq_synth_cfg *cfg);

int acq_selftest(void);
extern const char *acq_selftest_failed_case;

#ifdef __cplusplus
}
#endif

#endif /* ACQ_H */

/*
 * acqframe - a block written straight into the frame it travels in.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * For a converter whose direct memory access (DMA) buffer already holds its
 * samples as the wire carries them. acqf_open() writes every byte of the
 * frame but the samples and flags; the caller copies its samples to
 * `samples_at` and writes its flags at `flags_at`; acqf_seal() writes the
 * zero bytes and the check field. The result is an ordinary frame, which
 * linkframe, linkstream and acq_decode() read as any other.
 *
 * WORDS, WHEREVER THE FRAMES FALL. The first sample and first flag sit on a
 * word from the frame's first byte, and every frame is whole words, so
 * frames written back to back from a word all keep their samples on one.
 * See docs/notes/shared/acqframe.md.
 *
 * Platform-free standard C: no clock, no allocation, no input or output.
 */

#ifndef ACQFRAME_H
#define ACQFRAME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct acqf_plan {
	uint16_t frame;         /* bytes in the whole frame, a multiple of four */
	uint16_t payload;       /* the frame's payload: chunk header and block */
	uint16_t samples_at;    /* the first sample, from the frame's first byte */
	uint16_t sample_bytes;  /* sets x channels x width */
	uint16_t flags_at;      /* the first flag */
	uint16_t sets;
	uint8_t channels;
	uint8_t width;
	uint8_t layout;         /* the block's layout byte, shared/acq.h */
	uint8_t head;           /* the frame's header: 4 bytes, or 6 past 254 */
	uint8_t stream;
};

/*
 * The plan for frames carrying blocks of this shape. ACQ_OK; ACQ_E_ARG for a
 * shape no block may have, or no sets; ACQ_E_FULL for more sets than one
 * frame carries.
 */
int acqf_plan(struct acqf_plan *p, uint8_t stream, uint8_t channels, uint8_t width,
              uint8_t is_unsigned, uint16_t sets);

/* The most sets of this shape one frame carries; 0 for a shape no block may
 * have. */
uint16_t acqf_max_sets(uint8_t channels, uint8_t width);

/* Every byte before the samples: the frame's header, the chunk header with
 * `seq`, the block's header and its padding. */
void acqf_open(const struct acqf_plan *p, uint8_t *out, uint32_t seq,
               uint64_t t_start_us, uint32_t interval_us);

/* The samples and flags of a plan of unsigned 2-byte samples, from `src`:
 * sets x channels values interleaved by set, as a converter's buffer holds
 * them. A set's flag is ACQ_F_CLIPPED when any of its values is at or below
 * `lo` or at or above `hi`, else ACQ_F_GOOD. Returns the sets flagged, or -1
 * for a plan of another layout or `lo` not below `hi`. */
int acqf_put_u16(const struct acqf_plan *p, uint8_t *out, const uint16_t *src,
                 uint16_t lo, uint16_t hi);

/* Every byte after the flags, and the zero bytes between the samples and the
 * flags, then the check field over the whole frame. Call it once the samples
 * and flags are in place: the check covers them. */
void acqf_seal(const struct acqf_plan *p, uint8_t *out);

int acqf_selftest(void);
extern const char *acqf_selftest_failed_case;

#ifdef __cplusplus
}
#endif

#endif /* ACQFRAME_H */

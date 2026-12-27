/*
 * acqframe - implementation. See acqframe.h.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "acqframe.h"

#include <string.h>

#include "acq.h"
#include "linkframe.h"
#include "linkstream.h"

#define BLOCK_HDR 16u
#define CHECK_BYTES 2u

static void le16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xFFu);
	p[1] = (uint8_t)(v >> 8);
}

static void le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xFFu);
	p[1] = (uint8_t)((v >> 8) & 0xFFu);
	p[2] = (uint8_t)((v >> 16) & 0xFFu);
	p[3] = (uint8_t)(v >> 24);
}

/*
 * One header size's layout: the padding that puts the first sample on a word
 * from the frame's start, and the payload with enough zero bytes after the
 * flags to make the frame a multiple of four.
 */
static void lay(uint8_t head, size_t rounded, uint16_t sets, uint8_t *pad, size_t *payload)
{
	size_t body;

	*pad = (uint8_t)((4u - ((head + LINKST_HDR + BLOCK_HDR) & 3u)) & 3u);
	body = LINKST_HDR + BLOCK_HDR + *pad + rounded + sets;
	*payload = body + ((4u - ((head + body + CHECK_BYTES) & 3u)) & 3u);
}

int acqf_plan(struct acqf_plan *p, uint8_t stream, uint8_t channels, uint8_t width,
              uint8_t is_unsigned, uint16_t sets)
{
	size_t samples;
	size_t rounded;
	size_t payload;
	uint8_t head = 4u;
	uint8_t pad;

	if (p == NULL || sets == 0u || acq_wire_size(sets, channels, width, 0u) == 0u ||
	    acq_layout(width, is_unsigned, 0u) == ACQ_L_INVALID) {
		return ACQ_E_ARG;
	}
	samples = (size_t)sets * channels * width;
	rounded = (samples + 3u) & ~(size_t)3u;
	/*
	 * linkframe gives a payload of up to LINKF_SHORT_MAX a 4-byte header and
	 * anything longer a 6-byte one. The long header moves everything after
	 * it by two bytes, so its padding differs, and its payload can come out
	 * short enough for the short header; four more zero bytes at a time take
	 * it past, keeping the frame a multiple of four.
	 */
	lay(head, rounded, sets, &pad, &payload);
	if (payload > LINKF_SHORT_MAX) {
		head = 6u;
		lay(head, rounded, sets, &pad, &payload);
		while (payload <= LINKF_SHORT_MAX) {
			payload += 4u;
		}
	}
	if (payload > LINKF_MAX_PAYLOAD || sets > ACQ_MAX_SETS ||
	    (size_t)sets * channels > ACQ_MAX_SAMPLES) {
		return ACQ_E_FULL;
	}
	p->frame = (uint16_t)(head + payload + CHECK_BYTES);
	p->payload = (uint16_t)payload;
	p->samples_at = (uint16_t)(head + LINKST_HDR + BLOCK_HDR + pad);
	p->sample_bytes = (uint16_t)samples;
	p->flags_at = (uint16_t)(p->samples_at + rounded);
	p->sets = sets;
	p->channels = channels;
	p->width = width;
	p->layout = acq_layout(width, is_unsigned, pad);
	p->head = head;
	p->stream = stream;
	return ACQ_OK;
}

uint16_t acqf_max_sets(uint8_t channels, uint8_t width)
{
	struct acqf_plan p;
	size_t n;

	if (acq_wire_size(1u, channels, width, 0u) == 0u) {
		return 0u;
	}
	/* A set costs its samples and one flag; padding only costs more, so this
	 * starts at or above the answer. */
	n = (LINKF_MAX_PAYLOAD - LINKST_HDR - BLOCK_HDR) / ((size_t)channels * width + 1u);
	while (n > 0u && acqf_plan(&p, 0u, channels, width, 0u, (uint16_t)n) != ACQ_OK) {
		n--;
	}
	return (uint16_t)n;
}

void acqf_open(const struct acqf_plan *p, uint8_t *out, uint32_t seq,
               uint64_t t_start_us, uint32_t interval_us)
{
	uint8_t *chunk = &out[p->head];
	uint8_t *blk = &chunk[LINKST_HDR];

	out[0] = LINKF_SYNC0;
	out[1] = LINKF_SYNC1;
	out[2] = LINKST_T_CHUNK;
	if (p->head == 4u) {
		out[3] = (uint8_t)p->payload;
	} else {
		out[3] = (uint8_t)LINKF_LEN_ESCAPE;
		le16(&out[4], p->payload);
	}
	chunk[0] = p->stream;
	le32(&chunk[1], seq);
	le32(&blk[0], (uint32_t)(t_start_us & 0xFFFFFFFFu));
	le32(&blk[4], (uint32_t)(t_start_us >> 32));
	le32(&blk[8], interval_us);
	le16(&blk[12], p->sets);
	blk[14] = p->channels;
	blk[15] = p->layout;
	memset(&blk[BLOCK_HDR], 0, (size_t)(&out[p->samples_at] - &blk[BLOCK_HDR]));
}

static int little_endian(void)
{
	const uint16_t one = 1u;
	uint8_t first;

	memcpy(&first, &one, 1u);
	return first == 1u;
}

int acqf_put_u16(const struct acqf_plan *p, uint8_t *out, const uint16_t *src,
                 uint16_t lo, uint16_t hi)
{
	uint8_t *s = &out[p->samples_at];
	uint8_t *f = &out[p->flags_at];
	size_t n = (size_t)p->sets * p->channels;
	uint16_t inside;
	int flagged = 0;

	if (p->width != 2u || (p->layout & ACQ_L_UNSIGNED) == 0u || lo >= hi) {
		return -1;
	}
	if (little_endian()) {
		memcpy(s, src, n * 2u);
	} else {
		for (size_t i = 0; i < n; i++) {
			le16(&s[2u * i], src[i]);
		}
	}
	/* v is strictly between lo and hi exactly when v - lo - 1, in 16 bits,
	 * is below hi - lo - 1: one comparison per sample. One and two channels,
	 * the shapes the MCU sends, have loops of their own without an inner
	 * loop over the channels. */
	inside = (uint16_t)(hi - lo - 1u);
	if (p->channels == 1u) {
		for (uint16_t set = 0; set < p->sets; set++) {
			uint8_t flag = (uint16_t)(src[set] - lo - 1u) >= inside ? ACQ_F_CLIPPED
										 : ACQ_F_GOOD;

			f[set] = flag;
			flagged += flag != ACQ_F_GOOD;
		}
		return flagged;
	}
	if (p->channels == 2u) {
		for (uint16_t set = 0; set < p->sets; set++) {
			uint8_t flag = ((uint16_t)(src[2u * set] - lo - 1u) >= inside ||
					(uint16_t)(src[2u * set + 1u] - lo - 1u) >= inside)
					       ? ACQ_F_CLIPPED
					       : ACQ_F_GOOD;

			f[set] = flag;
			flagged += flag != ACQ_F_GOOD;
		}
		return flagged;
	}
	for (uint16_t set = 0; set < p->sets; set++) {
		uint8_t flag = ACQ_F_GOOD;

		for (uint8_t c = 0; c < p->channels; c++) {
			if ((uint16_t)(*src++ - lo - 1u) >= inside) {
				flag = ACQ_F_CLIPPED;
			}
		}
		f[set] = flag;
		flagged += flag != ACQ_F_GOOD;
	}
	return flagged;
}

void acqf_seal(const struct acqf_plan *p, uint8_t *out)
{
	size_t samples_end = (size_t)p->samples_at + p->sample_bytes;
	size_t flags_end = (size_t)p->flags_at + p->sets;
	size_t end = (size_t)p->head + p->payload;
	uint16_t crc;

	memset(&out[samples_end], 0, p->flags_at - samples_end);
	memset(&out[flags_end], 0, end - flags_end);
	/* From the type byte, as linkf_encode() computes it. */
	crc = linkf_crc16_update(0xFFFFu, &out[2], end - 2u);
	out[end] = (uint8_t)(crc & 0xFFu);
	out[end + 1u] = (uint8_t)(crc >> 8);
}

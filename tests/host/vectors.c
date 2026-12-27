/*
 * Emit encoded frames and acquisition blocks as text, from the C reference.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * The Python mirrors (python/cov/linkframe.py, acq.py) are checked against
 * this output, committed as tests/linkframe/vectors.txt and blocks.txt, so a
 * second implementation is held to this one and not to its own reading of
 * the format. tools/test_shared_c.py regenerates both on every run and fails
 * if the committed copies differ.
 *
 * Bytes are space-separated and fields pipe-delimited: twelve unbroken hex
 * digits have the shape of a hardware address, which the commit gate refuses.
 */

#include <stdio.h>

#include "acq.h"
#include "linkframe.h"
#include "vectors.h"

static void dump_vector(uint8_t type, const uint8_t *payload, size_t len)
{
	static uint8_t frame[LINKF_MAX_FRAME];
	size_t n = 0;
	size_t i;

	if (linkf_encode(type, payload, len, frame, sizeof(frame), &n) != LINKF_OK) {
		printf("VECTOR %02x ENCODE-FAILED len=%u\n", type, (unsigned)len);
		return;
	}
	printf("VECTOR %02x %u |", type, (unsigned)len);
	for (i = 0; i < len; i++) {
		printf(" %02x", payload[i]);
	}
	printf(" |");
	for (i = 0; i < n; i++) {
		printf(" %02x", frame[i]);
	}
	printf("\n");
}

/* 254 and 255 sit either side of the escape to the extended form, the most
 * likely place for two implementations to disagree. */
void dump_vectors(void)
{
	static uint8_t buf[256];
	size_t i;

	for (i = 0; i < sizeof(buf); i++) {
		buf[i] = (uint8_t)(i & 0xFFu);
	}

	printf("VECTORS-BEGIN\n");
	printf("CRC-CHECK %04x\n", linkf_crc16((const uint8_t *)"123456789", 9));
	dump_vector(0x01u, buf, 0);
	dump_vector(0x01u, (const uint8_t *)"hello", 5);
	dump_vector(0x7Eu, (const uint8_t *)"xyz", 3);
	dump_vector(0xFFu, buf, 16);
	dump_vector(0x02u, buf, LINKF_SHORT_MAX);
	dump_vector(0x02u, buf, LINKF_SHORT_MAX + 1u);
	printf("VECTORS-END\n");
}

static void print_block(const struct acq_block *b, const uint8_t *wire, size_t n)
{
	size_t i;

	printf("BLOCK %u %u %u |", (unsigned)b->sets, (unsigned)b->channels,
	       (unsigned)b->interval_us);
	for (i = 0; i < n; i++) {
		printf(" %02x", wire[i]);
	}
	printf("\n");
}

/* Small blocks, so the geometry and flag placement stay readable: those are
 * what a second decoder gets wrong, not the sample count. */
void dump_block_vectors(void)
{
	static uint8_t wire[2048];
	static struct acq_block b;
	struct acq_limits limits = { .min_interval_us = 1u,
				     .max_interval_us = 1000000u };
	int32_t v[4];
	size_t n = 0;

	printf("BLOCKS-BEGIN\n");

	/* Three sets, four channels; a negative, a large positive and the
	 * extremes, to catch a byte-order or sign mistake. */
	acq_begin(&b, 0x0102030405060708u, 4u);
	v[0] = 1;          v[1] = -1;          v[2] = 65536;    v[3] = -65536;
	acq_push(&b, v, ACQ_F_GOOD);
	v[0] = 2147483647; v[1] = -2147483647; v[2] = 0;        v[3] = 255;
	acq_push(&b, v, ACQ_F_FILLED);
	v[0] = -2;         v[1] = 2;           v[2] = -1000000; v[3] = 1000000;
	acq_push(&b, v, ACQ_F_CLIPPED | ACQ_F_SUSPECT);
	acq_close(&b, 0x0102030405060708u + 750u, &limits, NULL);
	if (acq_encode(&b, wire, sizeof(wire), &n) == ACQ_OK) {
		print_block(&b, wire, n);
	}

	/* The smallest legal block, where an off-by-one in the flag offset
	 * shows up. */
	acq_begin(&b, 0u, 1u);
	v[0] = -559038737;   /* 0xDEADBEEF as a signed value */
	acq_push(&b, v, ACQ_F_GOOD);
	acq_close(&b, 250u, &limits, NULL);
	if (acq_encode(&b, wire, sizeof(wire), &n) == ACQ_OK) {
		print_block(&b, wire, n);
	}

	/* The converter's shape: unsigned 16-bit samples after three bytes of
	 * padding, five of them so the samples end mid-word and are rounded up.
	 * The rails, and a value whose two bytes differ, catch a byte-order or
	 * sign mistake and a reader that starts the samples at the header. */
	acq_begin_as(&b, 0x1122334455667788u, 1u, 2u, 1u);
	v[0] = 0;
	acq_push(&b, v, ACQ_F_GOOD);
	v[0] = 65535;
	acq_push(&b, v, ACQ_F_GOOD);
	v[0] = 4095;
	acq_push(&b, v, ACQ_F_CLIPPED);
	v[0] = 0x1234;
	acq_push(&b, v, ACQ_F_GOOD);
	v[0] = 32768;
	acq_push(&b, v, ACQ_F_FILLED);
	acq_close(&b, 0x1122334455667788u + 400u, &limits, NULL);
	if (acq_encode_pad(&b, 3u, wire, sizeof(wire), &n) == ACQ_OK) {
		print_block(&b, wire, n);
	}

	/* Two channels of unsigned 16-bit samples, one byte of padding: a set
	 * is one 32-bit word, the first channel in its low half. */
	acq_begin_as(&b, 1000u, 2u, 2u, 1u);
	v[0] = 1;     v[1] = 2;
	acq_push(&b, v, ACQ_F_GOOD);
	v[0] = 4095;  v[1] = 0;
	acq_push(&b, v, ACQ_F_CLIPPED);
	v[0] = 0xABCD; v[1] = 0x00EF;
	acq_push(&b, v, ACQ_F_GOOD);
	acq_close(&b, 1300u, &limits, NULL);
	if (acq_encode_pad(&b, 1u, wire, sizeof(wire), &n) == ACQ_OK) {
		print_block(&b, wire, n);
	}

	/* Signed 8-bit samples on three channels, two bytes of padding. */
	acq_begin_as(&b, 5u, 3u, 1u, 0u);
	v[0] = -128;  v[1] = 127;  v[2] = -1;
	acq_push(&b, v, ACQ_F_GOOD);
	v[0] = 0;     v[1] = 1;    v[2] = -2;
	acq_push(&b, v, ACQ_F_SUSPECT);
	acq_close(&b, 25u, &limits, NULL);
	if (acq_encode_pad(&b, 2u, wire, sizeof(wire), &n) == ACQ_OK) {
		print_block(&b, wire, n);
	}

	printf("BLOCKS-END\n");
}

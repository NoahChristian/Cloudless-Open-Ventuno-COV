/*
 * linkstream - numbered chunks, so a reader can count what never arrived.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * A stream is a run of frames of one type, each payload starting with
 *
 *   stream(1) seq(4, little-endian) data...
 *
 * The producer numbers every chunk it MEANT to send, sent or not, so a
 * chunk it had to drop leaves a gap the reader sees. The reader counts gaps
 * as lost and anything behind the newest number as out of order; the two
 * ends' counts are compared in docs/notes/shared/linkstream.md, "Two counts".
 *
 * Platform-free standard C: no clock, no allocation, no input or output.
 */

#ifndef LINKSTREAM_H
#define LINKSTREAM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LINKST_HDR 5u

/* Frame types: chunks to the host, and chunks from it (docs/PROTOCOL.md). */
#define LINKST_T_CHUNK 0x05u
#define LINKST_T_SINK  0x85u

struct linkst_tx {
	uint8_t stream;
	uint32_t next_seq;  /* the number the next chunk will carry */
	uint32_t sent;      /* chunks handed to the transport */
	uint32_t dropped;   /* chunks numbered and never handed over */
};

struct linkst_rx {
	uint8_t stream;
	int started;
	uint32_t expect;    /* the number the next in-order chunk should carry */
	uint32_t received;  /* chunks of this stream */
	uint32_t lost;      /* numbers skipped over */
	uint32_t late;      /* chunks behind the newest number: out of order or repeated */
	uint32_t foreign;   /* payloads of another stream, or too short to be one */
};

void linkst_tx_init(struct linkst_tx *t, uint8_t stream);

/*
 * Build the next chunk's payload in out[0 .. cap-1]: header, then n bytes
 * of data. Returns the payload length, or 0 if it does not fit, in which
 * case nothing is numbered. Call linkst_tx_sent() or linkst_tx_dropped()
 * once the transport has taken it or refused it.
 */
size_t linkst_tx_build(struct linkst_tx *t, const uint8_t *data, size_t n,
                       uint8_t *out, size_t cap);
/*
 * A test chunk's data: byte j is the low byte of seq plus j
 * (docs/PROTOCOL.md, "Test verbs and streams"). Written a word at a time
 * from the first word boundary; out may sit at any address.
 */
void linkst_fill(uint8_t *out, size_t n, uint32_t seq);

/* Where d[0 .. n-1] first differs from linkst_fill()'s data for seq, or n
 * if nowhere. Read a word at a time, like the fill. */
size_t linkst_check(const uint8_t *d, size_t n, uint32_t seq);

/* linkst_tx_build() with linkst_fill()'s data for the chunk's own number,
 * written straight into out, so test data is never built in one buffer
 * and copied to another. */
size_t linkst_tx_build_test(struct linkst_tx *t, size_t n, uint8_t *out, size_t cap);

/* How the fill and the check add four bytes at once on this build:
 * "UADD8" or "portable". */
const char *linkst_word_adds(void);

void linkst_tx_sent(struct linkst_tx *t);
void linkst_tx_dropped(struct linkst_tx *t);

void linkst_rx_init(struct linkst_rx *r, uint8_t stream);

/* Account for one received payload. Returns the data offset (LINKST_HDR)
 * if it belongs to this stream, 0 otherwise. */
size_t linkst_rx_feed(struct linkst_rx *r, const uint8_t *payload, size_t len);

int linkst_selftest(void);
extern const char *linkst_selftest_failed_case;

#ifdef __cplusplus
}
#endif

#endif /* LINKSTREAM_H */

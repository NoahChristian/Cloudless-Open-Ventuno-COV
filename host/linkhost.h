/*
 * linkhost - the Linux end of the link: verb calls, one numbered stream, and
 *            a recording of every transfer, over a transport it is handed.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * STANDARD C ONLY. No operating-system call: the transport moves bytes and
 * reads the clock (host/usbfs.c on the board, a script in the selftest), and
 * this file decides what the bytes mean. That split is what lets the
 * selftest run anywhere while the board runs the same code.
 *
 * WHAT IT DOES PER TRANSFER, AND NOTHING MORE: record it, verify its frames,
 * match replies to the call waiting for one, and hand each chunk of the
 * chosen stream to a callback with its number. Anything that looks inside a
 * chunk's data belongs to the caller, or to a later pass over the recording.
 * See docs/notes/host/covlink.md.
 *
 * THE RECORDING. An 8-byte magic, then one record per transfer:
 *
 *     u32 length, bit 31 set for host-to-device    u64 t_ns    bytes
 *
 * little-endian, t_ns from the transport's monotonic clock when this end saw
 * the transfer. Every byte that crossed is kept, frames or not, so a later
 * reader decodes the same stream this one did.
 */

#ifndef LINKHOST_H
#define LINKHOST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "linkframe.h"
#include "linkstream.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LH_CAP_MAGIC     "COVCAP1\n"
#define LH_CAP_MAGIC_LEN 8u
#define LH_CAP_OUT       0x80000000u
#define LH_CAP_HDR       12u

/* Received bytes held for the frame decoder. Larger than one frame only to
 * squeeze the held bytes down less often. */
#define LH_RXBUF         32768u
#define LH_BODY_MAX      (LINKF_MAX_PAYLOAD - 3u)

#define LH_OK            0
#define LH_E_ARG        (-1)
#define LH_E_TIMEOUT    (-2)   /* no matching reply before the deadline */
#define LH_E_TRANSPORT  (-3)   /* the transport failed to send or receive */
#define LH_E_TOO_BIG    (-4)   /* the request does not fit one frame */

struct lh_host;

struct lh_transport {
	/* Hand n bytes to the device. 0, or negative on failure. */
	int (*send)(void *ctx, const uint8_t *data, size_t n);
	/* Wait at most timeout_ms for transfers from the device and pass each
	 * to lh_received(). How many it passed, 0 when none came, or negative
	 * when the transport has failed. */
	int (*pump)(void *ctx, struct lh_host *h, int timeout_ms);
	/* A monotonic clock in nanoseconds. */
	uint64_t (*now_ns)(void *ctx);
	void *ctx;
};

/* A chunk of the chosen stream: its number and its data, header removed. */
typedef void (*lh_chunk_fn)(void *ctx, uint32_t seq, const uint8_t *data, size_t n);

struct lh_counters {
	uint32_t in_transfers;
	uint64_t in_bytes;
	uint32_t in_largest;      /* bytes in the largest transfer received */
	uint32_t in_empty;        /* zero-length transfers */
	uint32_t out_transfers;
	uint64_t out_bytes;
	uint32_t replies;         /* matched to the call waiting for them */
	uint32_t stale_replies;   /* replies no call was waiting for */
	uint32_t stale_chunks;    /* chunks while no stream was chosen */
	uint32_t cap_records;
	uint32_t cap_failures;    /* records the recording file refused */
};

struct lh_host {
	struct lh_transport tp;
	struct linkf_rx rx;
	uint8_t rxbuf[LH_RXBUF];
	uint8_t seq;

	/* The call waiting for its reply, if any. */
	int waiting;
	uint8_t want_verb;
	uint8_t want_seq;
	int got;
	uint8_t status;
	uint8_t body[LH_BODY_MAX];
	size_t body_len;

	/* The chosen stream; chunk_fn NULL while none is. */
	struct linkst_rx st;
	lh_chunk_fn chunk_fn;
	void *chunk_ctx;

	/* A stream to choose when the waiting call's reply arrives. */
	lh_chunk_fn arm_fn;
	void *arm_ctx;
	uint8_t arm_stream;

	FILE *cap;
	struct lh_counters c;
};

/* Ready to use, with no stream chosen and no recording. */
int lh_init(struct lh_host *h, const struct lh_transport *tp);

/* Record every later transfer to f, writing the magic first. NULL stops
 * recording. The file stays the caller's to close. */
int lh_record(struct lh_host *h, FILE *f);

/* Choose the stream whose chunks go to fn, resetting its counts. fn NULL
 * stops, and later chunks count as stale. */
void lh_stream(struct lh_host *h, uint8_t stream, lh_chunk_fn fn, void *ctx);

/*
 * The same, but taking effect at the moment the next call's reply arrives:
 * chunks before it count as stale, chunks after it go to fn, even when both
 * came in one transfer. For a request that starts a stream, because the
 * device numbers from zero once it replies and the bytes ahead of the reply
 * belong to whatever ran before. Canceled if the call fails.
 *
 * SO fn CAN RUN BEFORE lh_call() RETURNS THE REPLY. Anything fn needs from
 * the reply is not known yet when the first chunks arrive; judge them by it
 * after the call, not inside fn (host/covlink.c, acq_chunk).
 */
void lh_stream_on_reply(struct lh_host *h, uint8_t stream, lh_chunk_fn fn, void *ctx);

/* The transport calls this once per transfer from the device. */
void lh_received(struct lh_host *h, const uint8_t *data, size_t n);

/* Wait for and handle transfers: the transport's pump. */
int lh_pump(struct lh_host *h, int timeout_ms);

/*
 * Ask the device to run a verb and wait for its reply. Transfers that arrive
 * meanwhile are handled as usual, so a stream keeps flowing through a call.
 * LH_OK with *status and body[0 .. *body_len-1] filled; the body is cut to
 * body_cap. A negative LH_E_* otherwise.
 */
int lh_call(struct lh_host *h, uint8_t verb, const uint8_t *args, size_t args_len,
            int timeout_ms, uint8_t *status, uint8_t *body, size_t body_cap,
            size_t *body_len);

/* Send frames the device answers without a reply (the sink stream). */
int lh_send(struct lh_host *h, const uint8_t *data, size_t n);

int lh_selftest(void);
extern const char *lh_selftest_failed_case;

/* Write the scripted session that tools/test_host_c.py reads back with the
 * Python reader, so the two ends of the recording format are checked
 * against each other. 0 when the session ran as scripted. */
int lh_selftest_capture(FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* LINKHOST_H */

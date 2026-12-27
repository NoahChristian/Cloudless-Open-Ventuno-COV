/*
 * linkhost selftest, against a scripted transport.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * The transport here answers requests the way the MCU's verb table does,
 * delivers queued transfers on each pump and keeps a clock that moves only
 * when it is told to, so every case is the same on every machine. Cases that
 * exist to show a refusal still fires are marked "still refuses".
 */

#include "linkhost.h"

#include <string.h>

#include "linkverb.h"

const char *lh_selftest_failed_case;

#define QMAX 24
#define TMAX 2048

struct fake {
	struct linkf_rx rx;
	uint8_t rxbuf[LINKF_MAX_FRAME * 2u];
	uint8_t q[QMAX][TMAX];
	size_t qn[QMAX];
	int qh;
	int qt;
	uint64_t t;
	int answer;         /* reply OK to each request, with its arguments as body */
	int stale_first;    /* and before that, a reply for the call before */
	int chunk_first;    /* and before that, chunk 0 of stream 3 */
	int chunk_after;    /* and after it, in the same pump, chunk 0 again */
	int fail_pump;
	int fail_send;
	int requests;
	uint32_t pumps;
};

static void enqueue(struct fake *f, const uint8_t *data, size_t n)
{
	if ((f->qt + 1) % QMAX == f->qh || n > TMAX) {
		return;
	}
	memcpy(f->q[f->qt], data, n);
	f->qn[f->qt] = n;
	f->qt = (f->qt + 1) % QMAX;
}

static size_t frame(uint8_t type, const uint8_t *p, size_t n, uint8_t *out)
{
	size_t len = 0;

	(void)linkf_encode(type, p, n, out, LINKF_MAX_FRAME, &len);
	return len;
}

static size_t chunk_frame(uint8_t stream, uint32_t seq, const char *text, uint8_t *out)
{
	uint8_t p[64];
	size_t n = strlen(text);

	p[0] = stream;
	p[1] = (uint8_t)seq;
	p[2] = (uint8_t)(seq >> 8);
	p[3] = (uint8_t)(seq >> 16);
	p[4] = (uint8_t)(seq >> 24);
	memcpy(&p[5], text, n);
	return frame(LINKST_T_CHUNK, p, n + 5u, out);
}

static int fake_on_frame(void *ctx, uint8_t type, const uint8_t *p, uint16_t len)
{
	struct fake *f = ctx;
	uint8_t r[LINKF_MAX_PAYLOAD];
	uint8_t out[LINKF_MAX_FRAME];
	size_t n;

	if (type != LINKV_T_REQUEST || len < 2u) {
		return 0;
	}
	f->requests++;
	if (!f->answer) {
		return 1;
	}
	if (f->chunk_first) {
		n = chunk_frame(3u, 0u, "during", out);
		enqueue(f, out, n);
	}
	r[0] = p[0];
	r[2] = LINKV_S_OK;
	memcpy(&r[3], &p[2], (size_t)len - 2u);
	if (f->stale_first) {
		/* Same verb, the number before, and a body of its own, so a
		 * reader that took it would return the wrong bytes. */
		uint8_t old[8] = { p[0], (uint8_t)(p[1] - 1u), LINKV_S_OK, 'o', 'l', 'd' };

		n = frame(LINKV_T_REPLY, old, 6u, out);
		enqueue(f, out, n);
	}
	r[1] = p[1];
	n = frame(LINKV_T_REPLY, r, (size_t)len + 1u, out);
	enqueue(f, out, n);
	if (f->chunk_after) {
		n = chunk_frame(3u, 0u, "after", out);
		enqueue(f, out, n);
	}
	return 1;
}

static int fake_send(void *ctx, const uint8_t *data, size_t n)
{
	struct fake *f = ctx;

	if (f->fail_send) {
		return -1;
	}
	f->t += 1000u;
	linkf_rx_feed(&f->rx, data, n);
	return 0;
}

static int fake_pump(void *ctx, struct lh_host *h, int timeout_ms)
{
	struct fake *f = ctx;
	int got = 0;

	f->pumps++;
	if (f->fail_pump) {
		return -1;
	}
	if (f->qh == f->qt) {
		f->t += (uint64_t)timeout_ms * 1000000u;
		return 0;
	}
	while (f->qh != f->qt) {
		f->t += 1000u;
		lh_received(h, f->q[f->qh], f->qn[f->qh]);
		f->qh = (f->qh + 1) % QMAX;
		got++;
	}
	return got;
}

static uint64_t fake_now(void *ctx)
{
	return ((struct fake *)ctx)->t;
}

static void fake_init(struct fake *f, struct lh_transport *tp)
{
	memset(f, 0, sizeof(*f));
	(void)linkf_rx_init(&f->rx, f->rxbuf, sizeof(f->rxbuf), fake_on_frame, f);
	f->t = 1000000000u;
	tp->send = fake_send;
	tp->pump = fake_pump;
	tp->now_ns = fake_now;
	tp->ctx = f;
}

struct seen {
	int n;
	uint32_t seq[16];
	char data[16][16];
};

static void on_chunk(void *ctx, uint32_t seq, const uint8_t *data, size_t n)
{
	struct seen *s = ctx;

	if (s->n < 16) {
		s->seq[s->n] = seq;
		memcpy(s->data[s->n], data, n < 15u ? n : 15u);
		s->data[s->n][n < 15u ? n : 15u] = '\0';
		s->n++;
	}
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

/*
 * The session the cross-check reads back (tools/test_host_c.py): one call
 * answered, then chunks 0, 1 and 3 of stream 3 with chunk 1 split across two
 * transfers, then an empty transfer. Returns 0 when it ran as scripted.
 */
int lh_selftest_capture(FILE *out)
{
	static struct fake f;
	static struct lh_host h;
	struct lh_transport tp;
	struct seen s;
	uint8_t st = 0xFF;
	uint8_t body[8];
	size_t blen = 0;
	uint8_t a[64];
	uint8_t b[64];
	size_t an;
	size_t bn;

	memset(&s, 0, sizeof(s));
	fake_init(&f, &tp);
	f.answer = 1;
	if (lh_init(&h, &tp) != LH_OK || lh_record(&h, out) != LH_OK) {
		return 1;
	}
	if (lh_call(&h, LINKV_V_ECHO, (const uint8_t *)"abc", 3u, 100, &st, body,
		    sizeof(body), &blen) != LH_OK || st != LINKV_S_OK || blen != 3u) {
		return 1;
	}
	lh_stream(&h, 3u, on_chunk, &s);
	an = chunk_frame(3u, 0u, "zero", a);
	bn = chunk_frame(3u, 1u, "one", b);
	memcpy(&a[an], b, 7u);
	enqueue(&f, a, an + 7u);
	enqueue(&f, &b[7], bn - 7u);
	an = chunk_frame(3u, 3u, "three", a);
	enqueue(&f, a, an);
	enqueue(&f, a, 0u);
	(void)lh_pump(&h, 10);
	return (s.n == 3 && h.st.lost == 1u && h.c.in_empty == 1u &&
		h.c.cap_failures == 0u) ? 0 : 1;
}

#define CHECK(cond, name)                                                        \
	do {                                                                    \
		if (!(cond)) {                                                  \
			fails++;                                                \
			if (lh_selftest_failed_case == NULL) {                  \
				lh_selftest_failed_case = (name);               \
			}                                                       \
		}                                                               \
	} while (0)

int lh_selftest(void)
{
	static struct fake f;
	static struct lh_host h;
	struct lh_transport tp;
	struct seen s;
	uint8_t st;
	uint8_t body[16];
	size_t blen;
	uint8_t a[LINKF_MAX_FRAME];
	uint8_t b[LINKF_MAX_FRAME];
	uint8_t big[LINKF_MAX_PAYLOAD];
	size_t an;
	size_t bn;
	uint64_t t0;
	int fails = 0;
	int r;

	lh_selftest_failed_case = NULL;

	fake_init(&f, &tp);
	CHECK(lh_init(&h, &tp) == LH_OK, "init with a complete transport");
	tp.now_ns = NULL;
	CHECK(lh_init(&h, &tp) == LH_E_ARG, "init without a clock still refuses");

	/* A call answered. */
	fake_init(&f, &tp);
	f.answer = 1;
	(void)lh_init(&h, &tp);
	st = 0xFF;
	blen = 99;
	r = lh_call(&h, LINKV_V_ECHO, (const uint8_t *)"abc", 3u, 100, &st, body,
		    sizeof(body), &blen);
	CHECK(r == LH_OK && st == LINKV_S_OK && blen == 3u && memcmp(body, "abc", 3) == 0,
	      "a call is answered and its body returned");
	CHECK(h.c.replies == 1u && h.c.out_transfers == 1u && f.requests == 1,
	      "one request out, one reply matched");
	r = lh_call(&h, LINKV_V_ECHO, (const uint8_t *)"abcdef", 6u, 100, &st, body, 2u,
		    &blen);
	CHECK(r == LH_OK && blen == 2u, "a reply body is cut to the caller's buffer");

	/* A reply for the call before is not taken for this one. */
	fake_init(&f, &tp);
	f.answer = 1;
	f.stale_first = 1;
	(void)lh_init(&h, &tp);
	r = lh_call(&h, LINKV_V_ECHO, (const uint8_t *)"x", 1u, 100, &st, body,
		    sizeof(body), &blen);
	CHECK(r == LH_OK && blen == 1u && body[0] == 'x',
	      "a reply carrying an older number is not taken for this call's");
	CHECK(h.c.stale_replies == 1u && h.c.replies == 1u,
	      "and it counts stale");

	/* No answer: a timeout, reached by the clock, not a hang. */
	fake_init(&f, &tp);
	(void)lh_init(&h, &tp);
	t0 = f.t;
	r = lh_call(&h, LINKV_V_ECHO, NULL, 0u, 50, &st, NULL, 0u, NULL);
	CHECK(r == LH_E_TIMEOUT && f.t - t0 >= 50000000u && f.pumps < 10u,
	      "no reply is a timeout, not a hang");

	/* Transport failures end the call. */
	fake_init(&f, &tp);
	f.answer = 1;
	f.fail_pump = 1;
	(void)lh_init(&h, &tp);
	CHECK(lh_call(&h, LINKV_V_ECHO, NULL, 0u, 50, &st, NULL, 0u, NULL) == LH_E_TRANSPORT,
	      "a failed receive ends the call");
	f.fail_pump = 0;
	f.fail_send = 1;
	CHECK(lh_call(&h, LINKV_V_ECHO, NULL, 0u, 50, &st, NULL, 0u, NULL) == LH_E_TRANSPORT,
	      "a failed send ends the call");
	f.fail_send = 0;
	memset(big, 0, sizeof(big));
	CHECK(lh_call(&h, LINKV_V_ECHO, big, LINKF_MAX_PAYLOAD - 1u, 50, &st, NULL, 0u,
		      NULL) == LH_E_TOO_BIG,
	      "a request too long for one frame still refuses");

	/* Chunks. */
	fake_init(&f, &tp);
	(void)lh_init(&h, &tp);
	memset(&s, 0, sizeof(s));
	an = chunk_frame(3u, 0u, "early", a);
	enqueue(&f, a, an);
	(void)lh_pump(&h, 10);
	CHECK(h.c.stale_chunks == 1u && s.n == 0, "a chunk before a stream is chosen is stale");

	lh_stream(&h, 3u, on_chunk, &s);
	enqueue(&f, a, chunk_frame(3u, 0u, "c0", a));
	enqueue(&f, a, chunk_frame(3u, 1u, "c1", a));
	enqueue(&f, a, chunk_frame(3u, 3u, "c3", a));
	enqueue(&f, a, chunk_frame(3u, 2u, "c2", a));
	(void)lh_pump(&h, 10);
	CHECK(s.n == 4 && s.seq[2] == 3u && strcmp(s.data[2], "c3") == 0,
	      "chunks reach the callback with their number and data");
	CHECK(h.st.lost == 1u && h.st.late == 1u, "a skipped number is lost, an older one late");

	enqueue(&f, a, chunk_frame(1u, 4u, "other", a));
	(void)lh_pump(&h, 10);
	CHECK(s.n == 4 && h.st.foreign == 1u, "another stream's chunk is not handed over");

	/* Framing across transfers. */
	memset(&s, 0, sizeof(s));
	lh_stream(&h, 3u, on_chunk, &s);
	an = chunk_frame(3u, 10u, "ten", a);
	bn = chunk_frame(3u, 11u, "eleven", b);
	memcpy(&a[an], b, 5u);
	enqueue(&f, a, an + 5u);
	enqueue(&f, &b[5], bn - 5u);
	(void)lh_pump(&h, 10);
	CHECK(s.n == 2 && strcmp(s.data[1], "eleven") == 0,
	      "two frames in one transfer arrive, and one split across two");

	an = chunk_frame(3u, 12u, "bad", a);
	a[7] ^= 0x01u;
	bn = chunk_frame(3u, 13u, "good", b);
	memcpy(&a[an], b, bn);
	enqueue(&f, a, an + bn);
	(void)lh_pump(&h, 10);
	CHECK(s.n == 3 && s.seq[2] == 13u && h.rx.stats.crc_errors >= 1u,
	      "a corrupted frame still refuses, and the next one arrives");

	/* A stream keeps flowing through a call. */
	fake_init(&f, &tp);
	f.answer = 1;
	f.chunk_first = 1;
	(void)lh_init(&h, &tp);
	memset(&s, 0, sizeof(s));
	lh_stream(&h, 3u, on_chunk, &s);
	r = lh_call(&h, LINKV_V_ACQ, (const uint8_t *)"\x02", 1u, 100, &st, NULL, 0u, NULL);
	CHECK(r == LH_OK && s.n == 1 && strcmp(s.data[0], "during") == 0,
	      "a chunk that arrives during a call reaches the stream");

	/* Transfer counts, on the host from the case above. */
	lh_received(&h, a, 0u);
	CHECK(h.c.in_empty == 1u && h.c.in_transfers == 3u, "an empty transfer is counted");
	/* The chunk "during" (5 + 6 bytes) outweighs the reply (3 + 1). */
	CHECK(h.c.in_largest == (uint32_t)linkf_encoded_size(11u),
	      "the largest transfer is kept");

	/* A stream chosen at the reply: before it stale, after it delivered. */
	fake_init(&f, &tp);
	f.answer = 1;
	f.chunk_first = 1;
	f.chunk_after = 1;
	(void)lh_init(&h, &tp);
	memset(&s, 0, sizeof(s));
	lh_stream_on_reply(&h, 3u, on_chunk, &s);
	r = lh_call(&h, LINKV_V_ACQ, (const uint8_t *)"\x01", 1u, 100, &st, NULL, 0u, NULL);
	CHECK(r == LH_OK && s.n == 1 && strcmp(s.data[0], "after") == 0 &&
	      h.c.stale_chunks == 1u,
	      "a stream chosen at the reply takes only the chunks after it");
	fake_init(&f, &tp);
	(void)lh_init(&h, &tp);
	memset(&s, 0, sizeof(s));
	lh_stream_on_reply(&h, 3u, on_chunk, &s);
	(void)lh_call(&h, LINKV_V_ACQ, NULL, 0u, 20, &st, NULL, 0u, NULL);
	enqueue(&f, a, chunk_frame(3u, 0u, "late", a));
	(void)lh_pump(&h, 10);
	CHECK(s.n == 0 && h.c.stale_chunks == 1u,
	      "a call that fails still chooses no stream");

	/* The recording. */
	{
		FILE *fp = tmpfile();
		uint8_t file[512];
		size_t n;
		uint32_t w0;
		uint32_t w1;
		uint64_t t_out;
		uint64_t t_in;
		size_t req_len;

		if (fp == NULL) {
			CHECK(0, "a temporary file for the recording");
		} else {
			fake_init(&f, &tp);
			f.answer = 1;
			(void)lh_init(&h, &tp);
			(void)lh_record(&h, fp);
			(void)lh_call(&h, LINKV_V_ECHO, (const uint8_t *)"abc", 3u, 100, &st,
				      NULL, 0u, NULL);
			rewind(fp);
			n = fread(file, 1, sizeof(file), fp);
			fclose(fp);
			req_len = linkf_encoded_size(5u);
			w0 = le32(&file[8]);
			t_out = (uint64_t)le32(&file[12]) | ((uint64_t)le32(&file[16]) << 32);
			w1 = le32(&file[20 + req_len]);
			t_in = (uint64_t)le32(&file[24 + req_len]) |
			       ((uint64_t)le32(&file[28 + req_len]) << 32);
			CHECK(n == 8u + 2u * LH_CAP_HDR + req_len + linkf_encoded_size(6u) &&
			      memcmp(file, LH_CAP_MAGIC, LH_CAP_MAGIC_LEN) == 0,
			      "the recording is the magic and two records");
			CHECK(w0 == (LH_CAP_OUT | (uint32_t)req_len) &&
			      w1 == (uint32_t)linkf_encoded_size(6u),
			      "each record says its direction and length");
			CHECK(file[20] == LINKF_SYNC0 && file[22] == LINKV_T_REQUEST &&
			      file[32 + req_len + 2u] == LINKV_T_REPLY,
			      "each record holds the bytes that crossed");
			CHECK(t_out >= 1000000000u && t_in > t_out,
			      "records carry the transport's clock, in order");
			CHECK(h.c.cap_records == 2u && h.c.cap_failures == 0u,
			      "the records are counted");
		}
	}
	return fails;
}

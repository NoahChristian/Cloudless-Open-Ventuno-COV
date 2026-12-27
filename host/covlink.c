/*
 * covlink - the link's acquisition and transfer layer on the board's Linux
 *           side, in C.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 *     covlink whoami
 *     covlink stream [--count N] [--size BYTES] [--no-wait]
 *                    [--xfer BYTES] [--inflight N] [--burst single|incr|4|8|16]
 *     covlink sink   [--count N] [--size BYTES] [--batch FRAMES] [--out-bytes BYTES]
 *     covlink acq    [--rate HZ | --rates HZ,HZ,...] [--channels N] [--seconds S]
 *                    [--repeat N] [--record FILE [--record-kib N]] [--idle-off]
 *                    [--blocks FILE|-] [--flush-ms MS] [--queue-mib N]
 *                    [--pins PIN[,PIN] | --drive-a0]
 *     covlink --selftest
 *
 * --pins, from image 0.6.14, collects from the pins named (A0 to A5, or
 * Dn) and leaves the MCU's digital-to-analog converter as `cov dac` set
 * it; without it a run collects from A0 (and A1, with --channels 2).
 * --drive-a0 asks for the legacy start instead, which drives the test
 * triangle on A0 (and A1) and is the only start before 0.6.14. A collect's probe is not judged, and the line
 * names its pins and the test signal's state.
 *
 * Every mode also takes --urbs N (receive requests kept queued, default 32),
 * --urb-bytes BYTES (each one's size, default 16384) and --cpu N (run on
 * that core only).
 *
 * --xfer, --inflight and --burst set the MCU's bytes a transfer, transfers
 * in flight and Universal Serial Bus (USB) direct memory access (DMA)
 * burst for one stream; --out-bytes sets the size of
 * its receive buffers for a sink. Each needs image 0.6.12 or later, and
 * any of them adds the MCU's transfer count, and for a stream its timing,
 * to the result line. See
 * docs/notes/mcu/usb_link.md, "Setup and transfer".
 *
 * THE SPLIT. This program keeps the link fed and says what arrived: every
 * numbered block counted, every gap and late block, the MCU's own counters,
 * and with --record every byte that crossed, timestamped. It does not look
 * inside a block beyond its header, so `acq` lines say shape=deferred: the
 * check that every sample sits on the triangle the MCU's digital-to-analog
 * converter drew is left to whoever takes the blocks, and it is their line
 * that says shape=checked or shape=unchecked: on the recording afterwards,
 *
 *     cov acqstream check FILE
 *
 * or, with --blocks, by a reader in another process as each block arrives
 * (cov.blocks), which this program never waits on while a run is going.
 *
 * Each mode prints one result line per measurement in the same words as
 * cov.usblink and cov.acqstream, plus reader=c and what the reader
 * cost, and exits 1 on any check error.
 * See docs/notes/host/covlink.md.
 */

#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "acq.h"
#include "linkframe.h"
#include "linkhost.h"
#include "linkstream.h"
#include "linkverb.h"
#include "usbfs.h"

#define VID 0x1209u
#define PID 0x0001u
#define SUBCLASS 0xC0u   /* mcu/src/usb_link.h */
#define PROTOCOL 0x01u

#define TEST_STREAM 1u   /* mcu/src/main.c, stream_verb */
#define BURST_KEEP 0xFFu /* mcu/src/usb_dma.h */
#define MCU_INFLIGHT 4u  /* mcu/src/usb_link.h, USB_LINK_IN_INFLIGHT */
#define MCU_XFER 4096u   /* mcu/src/main.c, STREAM_STAGE_BYTES */
#define OUT_BUFS 4       /* mcu/src/usb_link.c */
#define ACQ_STREAM 3u    /* mcu/src/acq_run.h */
#define OP_STOP 0u
#define OP_START 1u
#define OP_COLLECT 4u      /* from 0.6.14 */
#define DAC_BYTES 20u      /* mcu/src/acq_run.c, dac_reply */
#define PIN_A0 14u         /* Arduino's number for A0; A1 to A5 follow */
/* The start reply: 18 bytes from an image before 0.6.6, which has one
 * channel. From 0.6.6 they are followed by the channel count, the blocks'
 * layout byte, then each channel's probe reading and triangle amplitude, two
 * bytes each; from 0.6.7, then the samples each timer trigger yields. The
 * reply to a collect, from 0.6.14, adds the pins, a byte each, and the
 * DAC's state (mcu/src/acq_run.c, acq_run_verb). */
#define START_BASE 18u
#define START_MAX (START_BASE + 3u + 5u * ACQ_MAX_CHANNELS + DAC_BYTES)
#define STATUS_BYTES 49u
/* The ADC code at the DAC's base value; outside this the loopback is not
 * working (python/cov/acqstream.py, PROBE_TOLERANCE). */
#define PROBE_TOLERANCE 64

static volatile sig_atomic_t interrupted;

/* The first stops the run; a second also gives up on delivering blocks to
 * a reader that has stopped reading (blk_send). */
static void on_signal(int sig)
{
	(void)sig;
	interrupted = interrupted < 2 ? interrupted + 1 : 2;
}

struct opts {
	const char *mode;
	int urbs;
	size_t urb_bytes;
	int cpu;
	uint32_t count;
	uint32_t size;
	int no_wait;
	uint32_t batch;
	int stream_long;     /* --xfer, --inflight or --burst given */
	uint32_t xfer;       /* 0: the MCU's own, 4096 */
	uint32_t inflight;   /* 0: all the MCU has */
	uint32_t burst;      /* an OTG_GAHBCFG HBSTLEN code, or BURST_KEEP */
	uint32_t out_bytes;  /* 0: leave the receive buffers as they are */
	uint32_t rate;
	const char *rates;
	uint32_t channels;
	double seconds;
	int repeat;
	const char *record;
	uint32_t record_kib;
	const char *blocks;
	int flush_ms;
	uint32_t queue_mib;
	int idle_off;
	uint32_t npins;      /* 0: the legacy start, which --drive-a0 asks for */
	int drive_a0;
	uint8_t pins[ACQ_MAX_CHANNELS];
};

static struct lh_host host;
static struct ufs_link link_;

/*
 * --blocks: the converter's stream as finished blocks, for a reader in
 * another process. An 8-byte magic, then one record per event:
 *
 *     u32 length | kind << 24    u64 t_ns    bytes
 *
 * little-endian, t_ns from the transport's clock. Kind 1, a run started:
 * u32 the rate asked for, then the start reply's body. Kind 2, a block: u32
 * its number, then the block as the MCU encoded it. Kind 3, a run stopped:
 * the stop reply's body, then u32 the blocks this program dropped in the
 * run, written after the run's last block. A block can come before its
 * run's start record (acq_chunk() says why).
 *
 * Records wait in a ring --queue-mib long and go to the reader as fast as
 * it takes them, so the link is never left waiting on the reader. A block
 * that finds the ring full is dropped and counted. Start and stop records
 * have a reserve of their own, so every run still closes.
 * See docs/notes/host/covlink.md, "Blocks for another process".
 */
#define BLK_MAGIC     "COVBLK1\n"
#define BLK_MAGIC_LEN 8u
#define BLK_START     1u
#define BLK_BLOCK     2u
#define BLK_STOP      3u
#define BLK_RESERVE   4096u   /* bytes of the ring only start and stop may use */

static int blk_fd = -1;
static int blk_fd_flags;      /* as opened, put back at the end */
static int blk_live;          /* 1 from opening until delivery has failed */
static uint8_t *blk_ring;
static size_t blk_cap;
static size_t blk_head;       /* the oldest byte not yet delivered */
static size_t blk_count;      /* bytes not yet delivered */
static size_t blk_high_water;
static uint64_t blk_flushed_ns;
static int blk_flush_ms;
static int blk_full;          /* the last write found the pipe full */
static uint32_t blk_records;
static uint32_t blk_dropped;      /* in every run */
static uint32_t blk_dropped_run;  /* since this run's start request */
static const char *blk_failed;    /* why delivery stopped, or NULL */

/* ------------------------------------------------------------- helpers */

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static void put_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static uint64_t now_ns(void)
{
	return host.tp.now_ns(host.tp.ctx);
}

/* Delivery has stopped: queue nothing more, and end the run, so the
 * converter is stopped by this process rather than left running. */
static void blk_fail(const char *why)
{
	blk_live = 0;
	if (blk_failed == NULL) {
		blk_failed = why;
	}
	if (!interrupted) {
		interrupted = 1;
	}
}

static void blk_in(const uint8_t *p, size_t n)
{
	size_t tail = (blk_head + blk_count) % blk_cap;
	size_t first = n < blk_cap - tail ? n : blk_cap - tail;

	if (n == 0u) {
		return;
	}
	memcpy(blk_ring + tail, p, first);
	memcpy(blk_ring, p + first, n - first);
	blk_count += n;
}

static void blk_put(uint32_t kind, uint64_t t, const uint8_t *a, size_t an, const uint8_t *b,
		    size_t bn)
{
	size_t n = 12u + an + bn;
	size_t room = blk_cap - blk_count;
	uint8_t hdr[12];

	if (!blk_live) {
		return;
	}
	if (kind == BLK_BLOCK && n + BLK_RESERVE > room) {
		blk_dropped++;
		blk_dropped_run++;
		return;
	}
	if (n > room) {
		blk_fail("the reader took nothing, not even the reserve");
		return;
	}
	put_le32(&hdr[0], (uint32_t)(an + bn) | (kind << 24));
	put_le32(&hdr[4], (uint32_t)t);
	put_le32(&hdr[8], (uint32_t)(t >> 32));
	blk_in(hdr, sizeof(hdr));
	blk_in(a, an);
	blk_in(b, bn);
	if (blk_count > blk_high_water) {
		blk_high_water = blk_count;
	}
	blk_records++;
}

/* Write what the reader takes now and return: a full pipe keeps the rest
 * for the next call. */
static void blk_send(void)
{
	blk_full = 0;
	while (blk_live && blk_count != 0u) {
		size_t seg = blk_cap - blk_head < blk_count ? blk_cap - blk_head : blk_count;
		ssize_t w = write(blk_fd, blk_ring + blk_head, seg);

		if (w > 0) {
			blk_head = (blk_head + (size_t)w) % blk_cap;
			blk_count -= (size_t)w;
		} else if (w < 0 && errno == EINTR) {
			continue;
		} else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			blk_full = 1;
			return;
		} else {
			blk_fail("the reader went away");
			return;
		}
	}
}

/* At the end: wait for the reader to take everything, until it goes away or
 * a second interrupt gives up on it. */
static void blk_drain(void)
{
	while (blk_live && blk_count != 0u) {
		struct pollfd p;

		blk_send();
		if (!blk_live || blk_count == 0u) {
			break;
		}
		if (interrupted >= 2) {
			blk_fail("given up on at a second interrupt");
			break;
		}
		p.fd = blk_fd;
		p.events = POLLOUT;
		p.revents = 0;
		if (poll(&p, 1, 100) < 0 && errno != EINTR) {
			blk_fail("the reader could not be waited on");
		}
	}
}

/* Hand what is queued to the reader. With --flush-ms 0, the default, that
 * is after every transfer from the link; a longer period writes the pipe
 * less often, and each block then waits up to that long. */
static void blk_flush(int now)
{
	uint64_t t;

	if (!blk_live || blk_count == 0u) {
		return;
	}
	t = host.tp.now_ns != NULL ? now_ns() : 0u;
	if (!now && t - blk_flushed_ns < (uint64_t)blk_flush_ms * 1000000u) {
		return;
	}
	blk_flushed_ns = t;
	blk_send();
}

/* How long the link may be waited on: `want`, or less while blocks are
 * queued, so the wait ends when they are due and not when the next
 * transfer happens to come, which at a low rate is a block's interval.
 * A pipe that refused a write still holds nearly all its capacity for the
 * reader (64 KiB at least, 21 ms at 550 kHz; cov.blocks asks for 1 MiB),
 * so the next try waits up to 10 ms. Trying at once would make lh_pump()
 * return at once, and this loop would keep a core busy until the reader
 * caught up. */
static int blk_wait_ms(int want)
{
	uint64_t due;
	uint64_t t;

	if (!blk_live || blk_count == 0u) {
		return want;
	}
	if (blk_full) {
		return want < 10 ? want : 10;
	}
	due = blk_flushed_ns + (uint64_t)blk_flush_ms * 1000000u;
	t = now_ns();
	if (t >= due) {
		return 0;
	}
	return (int)((due - t) / 1000000u) + 1 < want ? (int)((due - t) / 1000000u) + 1 : want;
}

static const char *err_name(int r)
{
	switch (r) {
	case LH_E_TIMEOUT:
		return "timeout";
	case LH_E_TRANSPORT:
		return "transport";
	case LH_E_TOO_BIG:
		return "too_big";
	case LH_E_ARG:
		return "argument";
	case LH_OK:
		return "ok";
	default:
		return "bad_reply";
	}
}

/* What a stretch of work cost: processor time, and which cores it ran on. */
struct cost {
	double cpu_ms;
	uint64_t cpus;
	struct lh_counters c0;
};

static double cpu_ms(void)
{
	struct rusage ru;

	getrusage(RUSAGE_SELF, &ru);
	return (double)ru.ru_utime.tv_sec * 1e3 + (double)ru.ru_utime.tv_usec / 1e3 +
	       (double)ru.ru_stime.tv_sec * 1e3 + (double)ru.ru_stime.tv_usec / 1e3;
}

static void cost_begin(struct cost *k)
{
	k->cpu_ms = cpu_ms();
	k->cpus = 0;
	host.c.in_largest = 0;   /* so `largest` is this measurement's */
	k->c0 = host.c;
}

static void cost_note_cpu(struct cost *k)
{
	int c = sched_getcpu();

	if (c >= 0 && c < 64) {
		k->cpus |= 1ull << c;
	}
}

/* " urbs=... transfers=... largest=... urb_errors=... cpu_ms=... cpus=..." */
static void cost_print(const struct cost *k)
{
	char cpus[200];
	size_t n = 0;

	cpus[0] = '\0';
	for (int c = 0; c < 64; c++) {
		if ((k->cpus >> c) & 1u) {
			n += (size_t)snprintf(&cpus[n], sizeof(cpus) - n, "%s%d", n ? "," : "", c);
		}
	}
	printf(" urbs=%d transfers=%u largest=%u urb_errors=%u cpu_ms=%.1f cpus=%s",
	       link_.nurbs, host.c.in_transfers - k->c0.in_transfers, host.c.in_largest,
	       link_.urb_errors, cpu_ms() - k->cpu_ms, n ? cpus : "?");
}

/* ------------------------------------------------------------------ whoami */

static int m_whoami(void)
{
	uint8_t st = 0xFF;
	uint8_t body[LH_BODY_MAX + 1u];
	size_t n = 0;
	int r = lh_call(&host, LINKV_V_WHOAMI, NULL, 0u, 2000, &st, body, LH_BODY_MAX, &n);

	if (r != LH_OK || st != LINKV_S_OK) {
		printf("whoami FAIL %s status=%u\n", err_name(r), st);
		return 1;
	}
	while (n > 0u && (body[n - 1u] == '\n' || body[n - 1u] == '\r' || body[n - 1u] == ' ')) {
		n--;
	}
	/* One line: the body's line breaks shown as " | ". */
	printf("whoami ok reader=c speed=%s body=", link_.ifc.speed);
	for (size_t i = 0; i < n; i++) {
		if (body[i] == '\n') {
			fputs(" | ", stdout);
		} else {
			putchar(body[i] >= 0x20u && body[i] <= 0x7Eu ? body[i] : '?');
		}
	}
	putchar('\n');
	return 0;
}

/* ------------------------------------------------------------------ stream */

struct stream_rx {
	uint32_t n;
	uint32_t bad;
	uint64_t bytes;
};

/* Each byte says its own position after the low byte of its chunk's number
 * (mcu/src/main.c, stream_verb). */
static void stream_chunk(void *ctx, uint32_t seq, const uint8_t *d, size_t n)
{
	struct stream_rx *s = ctx;

	s->n++;
	s->bytes += n;
	if (linkst_check(d, n, seq) != n) {
		s->bad++;
	}
}

static const char *burst_name(uint32_t code)
{
	switch (code) {
	case 0u: return "single";
	case 1u: return "incr";
	case 3u: return "4";
	case 5u: return "8";
	case 7u: return "16";
	default: return "unchanged";
	}
}

static int burst_code(const char *v, uint32_t *code)
{
	static const char *const names[] = { "single", "incr", "", "4", "", "8", "", "16" };

	for (uint32_t c = 0; c < 8u; c++) {
		if (names[c][0] != '\0' && strcmp(v, names[c]) == 0) {
			*code = c;
			return 0;
		}
	}
	return -1;
}

static int m_stream(const struct opts *o)
{
	struct stream_rx s;
	struct cost k;
	uint8_t args[11];
	size_t args_len = o->stream_long ? 11u : 7u;
	size_t want = o->stream_long ? 24u : 12u;
	uint8_t st = 0xFF;
	uint8_t body[32];
	size_t n = 0;
	uint64_t t0;
	double host_s;
	int r;

	memset(&s, 0, sizeof(s));
	put_le32(args, o->count);
	args[4] = (uint8_t)o->size;
	args[5] = (uint8_t)(o->size >> 8);
	args[6] = o->no_wait ? 0u : 1u;
	args[7] = (uint8_t)o->xfer;
	args[8] = (uint8_t)(o->xfer >> 8);
	args[9] = (uint8_t)o->inflight;
	args[10] = (uint8_t)o->burst;
	lh_stream(&host, TEST_STREAM, stream_chunk, &s);
	cost_begin(&k);
	t0 = now_ns();
	r = lh_call(&host, LINKV_V_STREAM, args, args_len,
		    (int)(60000u + (o->count / 100u) * 1000u), &st, body, sizeof(body), &n);
	cost_note_cpu(&k);
	host_s = (double)(now_ns() - t0) / 1e9;
	lh_stream(&host, 0u, NULL, NULL);
	if (r != LH_OK || st != LINKV_S_OK || n != want) {
		printf("stream FAIL %s status=%u received=%u gaps=%u late=%u bad_data=%u\n",
		       err_name(r), st, s.n, host.st.lost, host.st.late, s.bad);
		return 1;
	}
	{
		uint32_t sent = le32(&body[0]);
		uint32_t dropped = le32(&body[4]);
		uint32_t mcu_us = le32(&body[8]);
		long long missing = (long long)sent - (long long)s.n;
		int ended_early = (uint64_t)sent + dropped < o->count;
		int good = s.bad == 0u && missing == 0 && host.st.late == 0u &&
			   host.st.lost <= dropped && !ended_early;

		printf("stream reader=c count=%u size=%u wait=%d sent=%u dropped=%u received=%u "
		       "gaps=%u late=%u bad_data=%u missing=%lld mcu_ms=%.1f host_ms=%.1f "
		       "MB_per_s=%.3f",
		       o->count, o->size, o->no_wait ? 0 : 1, sent, dropped, s.n, host.st.lost,
		       host.st.late, s.bad, missing, mcu_us / 1e3, host_s * 1e3,
		       (double)s.bytes / host_s / 1e6);
		if (o->stream_long) {
			uint32_t transfers = le32(&body[12]);

			printf(" xfer=%u inflight=%u burst=%s transfers=%u bytes_per_transfer=%.0f "
			       "build_ms=%.1f send_ms=%.1f",
			       o->xfer != 0u ? o->xfer : MCU_XFER,
			       o->inflight != 0u ? o->inflight : MCU_INFLIGHT, burst_name(o->burst),
			       transfers,
			       transfers != 0u ? (double)sent *
							 linkf_encoded_size(LINKST_HDR + o->size) /
							 transfers
					       : 0.0,
			       le32(&body[16]) / 1e3, le32(&body[20]) / 1e3);
		}
		cost_print(&k);
		printf("\n");
		return good ? 0 : 1;
	}
}

/* -------------------------------------------------------------------- sink */

static int m_sink(const struct opts *o)
{
	static uint8_t batch[64u * LINKF_MAX_FRAME];
	uint8_t st = 0xFF;
	uint8_t body[40];
	/* flags(1) out_bytes(2): the longer form from image 0.6.12 */
	uint8_t set[3] = { 3u, (uint8_t)o->out_bytes, (uint8_t)(o->out_bytes >> 8) };
	uint8_t ask[3] = { 0u, 0u, 0u };
	size_t ask_len = o->out_bytes != 0u ? 3u : 1u;
	size_t want = o->out_bytes != 0u ? 36u : 28u;
	size_t n = 0;
	size_t off = 0;
	uint32_t in_batch = 0;
	struct cost k;
	uint64_t t0;
	double host_s;
	int r = LH_OK;

	if (o->out_bytes != 0u) {
		/* Each request is a short write, which completes one receive
		 * buffer; the MCU queues the next at the new size. OUT_BUFS of
		 * them leave none of the old size queued. */
		for (int i = 0; i <= OUT_BUFS && r == LH_OK; i++) {
			r = lh_call(&host, LINKV_V_SINKSTAT, set, sizeof(set), 2000, &st, body,
				    sizeof(body), &n);
			if (st != LINKV_S_OK) {
				break;
			}
		}
	} else {
		r = lh_call(&host, LINKV_V_SINKSTAT, (const uint8_t *)"\x01", 1u, 2000, &st, body,
			    sizeof(body), &n);
	}
	if (r != LH_OK || st != LINKV_S_OK) {
		printf("sink FAIL reset %s status=%u\n", err_name(r), st);
		return 1;
	}
	cost_begin(&k);
	t0 = now_ns();
	for (uint32_t seq = 0; seq < o->count && r == LH_OK; seq++) {
		size_t fn = 0;

		/* Built where it is sent, as the MCU builds its stream. */
		uint8_t *p = &batch[off + linkf_header_size(LINKST_HDR + o->size)];

		p[0] = 1u;
		put_le32(&p[1], seq);
		linkst_fill(&p[LINKST_HDR], o->size, seq);
		(void)linkf_encode_in_place(LINKST_T_SINK, LINKST_HDR + o->size, &batch[off],
					    sizeof(batch) - off, &fn);
		off += fn;
		if (++in_batch == o->batch || seq + 1u == o->count) {
			r = lh_send(&host, batch, off);
			off = 0;
			in_batch = 0;
		}
	}
	if (r == LH_OK) {
		r = lh_call(&host, LINKV_V_SINKSTAT, ask, ask_len, 30000, &st, body, sizeof(body),
			    &n);
	}
	cost_note_cpu(&k);
	host_s = (double)(now_ns() - t0) / 1e9;
	if (r != LH_OK || st != LINKV_S_OK || n != want) {
		printf("sink FAIL stat %s status=%u\n", err_name(r), st);
		return 1;
	}
	{
		uint32_t rec = le32(&body[0]);
		uint32_t lost = le32(&body[4]);
		uint32_t late = le32(&body[8]);
		uint32_t nbytes = le32(&body[12]);
		uint32_t bad = le32(&body[16]);
		uint32_t crc = le32(&body[20]);
		uint32_t rdrop = le32(&body[24]);
		int good = rec == o->count && lost == 0u && late == 0u && bad == 0u && crc == 0u &&
			   (uint64_t)nbytes == (uint64_t)o->count * o->size;

		printf("sink reader=c count=%u size=%u batch=%u received=%u lost=%u late=%u "
		       "bytes=%u bad_data=%u crc_errors=%u replies_dropped=%u host_ms=%.1f "
		       "MB_per_s=%.3f",
		       o->count, o->size, o->batch, rec, lost, late, nbytes, bad, crc, rdrop,
		       host_s * 1e3, (double)nbytes / host_s / 1e6);
		if (o->out_bytes != 0u) {
			/* The count includes the buffer that carried the last
			 * request, which asked for it. */
			printf(" out_bytes=%u out_transfers=%u writes=%u", le32(&body[32]),
			       le32(&body[28]), (o->count + o->batch - 1u) / o->batch);
		}
		cost_print(&k);
		printf("\n");
		return good ? 0 : 1;
	}
}

/* --------------------------------------------------------------------- acq */

struct acq_rx {
	uint8_t channels;      /* asked for, so known before the start reply */
	uint32_t n;
	uint32_t undecodable;
	uint32_t flagged;
	int have_first;
	uint32_t first_seq;
	uint32_t *iv;
	size_t iv_n;
	size_t iv_cap;
};

/*
 * The block's header only: its interval and its flags. The samples
 * themselves are the recording's to check.
 *
 * NOTHING HERE MAY DEPEND ON THE START REPLY. The stream is chosen when that
 * reply is decoded, so a block in the same transfers as the reply arrives
 * here before lh_call() has returned it. Judging intervals here against the
 * expected span read from the reply judged those blocks against zero
 * (2026-12-19, docs/notes/host/covlink.md); they are judged after the run.
 */
static void acq_chunk(void *ctx, uint32_t seq, const uint8_t *d, size_t n)
{
	static struct acq_block b;
	struct acq_rx *a = ctx;
	uint8_t s[4];

	put_le32(s, seq);
	blk_put(BLK_BLOCK, now_ns(), s, sizeof(s), d, n);
	if (!a->have_first) {
		a->have_first = 1;
		a->first_seq = seq;
	}
	a->n++;
	if (acq_decode(&b, d, n) != ACQ_OK || b.channels != a->channels) {
		a->undecodable++;
		return;
	}
	if (a->iv_n == a->iv_cap) {
		size_t cap = a->iv_cap ? a->iv_cap * 2u : 4096u;
		uint32_t *p = realloc(a->iv, cap * sizeof(*p));

		if (p != NULL) {
			a->iv = p;
			a->iv_cap = cap;
		}
	}
	if (a->iv_n < a->iv_cap) {
		a->iv[a->iv_n++] = b.interval_us;
	}
	for (uint16_t i = 0; i < b.sets; i++) {
		if (b.flag[i] != ACQ_F_GOOD) {
			a->flagged++;
			break;
		}
	}
}

static int cmp_u32(const void *x, const void *y)
{
	uint32_t a = *(const uint32_t *)x;
	uint32_t b = *(const uint32_t *)y;

	return (a > b) - (a < b);
}

static int acq_stop(int timeout_ms, uint8_t *body, size_t *n)
{
	uint8_t op = OP_STOP;
	uint8_t st = 0xFF;
	int r = lh_call(&host, LINKV_V_ACQ, &op, 1u, timeout_ms, &st, body, STATUS_BYTES, n);

	return (r == LH_OK && st == LINKV_S_OK && *n == STATUS_BYTES) ? 0 : (r != LH_OK ? r : -100);
}

/* The start reply's common part: all of a legacy start's reply; of a
 * collect's, what comes before its pins and the DAC's state. 0 for a
 * length no image sends. */
static size_t start_common(const uint8_t *s, size_t n)
{
	size_t pairs;

	if (n == START_BASE) {
		return n;
	}
	if (n < START_BASE + 2u) {
		return 0u;
	}
	pairs = START_BASE + 2u + 4u * s[START_BASE];
	if (n == pairs || n == pairs + 1u) {
		return n;
	}
	return n == pairs + 1u + s[START_BASE] + DAC_BYTES ? pairs + 1u : 0u;
}

/* Whether the reply is a collect's, which carries the pins. */
static int start_collect(const uint8_t *s, size_t n)
{
	size_t c = start_common(s, n);

	return c != 0u && c != n;
}

/* Channel c's pin, by Arduino number: a collect's own; A0 and A1 else. */
static unsigned start_pin(const uint8_t *s, size_t n, unsigned c)
{
	return start_collect(s, n) ? s[start_common(s, n) + c] : PIN_A0 + c;
}

/* The start reply's bytes after each channel's pair, in its common part:
 * none before 0.6.7; the samples a trigger from 0.6.7. -1 for a length no
 * image sends. */
static int start_tail(const uint8_t *s, size_t n)
{
	size_t c = start_common(s, n);

	if (c == 0u) {
		return -1;
	}
	return c == START_BASE ? 0 : (int)(c - (START_BASE + 2u + 4u * s[START_BASE]));
}

/* The samples each timer trigger yields: 1 before 0.6.7, which did not say;
 * from 0.6.7 the byte after the pairs, 1 or 2. 0 when the reply is not one.
 */
static unsigned start_per_trigger(const uint8_t *s, size_t n)
{
	int tail = start_tail(s, n);
	uint8_t pt;

	if (tail == 0) {
		return 1u;
	}
	if (tail < 0) {
		return 0u;
	}
	pt = s[START_BASE + 2u + 4u * s[START_BASE]];
	if (pt != 1u && pt != 2u) {
		return 0u;
	}
	return pt;
}

/* The start reply's channel count, or 0 when the reply is not one: 18 bytes
 * mean one channel; longer, its own count, with the length agreeing. */
static unsigned start_channels(const uint8_t *s, size_t n)
{
	if (n == START_BASE) {
		return 1u;
	}
	if (n < START_BASE + 2u || s[START_BASE] == 0u || s[START_BASE] > ACQ_MAX_CHANNELS ||
	    start_per_trigger(s, n) == 0u) {
		return 0u;
	}
	return s[START_BASE];
}

/* Channel c's probe reading: the ADC code with the DAC held at its base. */
static unsigned start_probe(const uint8_t *s, size_t n, unsigned c)
{
	return n == START_BASE ? le16(&s[14]) : le16(&s[START_BASE + 2u + 4u * c]);
}

/* One run. 1 when lossless as far as this end can tell, 0 otherwise. */
static int acq_one(const struct opts *o, uint32_t rate)
{
	struct acq_rx a;
	struct cost k;
	uint8_t args[10u + ACQ_MAX_CHANNELS];
	size_t args_len = o->npins != 0u ? 10u + o->npins : o->channels == 1u ? 9u : 10u;
	char pins[8u * ACQ_MAX_CHANNELS + 16u] = "";
	uint8_t st = 0xFF;
	uint8_t start[START_MAX + 128u];   /* room for a refusal's reason too */
	size_t start_n;
	unsigned channels;
	uint8_t stat[STATUS_BYTES];
	size_t n = 0;
	uint32_t c_stale0 = host.c.stale_chunks;
	uint32_t r_stale0 = host.c.stale_replies;
	uint64_t t0;
	uint64_t end;
	double actual;
	double expect_us;
	double host_s;
	int transport_failed = 0;
	int r;

	memset(&a, 0, sizeof(a));
	a.channels = (uint8_t)o->channels;
	blk_dropped_run = 0u;
	/* One channel is asked for the way images before 0.6.6 understand, so
	 * this reader runs against either; a channel count is a tenth byte,
	 * and a collect's pins, from 0.6.14, follow it. */
	args[0] = o->npins != 0u ? OP_COLLECT : OP_START;
	put_le32(&args[1], rate);
	put_le32(&args[5], 0u);
	args[9] = (uint8_t)o->channels;
	memcpy(&args[10], o->pins, o->npins);
	lh_stream_on_reply(&host, ACQ_STREAM, acq_chunk, &a);
	r = lh_call(&host, LINKV_V_ACQ, args, args_len, 5000, &st, start, sizeof(start), &n);
	channels = r == LH_OK && st == LINKV_S_OK ? start_channels(start, n) : 0u;
	start_n = n;
	if (channels == o->channels && (o->npins != 0u) != start_collect(start, n)) {
		channels = 0u;   /* not the form of start asked for */
	}
	for (unsigned c = 0; o->npins != 0u && channels == o->channels && c < channels; c++) {
		if (start_pin(start, n, c) != o->pins[c]) {
			channels = 0u;   /* not the pins asked for */
		}
	}
	if (o->npins != 0u && channels == o->channels) {
		size_t pn = (size_t)snprintf(pins, sizeof(pins), " pins=");
		uint8_t mask = start[start_common(start, n) + channels];
		/* held: a legacy run's DAC still at its last value, until op 3. */
		const char *held = start[start_common(start, n) + channels + 1u] ? "" : "held:";

		for (unsigned c = 0; c < channels; c++) {
			unsigned p = start_pin(start, n, c);

			pn += (size_t)snprintf(&pins[pn], sizeof(pins) - pn, "%s%c%u",
					       c ? "," : "", p >= PIN_A0 && p < PIN_A0 + 6u ? 'A' : 'D',
					       p >= PIN_A0 && p < PIN_A0 + 6u ? p - PIN_A0 : p);
		}
		(void)snprintf(&pins[pn], sizeof(pins) - pn, " test=%s%s", mask == 0u ? "" : held,
			       mask == 0u ? "off" : mask == 1u ? "A0" : mask == 2u ? "A1" : "A0,A1");
	}
	if (channels != o->channels) {
		/* A refusal's body is the image's reason, as text, from 0.6.14. */
		int why = r == LH_OK && st != LINKV_S_OK && n != 0u;

		for (size_t i = 0; why && i < n; i++) {
			why = start[i] >= 0x20u && start[i] < 0x7Fu;
		}
		printf("acq reader=c rate=%u channels=%u FAIL start %s status=%u len=%zu%s%.*s\n",
		       rate, o->channels, err_name(r), st, n, why ? " reason: " : "",
		       why ? (int)n : 0, (const char *)start);
		lh_stream(&host, 0u, NULL, NULL);
		return 0;
	}
	{
		uint32_t tim_hz = le32(&start[0]);
		uint32_t psc = le32(&start[4]);
		uint32_t arr = le32(&start[8]);
		uint8_t asked[4];

		actual = (double)tim_hz * start_per_trigger(start, start_n) /
			 ((double)(psc + 1u) * (double)(arr + 1u));
		expect_us = le16(&start[12]) * 1e6 / actual;
		put_le32(asked, rate);
		blk_put(BLK_START, now_ns(), asked, sizeof(asked), start, n);
		blk_flush(1);
	}
	cost_begin(&k);
	t0 = now_ns();
	end = t0 + (uint64_t)(o->seconds * 1e9);
	while (!interrupted) {
		uint64_t t = now_ns();
		uint64_t left_ms;

		if (t >= end) {
			break;
		}
		left_ms = (end - t) / 1000000u + 1u;
		if (lh_pump(&host, blk_wait_ms(left_ms > 100u ? 100 : (int)left_ms)) < 0) {
			transport_failed = 1;
			break;
		}
		blk_flush(0);
		cost_note_cpu(&k);
	}
	r = acq_stop(5000, stat, &n);
	/* Blocks already queued on the way arrive after the reply. Each wait
	 * for one may be the last, so what is held goes out before it. */
	blk_flush(1);
	while (r == 0 && lh_pump(&host, 300) > 0) {
		blk_flush(1);
		cost_note_cpu(&k);
	}
	if (r == 0) {
		uint8_t dropped[4];

		put_le32(dropped, blk_dropped_run);
		blk_put(BLK_STOP, now_ns(), stat, STATUS_BYTES, dropped, sizeof(dropped));
	}
	blk_flush(1);
	host_s = (double)(now_ns() - t0) / 1e9;
	lh_stream(&host, 0u, NULL, NULL);
	if (r != 0) {
		printf("acq reader=c rate=%u FAIL stop %s\n", rate, err_name(r));
		free(a.iv);
		return 0;
	}
	{
		uint32_t v[12];
		uint32_t lost = host.st.lost + (a.have_first ? a.first_seq : 0u);
		uint32_t med = 0;
		uint32_t bad_interval = 0;
		/* Blocks decoded whose interval could not be kept (no memory). */
		uint32_t unchecked = a.n - a.undecodable - (uint32_t)a.iv_n;
		uint16_t base = le16(&start[16]);
		/* Every channel's loopback, where 0.6.5 had A0's alone. */
		char probes[16u * ACQ_MAX_CHANNELS] = "";
		size_t pn = 0;
		int probe_ok = 1;
		long long missing;
		int lossless;

		for (unsigned c = 0; c < channels; c++) {
			unsigned p = start_probe(start, start_n, c);

			/* A collect's probe read the pin as it was, which nothing
			 * says what to expect of. */
			probe_ok = probe_ok && (o->npins != 0u ||
						abs((int)p - (int)base) <= PROBE_TOLERANCE);
			pn += (size_t)snprintf(&probes[pn], sizeof(probes) - pn, " probe_a%u=%u", c, p);
		}
		for (int i = 0; i < 12; i++) {
			v[i] = le32(&stat[1 + 4 * i]);
		}
		/* made sent dropped rejected dma_ovr adc_ovr send_fail dma_err
		 * clipped gap_us numbered high_water */
		missing = (long long)v[10] - (long long)a.n;
		/* The bounds python/cov/acqstream.py applies (Rx.chunk). */
		for (size_t i = 0; i < a.iv_n; i++) {
			if (!(a.iv[i] >= 0.75 * expect_us && a.iv[i] <= 1.25 * expect_us + 1.0)) {
				bad_interval++;
			}
		}
		if (a.iv_n != 0u) {
			qsort(a.iv, a.iv_n, sizeof(*a.iv), cmp_u32);
			med = a.iv[a.iv_n / 2u];
		}
		lossless = !transport_failed && !interrupted && missing == 0 && lost == 0u &&
			   host.st.late == 0u && a.undecodable == 0u && bad_interval == 0u &&
			   unchecked == 0u && probe_ok && v[2] == 0u && v[3] == 0u &&
			   v[4] == 0u && v[5] == 0u && v[6] == 0u && v[7] == 0u && v[10] > 0u;
		printf("acq reader=c rate=%u channels=%u actual_hz=%.1f %s%s shape=deferred "
		       "numbered=%u received=%u missing=%lld gaps=%u late=%u dropped=%u "
		       "send_failures=%u dma_overruns=%u adc_overruns=%u rejected=%u dma_errors=%u "
		       "undecodable=%u bad_interval=%u intervals_unchecked=%u flagged=%u "
		       "interval_med_us=%u expect_us=%.1f%s dac_base=%u high_water=%u "
		       "stale_chunks=%u stale_replies=%u host_s=%.2f samples_per_s=%.0f",
		       rate, channels, actual, lossless ? "LOSSLESS" : "LOSS",
		       pins, v[10], a.n, missing,
		       lost, host.st.late, v[2], v[6], v[4], v[5], v[3], v[7], a.undecodable,
		       bad_interval, unchecked, a.flagged, med, expect_us, probes, base, v[11],
		       host.c.stale_chunks - c_stale0, host.c.stale_replies - r_stale0, host_s,
		       host_s > 0 ? (double)a.n * le16(&start[12]) * channels / host_s : 0.0);
		cost_print(&k);
		printf("%s\n", transport_failed ? " transport=FAILED" : "");
		fflush(stdout);
		free(a.iv);
		return lossless;
	}
}

static int m_acq(const struct opts *o)
{
	if (o->rates == NULL) {
		int all = 1;

		for (int i = 0; i < o->repeat && !interrupted; i++) {
			all &= acq_one(o, o->rate);
		}
		return all ? 0 : 1;
	}
	{
		char buf[256];
		char *save = NULL;
		int first_ok = -1;
		long best = -1;
		long first_loss = -1;

		(void)snprintf(buf, sizeof(buf), "%s", o->rates);
		for (char *t = strtok_r(buf, ",", &save); t != NULL && !interrupted;
		     t = strtok_r(NULL, ",", &save)) {
			long rate = strtol(t, NULL, 10);
			int ok = acq_one(o, (uint32_t)rate);

			if (first_ok < 0) {
				first_ok = ok;
			}
			if (ok && first_loss < 0) {
				best = rate;
			} else if (!ok && first_loss < 0) {
				first_loss = rate;
			}
		}
		char b[24] = "None";
		char l[24] = "None";

		if (best >= 0) {
			(void)snprintf(b, sizeof(b), "%ld", best);
		}
		if (first_loss >= 0) {
			(void)snprintf(l, sizeof(l), "%ld", first_loss);
		}
		printf("sweep reader=c highest_lossless=%s first_loss=%s\n", b, l);
		/* 0 when the first rate was lossless: the point of a sweep is
		 * to find where loss starts, not to avoid it. */
		return first_ok == 1 ? 0 : 1;
	}
}

/* ---------------------------------------------------------------- selftest */

/* The start reply of each image generation read for its channels and its
 * samples per trigger, and the lengths and values no image sends refused.
 * Returns the cases that failed; *first names the first. */
static int start_selftest(const char **first)
{
	uint8_t s[START_MAX];
	int fails = 0;

#define START_CASE(len, want_ch, want_pt, what)                                    \
	do {                                                                       \
		if (start_channels(s, (len)) != (want_ch) ||                       \
		    ((want_ch) != 0u && start_per_trigger(s, (len)) != (want_pt))) { \
			if (fails++ == 0) {                                        \
				*first = (what);                                   \
			}                                                          \
		}                                                                  \
	} while (0)

	memset(s, 0, sizeof(s));
	START_CASE(START_BASE, 1u, 1u, "18 bytes, before 0.6.6: one channel, one a trigger");
	s[START_BASE] = 2u;
	START_CASE(START_BASE + 2u + 8u, 2u, 1u, "0.6.6, two channels: one a trigger");
	s[START_BASE] = 1u;
	s[START_BASE + 2u + 4u] = 2u;
	START_CASE(START_BASE + 3u + 4u, 1u, 2u, "0.6.7, A0 from both converters: two a trigger");
	s[START_BASE] = 2u;
	s[START_BASE + 2u + 8u] = 1u;
	START_CASE(START_BASE + 3u + 8u, 2u, 1u, "0.6.7, two channels: one a trigger");
	s[START_BASE + 2u + 8u] = 3u;
	START_CASE(START_BASE + 3u + 8u, 0u, 0u, "three a trigger: refused");
	s[START_BASE + 2u + 8u] = 0u;
	START_CASE(START_BASE + 3u + 8u, 0u, 0u, "none a trigger: refused");
	START_CASE(START_BASE + 5u + 8u, 0u, 0u, "a length no channel count gives: refused");
	START_CASE(START_BASE + 1u, 0u, 0u, "19 bytes: refused");
	s[START_BASE + 2u + 8u] = 1u;
	s[START_BASE + 3u + 8u] = 50u;
	s[START_BASE + 4u + 8u] = 51u;
	START_CASE(START_BASE + 5u + 8u + DAC_BYTES, 2u, 1u,
		   "0.6.14, a collect on two pins: one a trigger");
	if (!start_collect(s, START_BASE + 5u + 8u + DAC_BYTES) ||
	    start_pin(s, START_BASE + 5u + 8u + DAC_BYTES, 1u) != 51u ||
	    start_collect(s, START_BASE + 3u + 8u) || start_pin(s, START_BASE + 3u + 8u, 1u) != 15u) {
		if (fails++ == 0) {
			*first = "0.6.14: a collect's pins read after the pairs; A0 and A1 else";
		}
	}
	START_CASE(START_BASE + 4u + 8u, 0u, 0u, "a byte past the trigger count: refused");
	s[START_BASE + 3u + 8u] = 0u;
	s[START_BASE] = 0u;
	START_CASE(START_BASE + 3u, 0u, 0u, "no channels: refused");
#undef START_CASE
	return fails;
}

static int parse(int argc, char **argv, struct opts *o);

/* A run drives a pin only when --drive-a0 asks for it. */
static int parse_selftest(void)
{
	static char *plain[] = { "covlink", "acq" };
	static char *two[] = { "covlink", "acq", "--channels", "2" };
	static char *named[] = { "covlink", "acq", "--pins", "A3" };
	static char *drive[] = { "covlink", "acq", "--channels", "2", "--drive-a0" };
	static char *both[] = { "covlink", "acq", "--pins", "A3", "--drive-a0" };
	struct opts o;
	int ok;

	ok = parse(2, plain, &o) == 0 && o.npins == 1u && o.pins[0] == PIN_A0;
	ok = ok && parse(4, two, &o) == 0 && o.npins == 2u && o.pins[0] == PIN_A0 &&
	     o.pins[1] == PIN_A0 + 1u;
	ok = ok && parse(4, named, &o) == 0 && o.npins == 1u && o.pins[0] == PIN_A0 + 3u;
	ok = ok && parse(5, drive, &o) == 0 && o.npins == 0u && o.channels == 2u;
	ok = ok && parse(5, both, &o) != 0;
	printf("%s  no pin is driven unless asked\n", ok ? "pass" : "FAIL");
	return ok ? 0 : 1;
}

static int selftest(void)
{
	const char *first = "";
	int fails = 0;
	int n;

	n = start_selftest(&first);
	printf("%s  start reply%s%s\n", n ? "FAIL" : "pass", n ? ": first: " : "", n ? first : "");
	fails += n;
	fails += parse_selftest();
	n = lh_selftest();
	printf("%s  linkhost%s%s\n", n ? "FAIL" : "pass", n ? ": first: " : "",
	       n ? lh_selftest_failed_case : "");
	fails += n;
	n = ufs_selftest();
	printf("%s  usbfs%s%s\n", n ? "FAIL" : "pass", n ? ": first: " : "",
	       n ? ufs_selftest_failed_case : "");
	fails += n;
	printf("RESULT %s\n", fails ? "fail" : "pass");
	return fails ? 1 : 0;
}

/* --record FILE, written through a buffer --record-kib long. setvbuf() is
 * handed the buffer itself, before anything is written: glibc ignores the
 * size when it is handed none and uses the file's block size, 4096 bytes,
 * and the C standard allows the call only before a stream's first use.
 * The buffer is freed after the stream is closed (rec_close). */
static char *rec_buf;

static FILE *rec_open(const char *path, uint32_t kib)
{
	FILE *f = fopen(path, "wb");

	if (f == NULL) {
		return NULL;
	}
	rec_buf = malloc((size_t)kib * 1024u);
	if (rec_buf == NULL || setvbuf(f, rec_buf, _IOFBF, (size_t)kib * 1024u) != 0) {
		fclose(f);
		free(rec_buf);
		rec_buf = NULL;
		return NULL;
	}
	return f;
}

static int rec_close(FILE *f)
{
	int r = fclose(f);

	free(rec_buf);
	rec_buf = NULL;
	return r;
}

/* Every way out of the program puts the descriptor's flags back: a
 * terminal's are shared with the shell that started this program. */
static void blk_restore(void)
{
	if (blk_fd >= 0) {
		(void)fcntl(blk_fd, F_SETFL, blk_fd_flags);
	}
}

/* --blocks FILE, or - for standard output, which then carries the blocks
 * alone: the text this program prints moves to standard error. The magic
 * is written here, waiting if need be; nothing after it waits until the
 * end (blk_drain). */
static int blk_open(const char *path, size_t ring_bytes)
{
	int fd;

	if (strcmp(path, "-") == 0) {
		fflush(stdout);
		fd = dup(STDOUT_FILENO);
		if (fd < 0 || dup2(STDERR_FILENO, STDOUT_FILENO) < 0) {
			return -1;
		}
	} else {
		fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
		if (fd < 0) {
			return -1;
		}
	}
	blk_ring = malloc(ring_bytes);
	blk_fd_flags = fcntl(fd, F_GETFL);
	if (blk_ring == NULL || blk_fd_flags < 0 ||
	    write(fd, BLK_MAGIC, BLK_MAGIC_LEN) != (ssize_t)BLK_MAGIC_LEN ||
	    fcntl(fd, F_SETFL, blk_fd_flags | O_NONBLOCK) != 0) {
		free(blk_ring);
		blk_ring = NULL;
		close(fd);
		return -1;
	}
	blk_cap = ring_bytes;
	blk_fd = fd;
	blk_live = 1;
	(void)atexit(blk_restore);
	return 0;
}

/* Deliver what is left and close: 0, or -1 when something was not
 * delivered. */
static int blk_close(void)
{
	int ok;

	blk_drain();
	blk_restore();
	ok = close(blk_fd) == 0 && blk_failed == NULL && blk_count == 0u;
	blk_fd = -1;
	free(blk_ring);
	blk_ring = NULL;
	return ok ? 0 : -1;
}

/* A known stream through the writer the board uses, for tools/test_host_c.py
 * to read back with cov.blocks: the two ends of the format, checked. The
 * ring is the reserve plus 100 bytes, so 1000 blocks wrap it five times and
 * a burst with nothing delivered drops the blocks past those 100 bytes. */
static int blk_selftest(const char *path)
{
	uint8_t start[START_BASE];
	uint8_t stat[STATUS_BYTES];
	uint8_t rate[4];
	uint8_t s[4];

	if (blk_open(path, BLK_RESERVE + 100u) != 0) {
		return 1;
	}
	for (size_t i = 0; i < sizeof(start); i++) {
		start[i] = (uint8_t)(0x10u + i);
	}
	for (size_t i = 0; i < sizeof(stat); i++) {
		stat[i] = (uint8_t)(0x40u + i);
	}
	put_le32(rate, 48000u);
	put_le32(s, 6u);
	blk_put(BLK_BLOCK, 5u, s, sizeof(s), (const uint8_t *)"early", 5u);
	blk_put(BLK_START, 6u, rate, sizeof(rate), start, sizeof(start));
	blk_dropped_run = 0u;
	for (uint32_t i = 0; i < 1000u; i++) {
		put_le32(s, 7u + i);
		blk_put(BLK_BLOCK, 7u + i, s, sizeof(s), (const uint8_t *)"block", 5u);
		blk_send();
	}
	put_le32(s, 0xFFFFFFFFu);
	blk_put(BLK_BLOCK, 0x0102030405060708ull, s, sizeof(s), NULL, 0u);
	for (uint32_t i = 0; i < 10u; i++) {
		put_le32(s, 5000u + i);
		blk_put(BLK_BLOCK, 5000u + i, s, sizeof(s), (const uint8_t *)"x", 1u);
	}
	put_le32(s, blk_dropped_run);
	blk_put(BLK_STOP, 9u, stat, sizeof(stat), s, sizeof(s));
	return blk_close() != 0 || blk_dropped != 6u ? 1 : 0;
}

/* ------------------------------------------------------------------- main */

static void usage(void)
{
	fprintf(stderr,
		"usage: covlink whoami | stream | sink | acq [options] | --selftest\n"
		"  --urbs N --urb-bytes B --cpu N\n"
		"  stream/sink: --count N --size B [--no-wait] [--batch FRAMES]\n"
		"  stream: --xfer B --inflight N --burst single|incr|4|8|16; sink: --out-bytes B\n"
		"  acq: --rate HZ | --rates HZ,HZ  --channels N --seconds S --repeat N "
		"--record FILE --record-kib N --idle-off\n"
		"       --blocks FILE|- --flush-ms MS --queue-mib N\n"
		"       --pins PIN[,PIN] | --drive-a0 (puts a test signal on A0, and A1)\n");
}

/* --pins: A0 to A5, or Dn, comma separated, by Arduino number; which ones
 * a run may take is the MCU's to say. Sets the channel count with them. */
static int pin_list(const char *s, struct opts *o)
{
	o->npins = 0u;
	while (*s != '\0') {
		char *end;
		unsigned long v;
		char kind = *s++;

		if ((kind != 'A' && kind != 'D') || *s < '0' || *s > '9' ||
		    o->npins == ACQ_MAX_CHANNELS) {
			return -1;
		}
		v = strtoul(s, &end, 10);
		if (kind == 'A' ? v > 5u : v > 58u) {
			return -1;
		}
		o->pins[o->npins++] = (uint8_t)(kind == 'A' ? PIN_A0 + v : v);
		s = end;
		if (*s == ',') {
			s++;
		} else if (*s != '\0') {
			return -1;
		}
	}
	if (o->npins == 0u) {
		return -1;
	}
	o->channels = o->npins;
	return 0;
}

static int num(const char *s, unsigned long lo, unsigned long hi, unsigned long *out)
{
	char *end;
	unsigned long v;

	if (s == NULL || *s == '\0') {
		return -1;
	}
	errno = 0;
	v = strtoul(s, &end, 10);
	if (errno != 0 || *end != '\0' || v < lo || v > hi) {
		return -1;
	}
	*out = v;
	return 0;
}

static int parse(int argc, char **argv, struct opts *o)
{
	memset(o, 0, sizeof(*o));
	o->urbs = 32;
	o->urb_bytes = 16384u;
	o->cpu = -1;
	o->count = 10000u;
	o->size = LINKF_MAX_PAYLOAD - LINKST_HDR;
	o->batch = 1u;
	o->burst = BURST_KEEP;
	o->rate = 100000u;
	o->channels = 1u;
	o->seconds = 5.0;
	o->repeat = 1;
	o->flush_ms = 0;
	o->queue_mib = 32u;
	o->record_kib = 1024u;
	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		unsigned long x = 0;

		if (a[0] != '-') {
			if (o->mode != NULL) {
				return -1;
			}
			o->mode = a;
			continue;
		}
		if (strcmp(a, "--selftest") == 0) {
			o->mode = a;
		} else if (strcmp(a, "--selftest-capture") == 0 && v != NULL) {
			o->mode = a;
			o->record = v;
			i++;
		} else if (strcmp(a, "--selftest-blocks") == 0 && v != NULL) {
			o->mode = a;
			o->blocks = v;
			i++;
		} else if (strcmp(a, "--blocks") == 0 && v != NULL) {
			o->blocks = v;
			i++;
		} else if (strcmp(a, "--no-wait") == 0) {
			o->no_wait = 1;
		} else if (strcmp(a, "--idle-off") == 0) {
			o->idle_off = 1;
		} else if (strcmp(a, "--drive-a0") == 0) {
			o->drive_a0 = 1;
		} else if (strcmp(a, "--pins") == 0 && v != NULL) {
			if (pin_list(v, o) != 0) {
				return -1;
			}
			i++;
		} else if (strcmp(a, "--burst") == 0 && v != NULL) {
			if (burst_code(v, &o->burst) != 0) {
				return -1;
			}
			o->stream_long = 1;
			i++;
		} else if (strcmp(a, "--rates") == 0 && v != NULL) {
			o->rates = v;
			i++;
		} else if (strcmp(a, "--record") == 0 && v != NULL) {
			o->record = v;
			i++;
		} else if (strcmp(a, "--seconds") == 0 && v != NULL) {
			char *end;

			o->seconds = strtod(v, &end);
			if (*end != '\0' || !(o->seconds > 0.0 && o->seconds <= 3600.0)) {
				return -1;
			}
			i++;
		} else if (v == NULL) {
			return -1;
		} else {
			i++;
			if (strcmp(a, "--urbs") == 0 && num(v, 1, 1024, &x) == 0) {
				o->urbs = (int)x;
			} else if (strcmp(a, "--urb-bytes") == 0 && num(v, 512, 1u << 20, &x) == 0) {
				o->urb_bytes = x;
			} else if (strcmp(a, "--cpu") == 0 && num(v, 0, 63, &x) == 0) {
				o->cpu = (int)x;
			} else if (strcmp(a, "--count") == 0 && num(v, 1, 100000000, &x) == 0) {
				o->count = (uint32_t)x;
			} else if (strcmp(a, "--size") == 0 &&
				   num(v, 0, LINKF_MAX_PAYLOAD - LINKST_HDR, &x) == 0) {
				o->size = (uint32_t)x;
			} else if (strcmp(a, "--batch") == 0 && num(v, 1, 64, &x) == 0) {
				o->batch = (uint32_t)x;
			} else if (strcmp(a, "--xfer") == 0 && num(v, 0, MCU_XFER, &x) == 0) {
				o->xfer = (uint32_t)x;
				o->stream_long = 1;
			} else if (strcmp(a, "--inflight") == 0 &&
				   num(v, 0, MCU_INFLIGHT, &x) == 0) {
				o->inflight = (uint32_t)x;
				o->stream_long = 1;
			} else if (strcmp(a, "--out-bytes") == 0 && num(v, 512, 4096, &x) == 0 &&
				   x % 512u == 0u) {
				o->out_bytes = (uint32_t)x;
			} else if (strcmp(a, "--rate") == 0 && num(v, 1, 100000000, &x) == 0) {
				o->rate = (uint32_t)x;
			} else if (strcmp(a, "--channels") == 0 &&
				   num(v, 1, ACQ_MAX_CHANNELS, &x) == 0) {
				o->channels = (uint32_t)x;
			} else if (strcmp(a, "--repeat") == 0 && num(v, 1, 1000, &x) == 0) {
				o->repeat = (int)x;
			} else if (strcmp(a, "--flush-ms") == 0 && num(v, 0, 1000, &x) == 0) {
				o->flush_ms = (int)x;
			} else if (strcmp(a, "--queue-mib") == 0 && num(v, 1, 1024, &x) == 0) {
				o->queue_mib = (uint32_t)x;
			} else if (strcmp(a, "--record-kib") == 0 && num(v, 1, 65536, &x) == 0) {
				o->record_kib = (uint32_t)x;
			} else {
				return -1;
			}
		}
	}
	/* --pins sets the channel count; a --channels that disagrees is refused. */
	if (o->npins != 0u && (o->channels != o->npins || o->drive_a0)) {
		return -1;
	}
	/* Driving a pin is asked for, never the default. */
	for (; !o->drive_a0 && o->npins < o->channels && o->npins < ACQ_MAX_CHANNELS; o->npins++) {
		o->pins[o->npins] = (uint8_t)(PIN_A0 + o->npins);
	}
	return o->mode == NULL ? -1 : 0;
}

int main(int argc, char **argv)
{
	struct opts o;
	struct ufs_iface ifc;
	struct lh_transport tp;
	struct sigaction sa;
	FILE *rec = NULL;
	int idle_fd = -1;
	int rc;
	int e;

	if (parse(argc, argv, &o) != 0) {
		usage();
		return 2;
	}
	if (strcmp(o.mode, "--selftest") == 0) {
		return selftest();
	}
	if (strcmp(o.mode, "--selftest-capture") == 0) {
		FILE *f = rec_open(o.record, o.record_kib);
		int r = f == NULL ? 1 : lh_selftest_capture(f);

		if (f != NULL && rec_close(f) != 0) {
			r = 1;
		}
		return r;
	}
	if (strcmp(o.mode, "--selftest-blocks") == 0) {
		return blk_selftest(o.blocks);
	}
	if (strcmp(o.mode, "whoami") != 0 && strcmp(o.mode, "stream") != 0 &&
	    strcmp(o.mode, "sink") != 0 && strcmp(o.mode, "acq") != 0) {
		usage();
		return 2;
	}
	if (o.cpu >= 0) {
		cpu_set_t set;

		CPU_ZERO(&set);
		CPU_SET(o.cpu, &set);
		if (sched_setaffinity(0, sizeof(set), &set) != 0) {
			printf("covlink: cannot run on core %d: %s\n", o.cpu, strerror(errno));
			return 1;
		}
	}
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	/* A reader that goes away fails the next write, which ends the run
	 * cleanly; the default action would kill this process mid-run. */
	sa.sa_handler = SIG_IGN;
	sigaction(SIGPIPE, &sa, NULL);
	blk_flush_ms = o.flush_ms;
	if (o.blocks != NULL && blk_open(o.blocks, (size_t)o.queue_mib << 20) != 0) {
		printf("covlink: cannot write blocks to %s\n", o.blocks);
		return 1;
	}

	if (ufs_find("/sys/bus/usb/devices", VID, PID, SUBCLASS, PROTOCOL, &ifc) != 0 ||
	    ifc.ep_in < 0 || ifc.ep_out < 0) {
		printf("no link interface %04x:%04x subclass %02x protocol %02x\n", VID, PID,
		       SUBCLASS, PROTOCOL);
		return 1;
	}
	e = ufs_open(&link_, &ifc, o.urbs, o.urb_bytes);
	if (e != 0) {
		printf("covlink: cannot open %s interface %d: %s\n", ifc.node, ifc.ifnum,
		       strerror(-e));
		return 1;
	}
	tp = ufs_transport(&link_);
	(void)lh_init(&host, &tp);
	if (o.record != NULL) {
		rec = rec_open(o.record, o.record_kib);
		if (rec == NULL || lh_record(&host, rec) != LH_OK) {
			printf("covlink: cannot record to %s\n", o.record);
			ufs_close(&link_);
			return 1;
		}
	}
	if (o.idle_off) {
		/* A request for zero wake-up latency lasts while the file is
		 * open (Linux's power-management quality-of-service interface). */
		int32_t zero = 0;

		idle_fd = open("/dev/cpu_dma_latency", O_WRONLY | O_CLOEXEC);
		if (idle_fd < 0 || write(idle_fd, &zero, sizeof(zero)) != (ssize_t)sizeof(zero)) {
			printf("covlink: --idle-off needs /dev/cpu_dma_latency (root): %s\n",
			       strerror(errno));
			ufs_close(&link_);
			return 1;
		}
	}

	if (strcmp(o.mode, "whoami") == 0) {
		rc = m_whoami();
	} else if (strcmp(o.mode, "stream") == 0) {
		rc = m_stream(&o);
	} else if (strcmp(o.mode, "sink") == 0) {
		rc = m_sink(&o);
	} else {
		uint8_t stat[STATUS_BYTES];
		size_t n = 0;

		rc = m_acq(&o);
		/* Never leave the converter running behind us. */
		(void)acq_stop(2000, stat, &n);
		while (lh_pump(&host, 100) > 0) {
		}
	}

	if (rec != NULL) {
		int failed;

		lh_record(&host, NULL);
		failed = rec_close(rec) != 0 || host.c.cap_failures != 0u;
		printf("recording %s records=%u failures=%u buffer_kib=%u%s\n", o.record,
		       host.c.cap_records, host.c.cap_failures, o.record_kib,
		       failed ? " INCOMPLETE" : "");
		if (failed) {
			rc = 1;
		}
	}
	if (blk_fd >= 0) {
		size_t high = blk_high_water;
		int failed = blk_close() != 0;

		/* Dropped blocks are missing from the stream, so its reader's
		 * result is incomplete even when the link's is lossless. */
		printf("blocks %s records=%u dropped=%u queue_high_water_kib=%zu%s%s%s\n", o.blocks,
		       blk_records, blk_dropped, (high + 1023u) / 1024u,
		       blk_dropped != 0u ? " INCOMPLETE" : "", failed ? " FAILED: " : "",
		       failed ? (blk_failed != NULL ? blk_failed : "not all delivered") : "");
		if (failed || blk_dropped != 0u) {
			rc = 1;
		}
	}
	if (idle_fd >= 0) {
		close(idle_fd);
	}
	ufs_close(&link_);
	return rc;
}

/*
 * linkstream selftest - the counts a reader keeps must add up to what the
 * producer did.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 *   a dropped chunk is a gap the reader counts as lost
 *   a repeated or reordered chunk is late, never lost and never negative
 *   another stream's chunk, or a short payload, is foreign and not counted
 *   the numbers wrap at 2^32 without a false loss
 */

#include "linkstream.h"

#include <string.h>

const char *linkst_selftest_failed_case = NULL;

#define CHECK(cond, name)                                          \
	do {                                                       \
		if (!(cond)) {                                     \
			if (linkst_selftest_failed_case == NULL) { \
				linkst_selftest_failed_case = (name); \
			}                                          \
			fails++;                                   \
		}                                                  \
	} while (0)

static void hand(struct linkst_tx *t, struct linkst_rx *r, int deliver)
{
	uint8_t p[16];
	const uint8_t d[3] = { 1, 2, 3 };
	size_t n = linkst_tx_build(t, d, sizeof(d), p, sizeof(p));

	if (deliver) {
		linkst_tx_sent(t);
		(void)linkst_rx_feed(r, p, n);
	} else {
		linkst_tx_dropped(t);
	}
}

/* linkst_fill() against the byte at a time it replaces: every start
 * address within a word, lengths either side of a word, a whole chunk, and
 * numbers whose low byte wraps inside a word. Bytes either side of the
 * data must stay as they were. */
static int fill_cases(void)
{
	static const uint32_t seqs[] = { 0u, 1u, 0xFAu, 0xFDu, 0xFFu, 0xFFFFFFFFu, 0x12345678u };
	static const size_t lens[] = { 0u, 1u, 3u, 4u, 5u, 7u, 8u, 9u, 15u, 16u, 17u,
				       31u, 32u, 33u, 64u, 1011u };
	static uint8_t buf[1011u + 16u];
	int fails = 0;
	int bad = 0;
	int touched = 0;

	for (size_t a = 0; a < 4u; a++) {
		for (size_t li = 0; li < sizeof(lens) / sizeof(lens[0]); li++) {
			for (size_t si = 0; si < sizeof(seqs) / sizeof(seqs[0]); si++) {
				size_t n = lens[li];
				uint32_t s = seqs[si];

				memset(buf, 0xA5, sizeof(buf));
				linkst_fill(&buf[4u + a], n, s);
				for (size_t j = 0; j < n; j++) {
					if (buf[4u + a + j] != (uint8_t)(s + j)) {
						bad++;
						break;
					}
				}
				for (size_t j = 0; j < 4u + a; j++) {
					touched += buf[j] != 0xA5u;
				}
				for (size_t j = 4u + a + n; j < sizeof(buf); j++) {
					touched += buf[j] != 0xA5u;
				}
			}
		}
	}
	CHECK(bad == 0, "the fill matches a byte at a time at every alignment and wrap");
	CHECK(touched == 0, "the fill writes no byte outside its data");

	memset(buf, 0, sizeof(buf));
	linkst_fill(&buf[1], 9u, 0xFDu);
	CHECK(buf[1] == 0xFDu && buf[3] == 0xFFu && buf[4] == 0x00u && buf[9] == 0x05u,
	      "the fill crosses a byte wrap inside a word");

	/* The comparison above has to be able to fail: against a reference
	 * one number off, every alignment must differ. */
	bad = 0;
	for (size_t a = 0; a < 4u; a++) {
		linkst_fill(&buf[4u + a], 64u, 0xFEu);
		for (size_t j = 0; j < 64u; j++) {
			if (buf[4u + a + j] != (uint8_t)(0xFFu + j)) {
				bad++;
				break;
			}
		}
	}
	CHECK(bad == 4, "a fill one number off is told apart");

	/* The check: whole and right at every alignment and length, and one
	 * byte wrong anywhere in 64 found at exactly that byte. */
	bad = 0;
	for (size_t a = 0; a < 4u; a++) {
		for (size_t li = 0; li < sizeof(lens) / sizeof(lens[0]); li++) {
			linkst_fill(&buf[4u + a], lens[li], 0xFDu);
			bad += linkst_check(&buf[4u + a], lens[li], 0xFDu) != lens[li];
		}
	}
	CHECK(bad == 0, "the check passes the fill's own data");
	bad = 0;
	for (size_t a = 0; a < 4u; a++) {
		for (size_t at = 0; at < 64u; at++) {
			linkst_fill(&buf[4u + a], 64u, 0x12345678u);
			buf[4u + a + at] ^= 0x01u;
			bad += linkst_check(&buf[4u + a], 64u, 0x12345678u) != at;
		}
	}
	CHECK(bad == 0, "the check finds one wrong byte at the byte it is");
	CHECK(linkst_check(buf, 0u, 7u) == 0u, "the check of nothing passes");

	/* A chunk built in place: the same bytes as one built from a copy. */
	{
		struct linkst_tx t1;
		struct linkst_tx t2;
		static uint8_t data[300];
		static uint8_t one[LINKST_HDR + 300u];
		static uint8_t two[LINKST_HDR + 301u];
		size_t n1;
		size_t n2;

		linkst_tx_init(&t1, 1u);
		linkst_tx_init(&t2, 1u);
		t1.next_seq = 0x01FFFFFEu;
		t2.next_seq = 0x01FFFFFEu;
		linkst_fill(data, sizeof(data), t1.next_seq);
		n1 = linkst_tx_build(&t1, data, sizeof(data), one, sizeof(one));
		n2 = linkst_tx_build_test(&t2, sizeof(data), &two[1], sizeof(two) - 1u);
		CHECK(n1 == n2 && memcmp(one, &two[1], n1) == 0,
		      "a test chunk built in place matches one built from a copy");
		CHECK(linkst_tx_build_test(&t2, 10u, two, LINKST_HDR + 9u) == 0u,
		      "a test chunk that does not fit is refused");
	}
	return fails;
}

int linkst_selftest(void)
{
	int fails = 0;
	struct linkst_tx t;
	struct linkst_rx r;
	uint8_t p[16];
	const uint8_t d[3] = { 7, 8, 9 };
	size_t n;

	linkst_selftest_failed_case = NULL;

	linkst_tx_init(&t, 5);
	linkst_rx_init(&r, 5);
	n = linkst_tx_build(&t, d, sizeof(d), p, sizeof(p));
	CHECK(n == LINKST_HDR + 3u && p[0] == 5u && p[1] == 0u && p[5] == 7u,
	      "a chunk is stream, seq 0, then the data");
	CHECK(linkst_tx_build(&t, d, sizeof(d), p, LINKST_HDR + 2u) == 0u,
	      "a chunk that does not fit is refused");
	CHECK(t.next_seq == 0u, "a refused build numbers nothing");

	for (int i = 0; i < 10; i++) {
		hand(&t, &r, i != 3 && i != 7 && i != 8);
	}
	CHECK(t.sent == 7u && t.dropped == 3u, "the producer counts what it sent and dropped");
	CHECK(r.received == 7u && r.lost == 3u && r.late == 0u,
	      "every dropped chunk is a gap the reader counts as lost");

	/* A repeat of an old chunk, then one from another stream. */
	linkst_tx_init(&t, 5);
	n = linkst_tx_build(&t, d, sizeof(d), p, sizeof(p));
	(void)linkst_rx_feed(&r, p, n);
	CHECK(r.late == 1u && r.lost == 3u, "a repeated chunk is late, and costs no loss");
	p[0] = 6u;
	CHECK(linkst_rx_feed(&r, p, n) == 0u && r.foreign == 1u && r.received == 8u,
	      "another stream's chunk is foreign and not received");
	CHECK(linkst_rx_feed(&r, p, 4u) == 0u && r.foreign == 2u,
	      "a payload shorter than the header is foreign");

	/* The wrap. */
	linkst_tx_init(&t, 1);
	linkst_rx_init(&r, 1);
	t.next_seq = 0xFFFFFFFEu;
	for (int i = 0; i < 4; i++) {
		hand(&t, &r, 1);
	}
	CHECK(r.received == 4u && r.lost == 0u && r.late == 0u,
	      "the numbers wrap at 2^32 without a false loss");

	/* A reader that joins late has lost nothing. */
	linkst_tx_init(&t, 2);
	linkst_rx_init(&r, 2);
	t.next_seq = 1000u;
	hand(&t, &r, 1);
	CHECK(r.lost == 0u, "the first chunk seen sets the origin");

	fails += fill_cases();
	return fails;
}

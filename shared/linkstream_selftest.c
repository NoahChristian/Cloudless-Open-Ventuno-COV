/*
 * linkstream selftest - the counts a reader keeps must add up to what the
 * producer did.
 *
 * SPDX-License-Identifier: MIT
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
	return fails;
}

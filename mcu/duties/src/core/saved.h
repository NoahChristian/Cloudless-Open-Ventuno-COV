/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef SAVED_H
#define SAVED_H

#include <stdbool.h>
#include <stdint.h>

/*
 * A copy of the settings that survives a reset, in memory that keeps its contents.
 * Two slots are written in turn, so a reset in the middle of a write leaves the
 * other slot whole. All accesses are aligned 32-bit words, because the real memory
 * faults on others.
 */

#define SAVED_PAYLOAD_WORDS 26u
#define SAVED_PAYLOAD_BYTES (SAVED_PAYLOAD_WORDS * 4u)
/* A mark, a sequence number, the settings and a checksum. */
#define SAVED_SLOT_WORDS    (SAVED_PAYLOAD_WORDS + 3u)
#define SAVED_AREA_WORDS    (2u * SAVED_SLOT_WORDS)

struct saved {
	volatile uint32_t *area;
	uint32_t sequence;
	/* The slot to write next. */
	unsigned int slot;
	uint32_t last[SAVED_PAYLOAD_WORDS];
};

/*
 * Look for a copy in `area`. If the power came on, or neither slot passes its
 * check, both slots are cleared and false is returned: use the power-on values.
 */
bool saved_open(struct saved *s, volatile uint32_t *area, bool power_came_on,
		uint32_t payload[SAVED_PAYLOAD_WORDS]);
/* Store the settings if they differ from the last stored. Returns true if so. */
bool saved_put(struct saved *s, const uint32_t payload[SAVED_PAYLOAD_WORDS]);

#endif

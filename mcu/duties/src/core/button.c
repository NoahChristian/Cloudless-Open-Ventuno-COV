/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "button.h"

#include <string.h>

#define HALF_BLINK_US 500000u

void button_init(struct button *b, uint64_t now, bool raw)
{
	memset(b, 0, sizeof(*b));
	b->raw = raw;
	b->raw_since = now;
}

void button_edge(struct button *b, uint64_t now)
{
	b->raw_since = now;
}

/*
 * A level is believed once it has lasted BUTTON_SETTLE_US. A press counts only if
 * the button was seen released before it, so one that is stuck down never counts,
 * and only if it began after the lockout, so holding on through the lockout does
 * not count either.
 */
void button_sample(struct button *b, uint64_t now, bool raw)
{
	if (raw != b->raw) {
		b->raw = raw;
		b->raw_since = now;
	}
	if (now - b->raw_since < BUTTON_SETTLE_US) {
		return;
	}
	if (!raw) {
		b->pressed = false;
		b->counts = false;
		b->seen_released = true;
	} else if (!b->pressed) {
		b->pressed = true;
		b->press_start = b->raw_since;
		b->counts = b->seen_released && b->press_start >= BUTTON_LOCKOUT_US;
	}
}

enum button_stage button_stage(const struct button *b, uint64_t now, uint64_t *change)
{
	bool settled = now - b->raw_since >= BUTTON_SETTLE_US;
	uint64_t held;

	*change = settled ? UINT64_MAX : b->raw_since + BUTTON_SETTLE_US;
	if (!b->pressed || !b->counts) {
		return BUTTON_IDLE;
	}
	held = now - b->press_start;
	if (held >= BUTTON_RESTART_US) {
		/* A release that is not yet believed must still prevent the restart. */
		return settled && b->raw ? BUTTON_RESTART : BUTTON_RED;
	}
	if (settled) {
		*change = now - held % HALF_BLINK_US + HALF_BLINK_US;
	}
	if (held >= BUTTON_RED_US) {
		return BUTTON_RED;
	}
	return held / HALF_BLINK_US % 2u == 0u ? BUTTON_YELLOW_LIT : BUTTON_YELLOW_DARK;
}

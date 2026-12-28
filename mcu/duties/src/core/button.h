/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef BUTTON_H
#define BUTTON_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The power button: removing bounces, deciding whether a press counts toward a
 * restart, and how far a press that counts has got. Times are in microseconds
 * since the microcontroller started.
 */

#define BUTTON_SETTLE_US  5000u
#define BUTTON_LOCKOUT_US 120000000u
#define BUTTON_RED_US     9000000u
#define BUTTON_RESTART_US 10000000u

struct button {
	/* The pin as last read, and since when it has not changed. */
	bool raw;
	uint64_t raw_since;
	/* The button without its bounces. */
	bool pressed;
	bool seen_released;
	uint64_t press_start;
	/* This press may end in a restart. */
	bool counts;
};

enum button_stage {
	BUTTON_IDLE,
	BUTTON_YELLOW_LIT,
	BUTTON_YELLOW_DARK,
	BUTTON_RED,
	BUTTON_RESTART,
};

void button_init(struct button *b, uint64_t now, bool raw);
/* The pin changed at some moment up to `now`, even if it has changed back. */
void button_edge(struct button *b, uint64_t now);
/* Take in the pin's present level: true while the button connects it to ground. */
void button_sample(struct button *b, uint64_t now, bool raw);
/* How far the press has got; `*change` is when to look again. */
enum button_stage button_stage(const struct button *b, uint64_t now, uint64_t *change);

#endif

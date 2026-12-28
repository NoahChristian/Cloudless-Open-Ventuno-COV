/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "dim_table.h"

#include <string.h>

/* Write one line's state into some steps, leaving the other lines alone. */
static void fill(uint32_t *word, unsigned int from, unsigned int to, uint8_t pin, bool lit)
{
	uint32_t dark_bit = UINT32_C(1) << pin;
	uint32_t lit_bit = dark_bit << 16;

	for (unsigned int i = from; i < to; i++) {
		uint32_t others = word[i] & ~(dark_bit | lit_bit);

		/* One store, so the hardware never finds the line missing. */
		*(volatile uint32_t *)&word[i] = others | (lit ? lit_bit : dark_bit);
	}
}

void dim_table_init(struct dim_table *t, const struct dim_line line[LIGHT_LINES])
{
	memset(t, 0, sizeof(*t));
	for (unsigned int i = 0; i < LIGHT_LINES; i++) {
		fill(t->word[line[i].port], 0, DIM_STEPS, line[i].pin, false);
	}
}

/* A line is lit in the first `level` steps, so only the steps between change. */
bool dim_table_set(struct dim_table *t, const struct dim_line line[LIGHT_LINES],
		   const uint8_t level[LIGHT_LINES])
{
	bool changed = false;

	for (unsigned int i = 0; i < LIGHT_LINES; i++) {
		uint32_t *word = t->word[line[i].port];
		unsigned int old = t->level[i];

		if (level[i] == old) {
			continue;
		}
		if (level[i] > old) {
			fill(word, old, level[i], line[i].pin, true);
		} else {
			fill(word, level[i], old, line[i].pin, false);
		}
		t->level[i] = level[i];
		changed = true;
	}
	return changed;
}

bool dim_table_needed(const struct dim_table *t)
{
	for (unsigned int i = 0; i < LIGHT_LINES; i++) {
		if (t->level[i] != 0u && t->level[i] != LEVEL_FULL) {
			return true;
		}
	}
	return false;
}

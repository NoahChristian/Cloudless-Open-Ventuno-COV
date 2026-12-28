/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef DIM_TABLE_H
#define DIM_TABLE_H

#include <stdbool.h>
#include <stdint.h>

#include "light_regs.h"

/*
 * The table that dims the lights. Each port has one word for each step of a cycle,
 * in the form of the microcontroller's bit set and reset register: a 1 in the low
 * half takes a pin high, which is dark, and a 1 in the high half takes it low,
 * which is lit. Pins that are 0 in both halves are left alone, so the other pins of
 * a port are never touched. Every word states every light of its port, so a word
 * changed while the table is in use is wrong for one step at most.
 */

#define DIM_PORTS 4u
/* 255 steps, so level 255 is lit in all of them and 0 in none. */
#define DIM_STEPS 255u

struct dim_line {
	uint8_t port;
	uint8_t pin;
};

struct dim_table {
	uint32_t word[DIM_PORTS][DIM_STEPS];
	uint8_t level[LIGHT_LINES];
};

/* Fill the table with every line dark. */
void dim_table_init(struct dim_table *t, const struct dim_line line[LIGHT_LINES]);
/* Change the table to these levels. Returns true if any level changed. */
bool dim_table_set(struct dim_table *t, const struct dim_line line[LIGHT_LINES],
		   const uint8_t level[LIGHT_LINES]);
/* Whether any line is neither off nor fully on. */
bool dim_table_needed(const struct dim_table *t);

#endif

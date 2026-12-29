/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "light_regs.h"

#include <string.h>

#define REG_MODE1       0x00u
#define REG_MODE2       0x01u
#define REG_BRIGHTNESS0 0x02u
#define REG_BRIGHTNESSF 0x11u
#define REG_GROUP       0x12u
#define REG_PERIOD      0x13u
#define REG_OUTPUT0     0x14u
#define REG_LAST        0x1Bu

#define MODE1_READ_ONLY 0xE0u
#define MODE1_SLEEP     0x10u
#define MODE2_WRITABLE  0x3Fu
#define MODE2_BLINK     0x20u

/* What the two bits of a line in registers 0x14 to 0x17 select. */
enum output_mode {
	OUTPUT_OFF,
	OUTPUT_ON,
	OUTPUT_OWN,
	OUTPUT_GROUP,
};

void light_regs_init(struct light_regs *l)
{
	memset(l, 0, sizeof(*l));
	l->reg[REG_MODE1] = 0x91;
	l->reg[REG_MODE2] = 0x05;
	l->reg[REG_GROUP] = 0xFF;
	l->reg[0x18] = 0xE2;
	l->reg[0x19] = 0xE4;
	l->reg[0x1A] = 0xE8;
	l->reg[0x1B] = 0xE0;
	l->control = 0x80;
}

/*
 * Move the register number on by one byte. The top three bits of the control byte
 * choose the range it goes around in: data sheet table 4. A number outside that
 * range counts up through all registers until it enters it.
 */
static void step(struct light_regs *l)
{
	uint8_t reg = l->control & 0x1Fu;
	uint8_t mode = l->control >> 5;
	uint8_t next = reg == REG_LAST ? 0u : (reg + 1u) & 0x1Fu;

	switch (mode) {
	case 4:
		break;
	case 5:
		next = reg == REG_BRIGHTNESSF ? REG_BRIGHTNESS0 : next;
		break;
	case 6:
		next = reg == REG_PERIOD ? REG_GROUP : next;
		break;
	case 7:
		next = reg == REG_PERIOD ? REG_BRIGHTNESS0 : next;
		break;
	default:
		next = reg;
		break;
	}
	l->control = (uint8_t)(mode << 5) | next;
}

void light_regs_write_start(struct light_regs *l)
{
	l->want_control = true;
}

bool light_regs_write_byte(struct light_regs *l, uint8_t value)
{
	uint8_t reg = l->control & 0x1Fu;

	if (l->want_control) {
		l->want_control = false;
		l->control = value;
		return false;
	}
	step(l);
	if (reg > REG_LAST) {
		return false;
	}
	if (reg == REG_MODE1) {
		value = (l->reg[REG_MODE1] & MODE1_READ_ONLY) | (value & ~MODE1_READ_ONLY & 0xFFu);
	} else if (reg == REG_MODE2) {
		value &= MODE2_WRITABLE;
	}
	l->reg[reg] = value;
	l->written = true;
	return true;
}

uint8_t light_regs_read_first(struct light_regs *l)
{
	uint8_t reg = l->control & 0x1Fu;

	return reg <= REG_LAST ? l->reg[reg] : 0u;
}

uint8_t light_regs_read_next(struct light_regs *l)
{
	step(l);
	return light_regs_read_first(l);
}

/*
 * Say whether the group's blink is in its lit part, and when that changes. A blink
 * starts lit, at the moment it is turned on or given a new period.
 */
static bool blink_lit(struct light_regs *l, uint64_t now, uint64_t *change)
{
	uint32_t period = ((uint32_t)l->reg[REG_PERIOD] + 1u) * 1000000u / 24u;
	uint32_t lit = (uint32_t)((uint64_t)period * l->reg[REG_GROUP] / 256u);
	uint64_t begun;
	uint32_t phase;

	if (l->blink_period != period) {
		l->blink_period = period;
		l->blink_start = now;
	}
	if (lit == 0u) {
		*change = TIME_NEVER;
		return false;
	}
	phase = (uint32_t)((now - l->blink_start) % period);
	begun = now - phase;
	*change = begun + (phase < lit ? lit : period);
	return phase < lit;
}

uint64_t light_regs_levels(struct light_regs *l, uint64_t now, uint8_t level[LIGHT_LINES])
{
	bool asleep = (l->reg[REG_MODE1] & MODE1_SLEEP) != 0u;
	bool blinks = (l->reg[REG_MODE2] & MODE2_BLINK) != 0u;
	bool any_blinks = false;
	bool lit = true;
	uint64_t change = TIME_NEVER;

	if (blinks && !asleep) {
		lit = blink_lit(l, now, &change);
	} else {
		l->blink_period = 0;
	}
	for (unsigned int line = 0; line < LIGHT_LINES; line++) {
		unsigned int own = l->reg[REG_BRIGHTNESS0 + line];
		unsigned int mode = (l->reg[REG_OUTPUT0 + line / 4u] >> (line % 4u * 2u)) & 3u;

		level[line] = 0;
		if (asleep) {
			continue;
		}
		if (mode == OUTPUT_ON) {
			level[line] = LEVEL_FULL;
		} else if (mode == OUTPUT_OWN) {
			level[line] = (uint8_t)own;
		} else if (mode == OUTPUT_GROUP && blinks) {
			level[line] = lit ? (uint8_t)own : 0u;
			any_blinks = any_blinks || own != 0u;
		} else if (mode == OUTPUT_GROUP) {
			level[line] = (uint8_t)((own * l->reg[REG_GROUP] + 128u) / 256u);
		}
	}
	return any_blinks ? change : TIME_NEVER;
}

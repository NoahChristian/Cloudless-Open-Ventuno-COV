/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "fan_regs.h"

#include <stddef.h>
#include <string.h>

#define FANS 5u

enum reg_kind {
	REG_ABSENT,
	REG_READ_ONLY,
	REG_WRITABLE,
};

struct reg_default {
	uint8_t reg;
	uint8_t value;
	uint8_t kind;
};

/* The registers that serve all five fans: data sheet table 6-1. */
static const struct reg_default common_regs[] = {
	{0x20, 0x40, REG_WRITABLE},  {0x24, 0x00, REG_READ_ONLY}, {0x25, 0x00, REG_READ_ONLY},
	{0x26, 0x00, REG_READ_ONLY}, {0x27, 0x00, REG_READ_ONLY}, {0x29, 0x00, REG_WRITABLE},
	{0x2A, 0x00, REG_WRITABLE},  {0x2B, 0x00, REG_WRITABLE},  {0x2C, 0x00, REG_WRITABLE},
	{0x2D, 0x00, REG_WRITABLE},  {0xEF, 0xF8, REG_WRITABLE},  {0xFC, 0x00, REG_READ_ONLY},
	{0xFD, 0x34, REG_READ_ONLY}, {0xFE, 0x5D, REG_READ_ONLY}, {0xFF, 0x80, REG_READ_ONLY},
};

/* The registers each fan has, as offsets from 0x30, 0x40, 0x50, 0x60 and 0x70. */
static const struct reg_default per_fan_regs[] = {
	{0x0, 0x00, REG_WRITABLE},  {0x1, 0x01, REG_WRITABLE},  {0x2, 0x2B, REG_WRITABLE},
	{0x3, 0x28, REG_WRITABLE},  {0x5, 0x2A, REG_WRITABLE},  {0x6, 0x19, REG_WRITABLE},
	{0x7, 0x10, REG_WRITABLE},  {0x8, 0x66, REG_WRITABLE},  {0x9, 0xF5, REG_WRITABLE},
	{0xA, 0x00, REG_WRITABLE},  {0xB, 0x00, REG_WRITABLE},  {0xC, 0xF8, REG_WRITABLE},
	{0xD, 0xFF, REG_WRITABLE},  {0xE, 0xFF, REG_READ_ONLY}, {0xF, 0xF8, REG_READ_ONLY},
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Find a register's entry, or NULL for one the chip does not have. */
static const struct reg_default *find(uint8_t reg)
{
	const struct reg_default *table = common_regs;
	size_t count = COUNT(common_regs);
	uint8_t key = reg;

	if (reg >= 0x30u && reg < 0x30u + FANS * 0x10u) {
		table = per_fan_regs;
		count = COUNT(per_fan_regs);
		key = reg & 0x0Fu;
	}
	for (size_t i = 0; i < count; i++) {
		if (table[i].reg == key) {
			return &table[i];
		}
	}
	return NULL;
}

static bool writable(uint8_t reg)
{
	const struct reg_default *entry = find(reg);

	return entry != NULL && entry->kind == REG_WRITABLE;
}

void fan_regs_init(struct fan_regs *f)
{
	memset(f, 0, sizeof(*f));
	for (unsigned int reg = 0; reg < 256u; reg++) {
		const struct reg_default *entry = find((uint8_t)reg);

		f->reg[reg] = entry != NULL ? entry->value : 0u;
	}
	f->speed = FAN_SPEED_STOPPED;
	f->staged_low = FAN_SPEED_STOPPED & 0xFFu;
	f->shadow_low = FAN_SPEED_STOPPED & 0xFFu;
}

void fan_regs_write_start(struct fan_regs *f)
{
	f->want_pointer = true;
}

bool fan_regs_write_byte(struct fan_regs *f, uint8_t value)
{
	uint8_t reg = f->pointer;

	if (f->want_pointer) {
		f->want_pointer = false;
		f->pointer = value;
		return false;
	}
	f->pointer++;
	if (!writable(reg)) {
		return false;
	}
	f->reg[reg] = value;
	if (reg == FAN_REG_DRIVE) {
		f->drive_written = true;
	}
	return true;
}

/*
 * Both speed bytes must come from one measurement, and a new one can arrive
 * between them. So the high byte takes the low byte aside with it.
 */
static uint8_t read_at_pointer(struct fan_regs *f)
{
	uint16_t speed;

	switch (f->pointer) {
	case FAN_REG_SPEED_HI:
		speed = f->speed;
		f->staged_low = speed & 0xFFu;
		return speed >> 8;
	case FAN_REG_SPEED_LO:
		return f->shadow_low;
	default:
		return f->reg[f->pointer];
	}
}

uint8_t fan_regs_read_first(struct fan_regs *f)
{
	return read_at_pointer(f);
}

/*
 * The bus hardware asks for a byte before it knows whether Linux wants it. So the
 * pointer moves, and the low speed byte is replaced, only when the byte before is
 * really being sent.
 */
uint8_t fan_regs_read_next(struct fan_regs *f)
{
	if (f->pointer == FAN_REG_SPEED_HI) {
		f->shadow_low = f->staged_low;
	}
	f->pointer++;
	return read_at_pointer(f);
}

unsigned int fan_regs_range(const struct fan_regs *f)
{
	return 1u << ((f->reg[FAN_REG_CONFIG] >> 5) & 3u);
}

/*
 * Copy the writable registers to or from a block of bytes, always in the same order.
 * It goes through the tables and not through all 256 numbers, as this runs at every
 * change of a blinking light.
 */
static void copy(uint8_t *reg, uint8_t *bytes, bool out)
{
	size_t n = 0;

	for (unsigned int part = 0; part <= FANS; part++) {
		const struct reg_default *table = part == 0u ? common_regs : per_fan_regs;
		size_t count = part == 0u ? COUNT(common_regs) : COUNT(per_fan_regs);
		unsigned int base = part == 0u ? 0u : 0x20u + part * 0x10u;

		for (size_t i = 0; i < count && n < FAN_SAVED_BYTES; i++) {
			if (table[i].kind != REG_WRITABLE) {
				continue;
			}
			if (out) {
				bytes[n] = reg[base + table[i].reg];
			} else {
				reg[base + table[i].reg] = bytes[n];
			}
			n++;
		}
	}
}

void fan_regs_save(const struct fan_regs *f, uint8_t out[FAN_SAVED_BYTES])
{
	copy((uint8_t *)f->reg, out, true);
}

void fan_regs_restore(struct fan_regs *f, const uint8_t in[FAN_SAVED_BYTES])
{
	copy(f->reg, (uint8_t *)in, false);
}

/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef LIGHT_REGS_H
#define LIGHT_REGS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The registers of the PCA9635 light controller, as Linux sees them over the
 * inter-integrated circuit (I2C) bus, and the brightness they ask for. The write
 * and read calls match the events of a bus target, are short, and are safe to
 * make from an interrupt.
 */

/* The lines the board has, of the chip's 16. */
#define LIGHT_LINES 12u
#define LIGHT_REGS  28u

/* The brightness of a line that is fully on. */
#define LEVEL_FULL 255u

/* No change is due. */
#define TIME_NEVER UINT64_MAX

struct light_regs {
	uint8_t reg[LIGHT_REGS];
	/* The first byte of the last write: how to step, and the register. */
	uint8_t control;
	bool want_control;
	/* Linux has written a register since the power came on. */
	bool written;
	/* The blink period in use, in microseconds, or 0; and when it began. */
	uint32_t blink_period;
	uint64_t blink_start;
};

void light_regs_init(struct light_regs *l);

void light_regs_write_start(struct light_regs *l);
/* Returns true if the byte was stored in a register. */
bool light_regs_write_byte(struct light_regs *l, uint8_t value);
uint8_t light_regs_read_first(struct light_regs *l);
/* The previous byte is on its way: the byte to send after it. */
uint8_t light_regs_read_next(struct light_regs *l);

/*
 * Work out the brightness of each line at time `now`, in microseconds. Returns
 * the time at which blinking next changes it, or TIME_NEVER.
 */
uint64_t light_regs_levels(struct light_regs *l, uint64_t now, uint8_t level[LIGHT_LINES]);

#endif

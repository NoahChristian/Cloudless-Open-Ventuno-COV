/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef FAN_REGS_H
#define FAN_REGS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The registers of the EMC2305 fan controller, as Linux sees them over the
 * inter-integrated circuit (I2C) bus. The write and read calls match the events
 * of a bus target, are short, and are safe to make from an interrupt.
 */

#define FAN_REG_DRIVE    0x30u
#define FAN_REG_CONFIG   0x32u
#define FAN_REG_SPEED_HI 0x3Eu
#define FAN_REG_SPEED_LO 0x3Fu

/* How many registers fan_regs_save() writes out. */
#define FAN_SAVED_BYTES 72u

/* What the two speed registers hold for a stopped fan. */
#define FAN_SPEED_STOPPED 0xFFF8u
/* The highest count a turning fan shows, so that Linux does not take it for stopped. */
#define FAN_COUNT_SLOWEST 8190u

struct fan_regs {
	uint8_t reg[256];
	/* The register the next byte belongs to. */
	uint8_t pointer;
	/* The next byte written is a register number, not data. */
	bool want_pointer;
	/* Linux has written the drive since the power came on. */
	bool drive_written;
	/* Both speed bytes in one value, so that one store replaces both. */
	uint16_t speed;
	/* The low byte that belongs to the high byte now waiting to be sent. */
	uint8_t staged_low;
	/* The low byte that belongs to the high byte Linux last took. */
	uint8_t shadow_low;
};

void fan_regs_init(struct fan_regs *f);

/* A write to the chip begins. */
void fan_regs_write_start(struct fan_regs *f);
/* One byte of it arrived. Returns true if it was stored in a register. */
bool fan_regs_write_byte(struct fan_regs *f, uint8_t value);
/* A read begins: the byte to send first. */
uint8_t fan_regs_read_first(struct fan_regs *f);
/* The previous byte is on its way: the byte to send after it. */
uint8_t fan_regs_read_next(struct fan_regs *f);

/* The multiplier selected by the range bits: 1, 2, 4 or 8. */
unsigned int fan_regs_range(const struct fan_regs *f);

/* Copy the writable registers out, and back in. */
void fan_regs_save(const struct fan_regs *f, uint8_t out[FAN_SAVED_BYTES]);
void fan_regs_restore(struct fan_regs *f, const uint8_t in[FAN_SAVED_BYTES]);

#endif

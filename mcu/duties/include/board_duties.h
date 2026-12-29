/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef BOARD_DUTIES_H
#define BOARD_DUTIES_H

#include <stdbool.h>
#include <stdint.h>

/*
 * What the microcontroller unit (MCU) does for the board's Linux side: it answers
 * as a fan controller and a light controller, handles the power button, and notices
 * when the processor does not start. Everything runs by itself once started.
 */

#define BOARD_DUTIES_LIGHT_LINES     12
#define BOARD_DUTIES_LIGHT_REGISTERS 28
#define BOARD_DUTIES_FAN_REGISTERS   256

/* Who decides what the lights show. */
enum board_duties_lights {
	BOARD_DUTIES_LIGHTS_LINUX = 0,
	BOARD_DUTIES_LIGHTS_SUPPLY = 1,
	BOARD_DUTIES_LIGHTS_BUTTON = 2,
	/* The dim white that shows until Linux first writes to the light controller. */
	BOARD_DUTIES_LIGHTS_START = 3,
};

enum board_duties_reason {
	BOARD_DUTIES_REASON_NONE = 0,
	BOARD_DUTIES_REASON_BUTTON_HELD = 1,
};

/* Parts that did not start. The others go on without them. */
#define BOARD_DUTIES_FAULT_BACKUP     (1u << 0)
#define BOARD_DUTIES_FAULT_FAN_DRIVE  (1u << 1)
#define BOARD_DUTIES_FAULT_FAN_SPEED  (1u << 2)
#define BOARD_DUTIES_FAULT_LIGHTS     (1u << 3)
#define BOARD_DUTIES_FAULT_DIMMING    (1u << 4)
#define BOARD_DUTIES_FAULT_BUTTON     (1u << 5)
#define BOARD_DUTIES_FAULT_BUTTON_OUT (1u << 6)
#define BOARD_DUTIES_FAULT_FAN_BUS    (1u << 7)
#define BOARD_DUTIES_FAULT_LIGHT_BUS  (1u << 8)

/* Times are in milliseconds since the MCU started. */
struct board_duties_state {
	uint32_t faults;
	uint64_t time_ms;

	/* This start came from the power coming on, not from a reset of the MCU alone. */
	bool power_came_on;
	/* The settings of before the reset were found and taken over. */
	bool settings_restored;

	/* The true drive, 0 to 255. Register 0x30 differs from it in the fallback. */
	uint8_t fan_drive;
	bool fan_written_by_linux;
	/* Linux never set the drive, so the fan runs at the quiet speed. */
	bool fan_fallback;
	/* Revolutions per minute, 0 when stopped, and the count registers 0x3E and 0x3F hold. */
	uint32_t fan_rpm;
	uint16_t fan_count;
	uint8_t fan_register[BOARD_DUTIES_FAN_REGISTERS];

	enum board_duties_lights lights_shown_by;
	/* What each line shows now: 0 is off, 255 is fully on. */
	uint8_t light_level[BOARD_DUTIES_LIGHT_LINES];
	uint8_t light_register[BOARD_DUTIES_LIGHT_REGISTERS];
	bool dimming;

	bool button_pressed;
	/* This press leads to a restart if it is held for 10 s. */
	bool button_counts;
	uint32_t button_held_ms;

	/* The processor's 1.8 V supply: there now, and seen at least once. */
	bool supply_present;
	bool supply_seen;

	/*
	 * Restarts that came due: how many, and the reason and time of the last. In a
	 * build that cannot cut the power, these are the ones not carried out.
	 */
	bool can_cut_power;
	uint32_t restarts;
	enum board_duties_reason restart_reason;
	uint64_t restart_time_ms;

	/* For testing. Both only ever count up, and wrap around at 32 bits. */
	uint32_t fan_pulses;
	uint32_t dimming_interrupts;
};

/*
 * Start the duties. Call it once, from main(), before anything slow: until then the
 * fan is held off and the lights are dark. Returns 0, or a negative error number if
 * any part did not start; `faults` says which, and the others run all the same.
 */
int board_duties_start(void);

/* Fill in the present state. Call it from a thread, not from an interrupt. */
void board_duties_get(struct board_duties_state *state);

#endif

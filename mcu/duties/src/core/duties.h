/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef DUTIES_H
#define DUTIES_H

#include <stdbool.h>
#include <stdint.h>

#include "button.h"
#include "fan_regs.h"
#include "light_regs.h"
#include "saved.h"

/*
 * What the board must do, worked out from the registers, the button, the
 * processor's supply and the fan's pulses. Nothing here touches hardware: the
 * caller passes the time and the inputs in, and carries the outputs out. Times are
 * in microseconds since the microcontroller started.
 */

/* Pulses the fan gives in one revolution. Not confirmed for this fan. */
#define FAN_PULSES_PER_REV 2u

/* The quiet speed: 20% of 255. */
#define FAN_QUIET_DRIVE 51u

/* Red, green and blue of light 0 until Linux first writes to the light controller. */
#define START_LEVEL 25u

#define SUPPLY_GRACE_US   2000000u
#define FAN_FALLBACK_US   300000000u
/* How often the speed is measured and the supply is looked at. */
#define DUTIES_PERIOD_US  500000u

enum light_owner {
	OWNER_LINUX,
	OWNER_SUPPLY,
	OWNER_BUTTON,
	OWNER_START,
};

enum restart_reason {
	RESTART_NONE,
	RESTART_BUTTON_HELD,
};

struct duties_inputs {
	/* The button connects its pin to ground. */
	bool button;
	/* The processor's 1.8 V supply is present. */
	bool supply;
	/* Pulses from the fan since start, and the clock at the last of them. */
	uint32_t pulses;
	uint32_t pulse_stamp;
	/* How many counts of that clock make a second. */
	uint32_t stamp_hz;
};

struct duties_outputs {
	uint8_t fan_drive;
	uint8_t level[LIGHT_LINES];
	/* Tell Linux that the button is pressed. */
	bool button;
	/* Cut the power. Once true, it stays true. */
	bool cut;
	/* Call duties_poll() again no later than this. */
	uint64_t next;
};

struct duties {
	struct fan_regs fan;
	struct light_regs light;
	struct button button;
	struct saved saved;

	bool restored;
	bool can_cut;

	bool supply;
	bool supply_seen;
	bool supply_missing;
	uint64_t supply_since;
	bool fallback;

	enum light_owner owner;

	/* The restart of this press has been dealt with. */
	bool restart_done;
	bool cut;
	enum restart_reason reason;
	uint64_t restart_time;
	uint32_t restart_count;

	uint64_t measure_next;
	bool measure_ready;
	uint32_t measure_pulses;
	uint32_t measure_stamp;
	/* The last measurement: pulses, and the clock counts they took. */
	uint32_t turned_pulses;
	uint32_t turned_counts;
	uint32_t rpm;
};

/*
 * Begin. `area` is SAVED_AREA_WORDS words that keep their contents in a reset.
 * With `can_cut` false, a restart is recorded and not carried out.
 */
void duties_init(struct duties *d, uint64_t now, volatile uint32_t *area, bool power_came_on,
		 bool can_cut, bool button);
/* Take in the inputs, work out the outputs, and save what must survive a reset. */
void duties_poll(struct duties *d, uint64_t now, const struct duties_inputs *in,
		 struct duties_outputs *out);

#endif

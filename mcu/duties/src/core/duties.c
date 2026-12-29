/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "duties.h"

#include <string.h>

#define LIGHT_BLINK_HALF_US 500000u

#define FLAG_DRIVE_WRITTEN 0x01u
#define FLAG_FALLBACK      0x02u
/*
 * Linux has not yet written to the light controller. It is this way around so that
 * a copy saved by code without this flag, where it is 0, does not start the dim
 * light again while Linux is running.
 */
#define FLAG_STARTING      0x04u

/* Where each part sits among the saved bytes. */
#define SAVED_AT_LIGHT FAN_SAVED_BYTES
#define SAVED_AT_FLAGS (SAVED_AT_LIGHT + LIGHT_REGS)

_Static_assert(SAVED_AT_FLAGS < SAVED_PAYLOAD_BYTES, "the settings must fit in a slot");

static void save(struct duties *d)
{
	uint32_t words[SAVED_PAYLOAD_WORDS];
	uint8_t bytes[SAVED_PAYLOAD_BYTES] = {0};

	fan_regs_save(&d->fan, bytes);
	memcpy(&bytes[SAVED_AT_LIGHT], d->light.reg, LIGHT_REGS);
	bytes[SAVED_AT_FLAGS] = (d->fan.drive_written ? FLAG_DRIVE_WRITTEN : 0u) |
				(d->fallback ? FLAG_FALLBACK : 0u) |
				(d->light.written ? 0u : FLAG_STARTING);
	memcpy(words, bytes, sizeof(words));
	saved_put(&d->saved, words);
}

void duties_init(struct duties *d, uint64_t now, volatile uint32_t *area, bool power_came_on,
		 bool can_cut, bool button)
{
	uint32_t words[SAVED_PAYLOAD_WORDS];
	uint8_t bytes[SAVED_PAYLOAD_BYTES];

	memset(d, 0, sizeof(*d));
	fan_regs_init(&d->fan);
	light_regs_init(&d->light);
	button_init(&d->button, now, button);
	d->can_cut = can_cut;
	d->measure_next = now;
	d->restored = saved_open(&d->saved, area, power_came_on, words);
	/* With the copy lost in a mere reset, Linux may be running: no sign of life. */
	d->light.written = !power_came_on;
	if (d->restored) {
		memcpy(bytes, words, sizeof(bytes));
		fan_regs_restore(&d->fan, bytes);
		memcpy(d->light.reg, &bytes[SAVED_AT_LIGHT], LIGHT_REGS);
		d->fan.drive_written = (bytes[SAVED_AT_FLAGS] & FLAG_DRIVE_WRITTEN) != 0u;
		d->fallback = (bytes[SAVED_AT_FLAGS] & FLAG_FALLBACK) != 0u;
		d->light.written = (bytes[SAVED_AT_FLAGS] & FLAG_STARTING) == 0u;
	}
}

/*
 * Follow the processor's supply. Its absence is shown only if it never appeared,
 * as Linux may be shut down on purpose later. The fan's fallback starts once the
 * supply has lasted, and ends when Linux takes over or the supply goes. In the
 * first SUPPLY_GRACE_US an absent supply may only be late, so a fallback that was
 * running before a reset is kept until then.
 */
static void follow_supply(struct duties *d, uint64_t now, bool present)
{
	if (present && !d->supply) {
		d->supply_since = now;
	}
	d->supply = present;
	d->supply_seen = d->supply_seen || present;
	d->supply_missing = !d->supply_seen && now >= SUPPLY_GRACE_US;

	if (d->fan.drive_written) {
		d->fallback = false;
	} else if (present) {
		d->fallback = d->fallback || now - d->supply_since >= FAN_FALLBACK_US;
	} else if (d->supply_seen || now >= SUPPLY_GRACE_US) {
		d->fallback = false;
	}
}

/*
 * Turn the last measurement into the chip's count: the clock counts of one
 * revolution, scaled so that count = 3932160 * range / revolutions per minute.
 * A fan too slow for that shows FAN_COUNT_SLOWEST, below the count of a stopped one;
 * d->rpm keeps the true speed.
 */
static void show_speed(struct duties *d, uint32_t stamp_hz)
{
	uint64_t count;

	d->rpm = 0;
	if (d->turned_pulses == 0u || d->turned_counts == 0u) {
		d->fan.speed = FAN_SPEED_STOPPED;
		return;
	}
	d->rpm = (uint32_t)(UINT64_C(60) * d->turned_pulses * stamp_hz /
			    ((uint64_t)FAN_PULSES_PER_REV * d->turned_counts));
	count = (UINT64_C(3932160) / 60u * fan_regs_range(&d->fan) * FAN_PULSES_PER_REV *
			 d->turned_counts +
		 (uint64_t)d->turned_pulses * stamp_hz / 2u) /
		((uint64_t)d->turned_pulses * stamp_hz);
	d->fan.speed = (uint16_t)((count > FAN_COUNT_SLOWEST ? FAN_COUNT_SLOWEST : count) << 3);
}

/*
 * Measure the fan from the last pulse of one period to the last pulse of the next.
 * No pulse in a whole period means it is stopped, and then the next pulse only
 * gives a point to measure from.
 */
static void measure_fan(struct duties *d, uint64_t now, const struct duties_inputs *in)
{
	uint32_t pulses = in->pulses - d->measure_pulses;

	if (now >= d->measure_next) {
		d->measure_next = now + DUTIES_PERIOD_US;
		d->turned_pulses = d->measure_ready ? pulses : 0u;
		d->turned_counts = in->pulse_stamp - d->measure_stamp;
		d->measure_ready = pulses != 0u;
		d->measure_pulses = in->pulses;
		d->measure_stamp = in->pulse_stamp;
	}
	show_speed(d, in->stamp_hz);
}

/*
 * Restart the board, once for each press. The lockout is checked here again, so
 * that no mistake elsewhere can cut the power while a faulty board is being reached.
 */
static void restart(struct duties *d, uint64_t now, enum restart_reason reason)
{
	if (d->restart_done || now < BUTTON_LOCKOUT_US) {
		return;
	}
	d->restart_done = true;
	d->reason = reason;
	d->restart_time = now;
	d->restart_count++;
	d->cut = d->cut || d->can_cut;
}

static void set_light(uint8_t level[LIGHT_LINES], unsigned int light, bool red, bool green)
{
	level[light * 3u] = red ? LEVEL_FULL : 0u;
	level[light * 3u + 1u] = green ? LEVEL_FULL : 0u;
	level[light * 3u + 2u] = 0;
}

static uint64_t earlier(uint64_t a, uint64_t b)
{
	return a < b ? a : b;
}

/*
 * Choose what the lights show: the button first, then the supply, then Linux. Until
 * Linux has written, its registers leave all lights off, and light 0 is dim white.
 */
static void show_lights(struct duties *d, uint64_t now, struct duties_outputs *out)
{
	uint64_t change;
	enum button_stage stage = button_stage(&d->button, now, &change);

	out->next = earlier(out->next, change);
	out->next = earlier(out->next, light_regs_levels(&d->light, now, out->level));
	d->owner = OWNER_LINUX;
	if (stage == BUTTON_YELLOW_LIT || stage == BUTTON_YELLOW_DARK) {
		d->owner = OWNER_BUTTON;
		set_light(out->level, 0, stage == BUTTON_YELLOW_LIT, stage == BUTTON_YELLOW_LIT);
	} else if (stage == BUTTON_RED || stage == BUTTON_RESTART) {
		d->owner = OWNER_BUTTON;
		for (unsigned int light = 0; light < LIGHT_LINES / 3u; light++) {
			set_light(out->level, light, true, false);
		}
	} else if (d->supply_missing) {
		uint64_t shown = now - SUPPLY_GRACE_US;

		d->owner = OWNER_SUPPLY;
		set_light(out->level, 0, shown / LIGHT_BLINK_HALF_US % 2u == 0u, false);
		out->next = earlier(out->next, now - shown % LIGHT_BLINK_HALF_US +
						       LIGHT_BLINK_HALF_US);
	} else if (!d->light.written) {
		d->owner = OWNER_START;
		memset(out->level, START_LEVEL, 3);
	}
	if (stage == BUTTON_RESTART) {
		restart(d, now, RESTART_BUTTON_HELD);
	} else if (stage == BUTTON_IDLE) {
		d->restart_done = false;
	}
}

void duties_poll(struct duties *d, uint64_t now, const struct duties_inputs *in,
		 struct duties_outputs *out)
{
	button_sample(&d->button, now, in->button);
	follow_supply(d, now, in->supply);
	measure_fan(d, now, in);

	out->next = d->measure_next;
	if (now < SUPPLY_GRACE_US) {
		out->next = earlier(out->next, SUPPLY_GRACE_US);
	}
	show_lights(d, now, out);
	out->button = d->button.pressed;
	out->cut = d->cut;
	out->fan_drive = d->fan.drive_written ? d->fan.reg[FAN_REG_DRIVE]
			 : d->fallback        ? FAN_QUIET_DRIVE
					      : 0u;
	save(d);
}

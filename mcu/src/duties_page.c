/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Values for the status page from the board duties. See duties_page.h.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include "board_duties.h"
#include "duties_page.h"

/* Called from the main thread only, once for each value on the page. */
static struct board_duties_state state;

int duties_lookup(const char *name, char *buf, size_t cap)
{
	static const char *const shown_by[] = {
		[BOARD_DUTIES_LIGHTS_LINUX] = "Linux",
		[BOARD_DUTIES_LIGHTS_SUPPLY] = "the supply signal",
		[BOARD_DUTIES_LIGHTS_BUTTON] = "the power button",
		[BOARD_DUTIES_LIGHTS_START] = "the starting signal",
	};

	board_duties_get(&state);
	if (strcmp(name, "duty_fan") == 0) {
		return snprintf(buf, cap, "%u RPM at %u of 255, set by %s",
				(unsigned int)state.fan_rpm, (unsigned int)state.fan_drive,
				state.fan_fallback ? "the fallback"
				: state.fan_written_by_linux ? "Linux" : "nobody yet");
	}
	if (strcmp(name, "duty_fan_pulses") == 0) {
		return snprintf(buf, cap, "%u", (unsigned int)state.fan_pulses);
	}
	if (strcmp(name, "duty_lights") == 0) {
		return snprintf(buf, cap, "shown by %s, %s, %u interrupts",
				state.lights_shown_by < ARRAY_SIZE(shown_by)
				? shown_by[state.lights_shown_by] : "an unnamed user",
				state.dimming ? "dimming" : "not dimming",
				(unsigned int)state.dimming_interrupts);
	}
	if (strcmp(name, "duty_button") == 0) {
		return state.button_pressed
			? snprintf(buf, cap, "pressed for %u ms, %s", (unsigned int)state.button_held_ms,
				   state.button_counts ? "counts" : "does not count")
			: snprintf(buf, cap, "released");
	}
	if (strcmp(name, "duty_supply") == 0) {
		return snprintf(buf, cap, "%s, %s", state.supply_present ? "present" : "absent",
				state.supply_seen ? "seen since start" : "never seen since start");
	}
	if (strcmp(name, "duty_restarts") == 0) {
		return state.restarts == 0u
			? snprintf(buf, cap, "none due; this image %s cut the power",
				   state.can_cut_power ? "can" : "cannot")
			: snprintf(buf, cap, "%u due, the last %u s after start; this image %s cut the power",
				   (unsigned int)state.restarts,
				   (unsigned int)(state.restart_time_ms / 1000u),
				   state.can_cut_power ? "can" : "cannot");
	}
	if (strcmp(name, "duty_faults") == 0) {
		return snprintf(buf, cap, "0x%x; settings %s, power %s", (unsigned int)state.faults,
				state.settings_restored ? "kept" : "new",
				state.power_came_on ? "came on" : "stayed on");
	}
	return -1;
}

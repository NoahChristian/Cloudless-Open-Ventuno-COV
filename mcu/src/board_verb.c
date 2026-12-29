/*
 * The board verb: the fan's drive and counted speed, and the level of each
 * light line, in plain units.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Linux's own fan and light drivers talk to chips this board does not have,
 * and see only what those chips' registers can hold. This verb reports the
 * state itself. It only reads: Linux's drivers stay in charge of both.
 *
 * Wire format: docs/PROTOCOL.md, "Board verb".
 */

#include "board_verb.h"

#include <string.h>

#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include "board_duties.h"
#include "linkverb.h"

#define LAYOUT 1u

#define FLAG_FAN_BY_LINUX BIT(0)
#define FLAG_FAN_FALLBACK BIT(1)
#define FLAG_DIMMING      BIT(2)

/* Where each part sits in the reply. */
#define AT_LAYOUT   0
#define AT_FLAGS    1
#define AT_TIME     2
#define AT_DRIVE    10
#define AT_RPM      11
#define AT_PULSES   15
#define AT_SHOWN_BY 19
#define AT_LEVELS   20
#define REPLY_LEN   (AT_LEVELS + BOARD_DUTIES_LIGHT_LINES)

/* Too large for the stack. Verbs run on the main thread only. */
static struct board_duties_state state;

uint8_t board_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		   uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	ARG_UNUSED(args);

	*out_len = 0;
	if (args_len != 0u) {
		return LINKV_S_BAD_ARGS;
	}
	if (out_cap < REPLY_LEN) {
		return LINKV_S_TOO_BIG;
	}
	board_duties_get(&state);
	out[AT_LAYOUT] = LAYOUT;
	out[AT_FLAGS] = (state.fan_written_by_linux ? FLAG_FAN_BY_LINUX : 0u) |
			(state.fan_fallback ? FLAG_FAN_FALLBACK : 0u) |
			(state.dimming ? FLAG_DIMMING : 0u);
	sys_put_le64(state.time_ms, &out[AT_TIME]);
	out[AT_DRIVE] = state.fan_drive;
	sys_put_le32(state.fan_rpm, &out[AT_RPM]);
	sys_put_le32(state.fan_pulses, &out[AT_PULSES]);
	out[AT_SHOWN_BY] = (uint8_t)state.lights_shown_by;
	memcpy(&out[AT_LEVELS], state.light_level, BOARD_DUTIES_LIGHT_LINES);
	*out_len = REPLY_LEN;
	return LINKV_S_OK;
}

/*
 * The gpio verb: the board's header pins, read and driven from Linux
 * (image 0.6.14).
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * ONLY THE PINS THE BOARD DEFINITION LISTS. The table below is built from
 * header-gpios and header-pins under zephyr,user in
 * boards/cov/ventunoq_mcu/ventunoq_mcu.dts, and a pin is addressed by its
 * Arduino number. Every other pin - the link's, the handshake lines', USB,
 * Serial Wire Debug (SWD), CAN, I2C, the fan, the lights, the power button,
 * and A0 and A1, which the converters and the DAC use - is in no row, so
 * no request can reach it. tools/gpiocheck.py keeps the two sets apart.
 *
 * A pin starts released, in analog mode as at reset, and keeps the mode a
 * request gives it until another request or a reset of the MCU.
 *
 * Wire format: docs/PROTOCOL.md, "GPIO verb".
 */

#include "gpio_verb.h"

#include <stdio.h>
#include <string.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#include "acq_run.h"
#include "linkverb.h"

#define USER DT_PATH(zephyr_user)

#define OP_LIST  0u
#define OP_MODE  1u
#define OP_READ  2u
#define OP_WRITE 3u

#define MODE_RELEASED   0u
#define MODE_INPUT      1u
#define MODE_PULL_UP    2u
#define MODE_PULL_DOWN  3u
#define MODE_OUTPUT     4u
#define MODE_OPEN_DRAIN 5u

/* The level a released pin reports: its input buffer is off. */
#define LEVEL_NONE 0xFFu

#define HDR_SPEC(node, prop, idx) GPIO_DT_SPEC_GET_BY_IDX(node, prop, idx),

static const struct gpio_dt_spec pins[] = {
	DT_FOREACH_PROP_ELEM(USER, header_gpios, HDR_SPEC)
};
static const uint8_t numbers[] = DT_PROP(USER, header_pins);
BUILD_ASSERT(ARRAY_SIZE(pins) == ARRAY_SIZE(numbers),
	     "every header pin has its Arduino number");

static uint8_t mode[ARRAY_SIZE(pins)];

static int find(uint8_t number)
{
	for (size_t i = 0; i < ARRAY_SIZE(numbers); i++) {
		if (numbers[i] == number) {
			return (int)i;
		}
	}
	return -1;
}

static uint8_t level_of(size_t i)
{
	int v;

	if (mode[i] == MODE_RELEASED) {
		return LEVEL_NONE;
	}
	v = gpio_pin_get_raw(pins[i].port, pins[i].pin);
	return v < 0 ? LEVEL_NONE : (uint8_t)(v != 0);
}

/* number(1) mode(1) level(1), the answer to every op but the list. */
static uint8_t state(size_t i, uint8_t *out, size_t *out_len)
{
	out[0] = numbers[i];
	out[1] = mode[i];
	out[2] = level_of(i);
	*out_len = 3u;
	return LINKV_S_OK;
}

/* A refusal: the status, and the reason as text in the reply. */
static uint8_t refuse(uint8_t status, uint8_t *out, size_t out_cap, size_t *out_len,
		      unsigned int number, const char *why)
{
	int n = snprintf((char *)out, out_cap, "pin %u %s", number, why);

	*out_len = (n > 0 && (size_t)n < out_cap) ? (size_t)n : 0u;
	return status;
}

static int set_mode(size_t i, uint8_t m, uint8_t level)
{
	static const gpio_flags_t flags[] = {
		[MODE_RELEASED] = GPIO_DISCONNECTED,
		[MODE_INPUT] = GPIO_INPUT,
		[MODE_PULL_UP] = GPIO_INPUT | GPIO_PULL_UP,
		[MODE_PULL_DOWN] = GPIO_INPUT | GPIO_PULL_DOWN,
		[MODE_OUTPUT] = GPIO_OUTPUT,
		[MODE_OPEN_DRAIN] = GPIO_OUTPUT | GPIO_OPEN_DRAIN,
	};
	gpio_flags_t f = flags[m];

	/* An output's first level is set as it becomes one, so it never
	 * drives the other level for an instant. */
	if (m == MODE_OUTPUT || m == MODE_OPEN_DRAIN) {
		f |= level ? GPIO_OUTPUT_INIT_HIGH : GPIO_OUTPUT_INIT_LOW;
	}
	if (!device_is_ready(pins[i].port)) {
		return -ENODEV;
	}
	return gpio_pin_configure(pins[i].port, pins[i].pin, f);
}

bool gpio_verb_released(uint8_t number)
{
	int i = find(number);

	return i < 0 || mode[i] == MODE_RELEASED;
}

uint8_t gpio_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		  uint8_t *out, size_t out_cap, size_t *out_len)
{
	int i;

	ARG_UNUSED(ctx);
	*out_len = 0;
	if (args_len < 1u || out_cap < 1u + 3u * ARRAY_SIZE(pins)) {
		return LINKV_S_BAD_ARGS;
	}
	if (args[0] == OP_LIST) {
		if (args_len != 1u) {
			return LINKV_S_BAD_ARGS;
		}
		out[0] = (uint8_t)ARRAY_SIZE(pins);
		for (size_t k = 0; k < ARRAY_SIZE(pins); k++) {
			out[1u + 3u * k] = numbers[k];
			out[2u + 3u * k] = mode[k];
			out[3u + 3u * k] = level_of(k);
		}
		*out_len = 1u + 3u * ARRAY_SIZE(pins);
		return LINKV_S_OK;
	}
	if (args_len < 2u) {
		return LINKV_S_BAD_ARGS;
	}
	i = find(args[1]);
	if (i < 0) {
		return refuse(LINKV_S_BAD_ARGS, out, out_cap, out_len,
			      args[1], "is not a header pin this image drives");
	}
	switch (args[0]) {
	case OP_MODE:
		/* number mode [level]: level only for an output, 0 if absent. */
		if (args_len != 3u && args_len != 4u) {
			return LINKV_S_BAD_ARGS;
		}
		if (args[2] > MODE_OPEN_DRAIN || (args_len == 4u && args[3] > 1u)) {
			return LINKV_S_BAD_ARGS;
		}
		/* A pin a live run samples stays analog until the run ends. */
		if (acq_run_uses_pin(args[1])) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      args[1], "is sampled by a live acq run; stop it first");
		}
		if (set_mode((size_t)i, args[2], args_len == 4u ? args[3] : 0u) != 0) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      args[1], "was refused that mode by the GPIO driver");
		}
		mode[i] = args[2];
		return state((size_t)i, out, out_len);
	case OP_READ:
		if (args_len != 2u) {
			return LINKV_S_BAD_ARGS;
		}
		if (mode[i] == MODE_RELEASED) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      args[1], "is released; set a mode first");
		}
		return state((size_t)i, out, out_len);
	case OP_WRITE:
		if (args_len != 3u || args[2] > 1u) {
			return LINKV_S_BAD_ARGS;
		}
		if (mode[i] != MODE_OUTPUT && mode[i] != MODE_OPEN_DRAIN) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      args[1], "is not an output");
		}
		if (gpio_pin_set_raw(pins[i].port, pins[i].pin, args[2]) != 0) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      args[1], "was refused the write by the GPIO driver");
		}
		return state((size_t)i, out, out_len);
	default:
		return LINKV_S_BAD_ARGS;
	}
}

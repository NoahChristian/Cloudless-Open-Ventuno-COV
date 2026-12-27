/*
 * The gpio verb: the header pins, read and driven from Linux. See
 * gpio_verb.c and docs/PROTOCOL.md, "GPIO verb".
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef GPIO_VERB_H
#define GPIO_VERB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The `gpio` verb, in shared/linkverb.h's shape. */
uint8_t gpio_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		  uint8_t *out, size_t out_cap, size_t *out_len);

/* Whether the pin with this Arduino number is released: not on the verb's
 * list, or on it in no mode but released. acq samples only such pins
 * (acq_run.c). Main thread only. */
bool gpio_verb_released(uint8_t number);

#endif /* GPIO_VERB_H */

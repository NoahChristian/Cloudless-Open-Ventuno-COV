/*
 * The MCU's analog-to-digital converter through the acq seam. See
 * acq_run.c and docs/notes/mcu/acq_run.md.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef ACQ_RUN_H
#define ACQ_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>

/* The stream number acquisition blocks carry (shared/linkstream.h). */
#define ACQ_RUN_STREAM 3u

/* `wake` is given each time a transfer's worth of blocks is ready to send,
 * and when a run ends. */
int acq_run_init(struct k_sem *wake);

/* Main thread, after each wake: send one waiting transfer, if the link has
 * room for it. */
void acq_run_service(void);

/* The `acq` verb, in shared/linkverb.h's shape. */
uint8_t acq_run_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len);

/* Whether a live run samples the pin with this Arduino number. The gpio
 * verb refuses to change such a pin (gpio_verb.c). Main thread only. */
bool acq_run_uses_pin(uint8_t number);

#endif /* ACQ_RUN_H */

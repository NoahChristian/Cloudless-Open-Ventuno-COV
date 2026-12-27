/*
 * The handshake lines to the Linux processor. See handshake.c and
 * docs/notes/mcu/handshake.md.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef HANDSHAKE_H
#define HANDSHAKE_H

#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>

/* The stream number test blocks carry (shared/linkstream.h). */
#define HS_STREAM 2u

/* Configure the three lines; `wake` is given on every wake-line edge and
 * every producer tick. 0, or a negative errno from the GPIO driver. */
int hs_init(struct k_sem *wake);

/* Main thread, after each wake: drive the ready line from the link's state,
 * make the blocks that are due, and drive the attention line. */
void hs_service(void);

/* Main thread: one return from the wait, counted for the idle check. */
void hs_count_loop_wake(void);

/* Verbs, in the shape shared/linkverb.h calls. hs_take_verb sends blocks on
 * the bulk link, so the caller registers it only for frames from there. */
uint8_t hs_pend_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len);
uint8_t hs_take_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len);
uint8_t hs_stat_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len);

/* The status page's handshake values; -1 for a name that is not one. */
int hs_lookup(const char *name, char *buf, size_t cap);

#endif /* HANDSHAKE_H */

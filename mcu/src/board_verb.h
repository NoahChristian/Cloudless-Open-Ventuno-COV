/*
 * The board verb: what the fan and the lights are really doing, read from
 * Linux. See board_verb.c and docs/PROTOCOL.md, "Board verb".
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef BOARD_VERB_H
#define BOARD_VERB_H

#include <stddef.h>
#include <stdint.h>

/* The `board` verb, in shared/linkverb.h's shape. */
uint8_t board_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		   uint8_t *out, size_t out_cap, size_t *out_len);

#endif /* BOARD_VERB_H */

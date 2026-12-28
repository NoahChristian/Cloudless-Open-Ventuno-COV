/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * The board duties' state (mcu/duties/) as values for the status page, so that
 * Linux can read it.
 */
#ifndef DUTIES_PAGE_H
#define DUTIES_PAGE_H

#include <stddef.h>

/* A value whose name starts with "duty_". Returns its length, or -1 for a name
 * not known, as src/main.c's lookup() does. */
int duties_lookup(const char *name, char *buf, size_t cap);

#endif

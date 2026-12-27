/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Declarations only, for DSP builds with no C library; see stdio.h here.
 */
#ifndef COV_DSPINC_STRING_H
#define COV_DSPINC_STRING_H

#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
size_t strlen(const char *s);

#endif

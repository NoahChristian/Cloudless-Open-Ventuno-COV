/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * The board's FastRPC library, libcdsprpc.so.1, opened with dlopen for the
 * Linux side of a QAIC-generated interface. See remote_dl.c.
 */
#ifndef COV_REMOTE_DL_H
#define COV_REMOTE_DL_H

#include <remote.h>

/* Opens libcdsprpc.so.1 and finds the calls below in it. Returns 0, or -1
 * after printing why. */
int remote_dl_load(void);

#endif

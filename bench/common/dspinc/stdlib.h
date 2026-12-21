/* SPDX-License-Identifier: MIT
 *
 * Declarations only, for DSP builds with no C library; see stdio.h here.
 */
#ifndef COV_DSPINC_STDLIB_H
#define COV_DSPINC_STDLIB_H

#include <stddef.h>

void *malloc(size_t n);
void free(void *p);

#endif

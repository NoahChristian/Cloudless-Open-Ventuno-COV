/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * A compute digital signal processor (DSP) module with no imports, built
 * with upstream clang for Hexagon and never signed. tools/dspcheck.py loads
 * it through FastRPC to answer the Phase 1 question: does the stock image
 * run unsigned user code on the compute DSP. See docs/notes/bench/dsp.md,
 * "What the check proves".
 *
 * The methods of covdsp.idl. QAIC generates the skel that unpacks
 * FastRPC's arguments and calls them; see the note's "Interfaces generated
 * by QAIC".
 */
#include <stdint.h>

#include "covdsp.h"

#define COV_MAGIC 0x434f5644u
#define COV_EBADPARM 14

/* User-mode cycle counter: a value only the DSP can produce. */
static uint32_t upcycle_lo(void)
{
	uint32_t v;
	__asm__ volatile("%0 = upcyclelo" : "=r"(v));
	return v;
}

int covdsp_open(const char *uri, remote_handle64 *h)
{
	(void)uri;
	*h = COV_MAGIC;
	return 0;
}

int covdsp_close(remote_handle64 h)
{
	(void)h;
	return 0;
}

int covdsp_check(remote_handle64 h, const unsigned int *x, int xLen,
                 unsigned int *sum, unsigned int *mix, unsigned int *magic,
                 unsigned int *cycles)
{
	if (h != COV_MAGIC || xLen < 0)
		return COV_EBADPARM;
	uint32_t t0 = upcycle_lo(), s = 0, m = 0;
	for (int i = 0; i < xLen; i++) {
		s += x[i];
		m = ((m << 5) | (m >> 27)) ^ x[i];
	}
	*sum = s;
	*mix = m;
	*magic = COV_MAGIC;
	*cycles = upcycle_lo() - t0;
	return 0;
}

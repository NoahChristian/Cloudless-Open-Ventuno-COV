/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * shared/dspref.c includes <math.h> for the FFT twiddles, and the compute
 * DSP build has no C library. These declarations let it compile; the only
 * caller, dspref_fft_twiddles, is discarded at link because nothing on the
 * DSP calls it: the twiddles come from Linux. If it were kept, the module
 * would import cos and sin and the link check in tools/hvxbench.py fails.
 */
#ifndef COV_HVX_MATH_H
#define COV_HVX_MATH_H

double cos(double);
double sin(double);

#endif

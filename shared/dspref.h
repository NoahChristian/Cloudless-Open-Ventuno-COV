/*
 * dspref - the four reference kernels every compute engine is checked against.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * A 64-tap finite impulse response (FIR) filter, a 4096-point fast Fourier
 * transform (FFT), decimate-by-16, and 24-bit converter samples to 32-bit
 * floating point. Plain single-precision C with no intrinsics: this is the
 * CPU result in docs/PLAN.md Phases 1 and 8, so it is written to be obviously
 * correct, and every faster engine must reproduce its output.
 *
 * Platform-free standard C: no allocation, no input or output. The FFT needs
 * cosf and sinf, so a program using it links the C math library.
 * See docs/notes/shared/dspref.md, "Why these four".
 */

#ifndef DSPREF_H
#define DSPREF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The sizes docs/PLAN.md names. The functions accept others. */
#define DSPREF_FIR_TAPS   64u
#define DSPREF_FFT_N      4096u
#define DSPREF_DECIMATE_M 16u

#define DSPREF_OK      0
#define DSPREF_E_ARG (-1)

/*
 * FIR: y[i] = sum over k of h[k] * x[i + taps - 1 - k], for i in 0..n-1.
 *
 * `x` holds taps - 1 samples of history followed by the n new ones, so it is
 * n + taps - 1 long. A stream is filtered in blocks by carrying the last
 * taps - 1 inputs forward as the next block's history; the result is
 * bit-identical to one call over the whole stream.
 */
void dspref_fir(const float *h, size_t taps, const float *x, size_t n,
                float *y);

/*
 * Decimate by m: the FIR above, evaluated only at every m-th output, so
 * y[j] = fir output i = j * m, for j in 0..n/m-1. n must be a multiple of
 * m. The arithmetic is the same as dspref_fir, in the same order, so the
 * outputs equal the corresponding FIR outputs exactly.
 */
int dspref_decimate(const float *h, size_t taps, size_t m, const float *x,
                    size_t n, float *y);

/*
 * FFT: complex, forward, in place, radix-2, n a power of two from 2 up.
 * `re` and `im` are n long. `tw` is n/2 complex twiddles from
 * dspref_fft_twiddles, interleaved re, im. No scaling: a cosine of
 * amplitude A at bin b appears as A * n / 2 at bins b and n - b.
 */
int dspref_fft_twiddles(float *tw, size_t n);
int dspref_fft(float *re, float *im, size_t n, const float *tw);

/*
 * 24-bit converter samples to float in [-1, 1). Takes the low 24 bits of
 * each value as two's complement, so a raw register read and a value
 * already sign-extended into an int32_t (as `acq` carries them) give the
 * same result. Exact: every 24-bit value is representable in a float.
 */
void dspref_s24_to_f32(const int32_t *x, size_t n, float *y);

int dspref_selftest(void);
extern const char *dspref_selftest_failed_case;

#ifdef __cplusplus
}
#endif

#endif /* DSPREF_H */

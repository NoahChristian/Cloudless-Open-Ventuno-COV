/*
 * dspref - reference kernels. See dspref.h.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "dspref.h"

#include <math.h>

/* One FIR output. Shared by the filter and the decimator so both perform
 * the same operations in the same order and agree bit for bit. */
static float fir_one(const float *h, size_t taps, const float *newest)
{
	float acc = 0.0f;
	size_t k;

	for (k = 0; k < taps; k++) {
		acc += h[k] * newest[-(ptrdiff_t)k];
	}
	return acc;
}

void dspref_fir(const float *h, size_t taps, const float *x, size_t n,
                float *y)
{
	size_t i;

	for (i = 0; i < n; i++) {
		y[i] = fir_one(h, taps, &x[i + taps - 1u]);
	}
}

int dspref_decimate(const float *h, size_t taps, size_t m, const float *x,
                    size_t n, float *y)
{
	size_t j;

	if (m == 0u || taps == 0u || n % m != 0u) {
		return DSPREF_E_ARG;
	}
	for (j = 0; j < n / m; j++) {
		y[j] = fir_one(h, taps, &x[j * m + taps - 1u]);
	}
	return DSPREF_OK;
}

static int power_of_two(size_t n)
{
	return n >= 2u && (n & (n - 1u)) == 0u;
}

int dspref_fft_twiddles(float *tw, size_t n)
{
	const double two_pi = 6.283185307179586476925286766559;
	size_t k;

	if (!power_of_two(n)) {
		return DSPREF_E_ARG;
	}
	for (k = 0; k < n / 2u; k++) {
		double a = two_pi * (double)k / (double)n;

		tw[2u * k] = (float)cos(a);
		tw[2u * k + 1u] = (float)-sin(a);
	}
	return DSPREF_OK;
}

int dspref_fft(float *re, float *im, size_t n, const float *tw)
{
	size_t i, j, bit, len;

	if (!power_of_two(n)) {
		return DSPREF_E_ARG;
	}

	/* Bit-reversed order, so the butterflies below run in place. */
	for (i = 1, j = 0; i < n; i++) {
		for (bit = n >> 1; j & bit; bit >>= 1) {
			j ^= bit;
		}
		j |= bit;
		if (i < j) {
			float t = re[i];

			re[i] = re[j];
			re[j] = t;
			t = im[i];
			im[i] = im[j];
			im[j] = t;
		}
	}

	for (len = 2; len <= n; len <<= 1) {
		size_t half = len >> 1;
		size_t step = n / len;

		for (i = 0; i < n; i += len) {
			for (j = 0; j < half; j++) {
				float wr = tw[2u * j * step];
				float wi = tw[2u * j * step + 1u];
				size_t a = i + j;
				size_t b = a + half;
				float vr = re[b] * wr - im[b] * wi;
				float vi = re[b] * wi + im[b] * wr;

				re[b] = re[a] - vr;
				im[b] = im[a] - vi;
				re[a] = re[a] + vr;
				im[a] = im[a] + vi;
			}
		}
	}
	return DSPREF_OK;
}

void dspref_s24_to_f32(const int32_t *x, size_t n, float *y)
{
	size_t i;

	for (i = 0; i < n; i++) {
		uint32_t u = (uint32_t)x[i] & 0xFFFFFFu;
		int32_t v = (u & 0x800000u) != 0u ? (int32_t)u - 0x1000000
		                                   : (int32_t)u;

		y[i] = (float)v * (1.0f / 8388608.0f);
	}
}

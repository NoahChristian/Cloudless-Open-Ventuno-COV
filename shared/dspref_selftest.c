/*
 * dspref selftest - each kernel against an answer it did not compute.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * The FIR and the FFT are checked against direct sums in double precision,
 * the FFT also against closed forms (a single tone, Parseval's theorem),
 * the decimator against the FIR, and the 24-bit conversion against values
 * worked by hand. Bad sizes must be refused.
 */

#include "dspref.h"

#include <math.h>
#include <string.h>

const char *dspref_selftest_failed_case = NULL;

#define CHECK(cond, name)                                           \
	do {                                                        \
		if (!(cond)) {                                      \
			if (dspref_selftest_failed_case == NULL) {  \
				dspref_selftest_failed_case = (name); \
			}                                           \
			fails++;                                    \
		}                                                   \
	} while (0)

#define TAPS DSPREF_FIR_TAPS
#define N    DSPREF_FFT_N
#define M    DSPREF_DECIMATE_M
#define BLK  1024u

static uint32_t rng_state;

/* Uniform in [-1, 1), from xorshift32, so every run sees the same input. */
static float rnd(void)
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 17;
	rng_state ^= rng_state << 5;
	return (float)((double)rng_state / 2147483648.0 - 1.0);
}

static float h[TAPS];
static float x[BLK + TAPS - 1u];
static float y[BLK];
static float y2[BLK];
static float re[N], im[N], re0[N], im0[N];
static float tw[N];

static int fir_cases(void)
{
	int fails = 0;
	double worst = 0.0;
	size_t i, k;

	rng_state = 12345u;
	for (k = 0; k < TAPS; k++) {
		h[k] = rnd();
	}

	/* An impulse returns the taps, exactly. */
	memset(x, 0, sizeof(x));
	x[TAPS - 1u] = 1.0f;
	dspref_fir(h, TAPS, x, BLK, y);
	for (k = 0; k < TAPS; k++) {
		CHECK(y[k] == h[k], "fir: impulse response is not the taps");
	}
	CHECK(y[TAPS] == 0.0f, "fir: impulse response longer than the taps");

	/* Against a direct sum in double. */
	for (i = 0; i < BLK + TAPS - 1u; i++) {
		x[i] = rnd();
	}
	dspref_fir(h, TAPS, x, BLK, y);
	for (i = 0; i < BLK; i++) {
		double ref = 0.0;

		for (k = 0; k < TAPS; k++) {
			ref += (double)h[k] * (double)x[i + TAPS - 1u - k];
		}
		if (fabs(ref - (double)y[i]) > worst) {
			worst = fabs(ref - (double)y[i]);
		}
	}
	CHECK(worst < 1e-5, "fir: differs from the double-precision sum");

	/* Two half blocks with carried history equal one whole block. */
	dspref_fir(h, TAPS, x, BLK / 2u, y2);
	dspref_fir(h, TAPS, &x[BLK / 2u], BLK / 2u, &y2[BLK / 2u]);
	CHECK(memcmp(y, y2, sizeof(y)) == 0, "fir: block split changes output");

	/* The decimator is the FIR at every M-th output, bit for bit. */
	CHECK(dspref_decimate(h, TAPS, M, x, BLK, y2) == DSPREF_OK,
	      "decimate: refused a valid call");
	for (i = 0; i < BLK / M; i++) {
		CHECK(y2[i] == y[i * M], "decimate: differs from the FIR");
	}
	CHECK(dspref_decimate(h, TAPS, M, x, BLK - 1u, y2) == DSPREF_E_ARG,
	      "decimate: accepted a length that is not a multiple of M");
	CHECK(dspref_decimate(h, TAPS, 0u, x, BLK, y2) == DSPREF_E_ARG,
	      "decimate: accepted M of zero");
	return fails;
}

static double dft_error(size_t n)
{
	const double two_pi = 6.283185307179586476925286766559;
	double worst = 0.0;
	size_t b, t;

	for (b = 0; b < n; b++) {
		double sr = 0.0, si = 0.0;

		for (t = 0; t < n; t++) {
			double a = two_pi * (double)((b * t) % n) / (double)n;

			sr += (double)re0[t] * cos(a) + (double)im0[t] * sin(a);
			si += (double)im0[t] * cos(a) - (double)re0[t] * sin(a);
		}
		if (fabs(sr - (double)re[b]) > worst) {
			worst = fabs(sr - (double)re[b]);
		}
		if (fabs(si - (double)im[b]) > worst) {
			worst = fabs(si - (double)im[b]);
		}
	}
	return worst;
}

static int fft_cases(void)
{
	const double two_pi = 6.283185307179586476925286766559;
	int fails = 0;
	size_t i, n;
	double e_time = 0.0, e_freq = 0.0, leak = 0.0;

	CHECK(dspref_fft_twiddles(tw, 3u) == DSPREF_E_ARG,
	      "fft: accepted 3 points");
	CHECK(dspref_fft(re, im, 1000u, tw) == DSPREF_E_ARG,
	      "fft: accepted 1000 points");

	/* Against a direct transform in double, at small sizes. */
	rng_state = 777u;
	for (n = 2; n <= 256u; n <<= 1) {
		for (i = 0; i < n; i++) {
			re0[i] = re[i] = rnd();
			im0[i] = im[i] = rnd();
		}
		dspref_fft_twiddles(tw, n);
		dspref_fft(re, im, n, tw);
		CHECK(dft_error(n) < 1e-4 * (double)n,
		      "fft: differs from the direct transform");
	}

	/* A cosine at bin 37 of 4096: n/2 at bins 37 and n - 37, near 0 elsewhere. */
	CHECK(dspref_fft_twiddles(tw, N) == DSPREF_OK, "fft: twiddles refused");
	for (i = 0; i < N; i++) {
		re[i] = (float)cos(two_pi * 37.0 * (double)i / (double)N);
		im[i] = 0.0f;
	}
	dspref_fft(re, im, N, tw);
	CHECK(fabs((double)re[37] - N / 2.0) < 0.05, "fft: tone amplitude");
	CHECK(fabs((double)re[N - 37u] - N / 2.0) < 0.05, "fft: tone mirror");
	for (i = 0; i < N; i++) {
		double mag = hypot((double)re[i], (double)im[i]);

		if (i != 37u && i != N - 37u && mag > leak) {
			leak = mag;
		}
	}
	CHECK(leak < 0.05, "fft: tone leaks into other bins");

	/* Parseval: energy in time times n equals energy in frequency. */
	rng_state = 4242u;
	for (i = 0; i < N; i++) {
		re[i] = rnd();
		im[i] = rnd();
		e_time += (double)re[i] * re[i] + (double)im[i] * im[i];
	}
	dspref_fft(re, im, N, tw);
	for (i = 0; i < N; i++) {
		e_freq += (double)re[i] * re[i] + (double)im[i] * im[i];
	}
	CHECK(fabs(e_freq / ((double)N * e_time) - 1.0) < 1e-5,
	      "fft: energy not preserved");
	return fails;
}

static int s24_cases(void)
{
	static const int32_t in[] = {
		0, 1, -1, 0x7FFFFF, -0x800000, 0x800000, 0xFFFFFF,
		0x12000001, (int32_t)0xABC00000u,
	};
	static const float want[] = {
		0.0f, 1.0f / 8388608.0f, -1.0f / 8388608.0f,
		8388607.0f / 8388608.0f, -1.0f, -1.0f, -1.0f / 8388608.0f,
		1.0f / 8388608.0f, -0.5f,
	};
	float out[sizeof(in) / sizeof(in[0])];
	int fails = 0;
	size_t i;

	dspref_s24_to_f32(in, sizeof(in) / sizeof(in[0]), out);
	for (i = 0; i < sizeof(in) / sizeof(in[0]); i++) {
		CHECK(out[i] == want[i], "s24: wrong value");
	}
	return fails;
}

int dspref_selftest(void)
{
	int fails = 0;

	dspref_selftest_failed_case = NULL;
	fails += fir_cases();
	fails += fft_cases();
	fails += s24_cases();
	return fails;
}

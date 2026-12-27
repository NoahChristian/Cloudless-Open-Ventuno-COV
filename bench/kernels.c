/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * Time the dspref reference kernels on the CPU of the machine it runs on.
 *
 *     kernels [--iters N] [--block N] [--cpu K] [--hold SECONDS]
 *
 * Built on the board by tools/kernelbench.py, which records the compiler and
 * flags beside the numbers. Linux only: it pins itself with
 * sched_setaffinity and times with CLOCK_MONOTONIC_RAW.
 *
 * The dspref selftest runs first, on this build, and a failure means no
 * timings are printed: a number for a kernel this compiler built wrong
 * measures nothing. Each call is timed alone and the distribution is
 * reported (minimum, median, 99th percentile), because a mean hides the
 * scheduler and frequency effects the later phases have to live with.
 *
 * With --hold, each kernel then runs for that long while board power is
 * read, beside an idle reading taken first (bench/power.h).
 */

#define _GNU_SOURCE

#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dspref.h"
#include "power.h"

#ifndef BENCH_CFLAGS
#define BENCH_CFLAGS "(not recorded)"
#endif

#define WARMUP 10
/* Untimed running before each kernel's timing, so it does not start from
 * an idle clock. See docs/notes/bench/engines.md, "Warm-up". */
#define WARMUP_NS 500000000ull

static uint32_t rng = 2463534242u;

static float rnd(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 17;
	rng ^= rng << 5;
	return (float)((double)rng / 2147483648.0 - 1.0);
}

static uint64_t now_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC_RAW, &t);
	return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a;
	uint64_t y = *(const uint64_t *)b;

	return x < y ? -1 : x > y;
}

/* Everything a kernel reads or writes, sized for the largest block. */
struct work {
	size_t block;
	float h[DSPREF_FIR_TAPS];
	float *x, *y, *re, *im, *tw;
	int32_t *raw;
	double sink;
};

enum kernel { K_FIR, K_DECIMATE, K_FFT, K_S24, K_COUNT };

static const char *const names[K_COUNT] = {
	"fir64", "decimate16", "fft4096", "s24_to_f32",
};

static size_t samples_per_call(enum kernel k, const struct work *w)
{
	return k == K_FFT ? DSPREF_FFT_N : w->block;
}

static void call(enum kernel k, struct work *w)
{
	size_t i;

	switch (k) {
	case K_FIR:
		dspref_fir(w->h, DSPREF_FIR_TAPS, w->x, w->block, w->y);
		w->sink += w->y[w->block - 1u];
		break;
	case K_DECIMATE:
		dspref_decimate(w->h, DSPREF_FIR_TAPS, DSPREF_DECIMATE_M, w->x,
		                w->block, w->y);
		w->sink += w->y[0];
		break;
	case K_FFT:
		/* Fresh input each call: an FFT of its own output grows. */
		for (i = 0; i < DSPREF_FFT_N; i++) {
			w->re[i] = w->x[i];
			w->im[i] = 0.0f;
		}
		dspref_fft(w->re, w->im, DSPREF_FFT_N, w->tw);
		w->sink += w->re[1];
		break;
	case K_S24:
		dspref_s24_to_f32(w->raw, w->block, w->y);
		w->sink += w->y[w->block - 1u];
		break;
	default:
		break;
	}
}

static void run(enum kernel k, struct work *w, size_t iters)
{
	uint64_t *ns = malloc(iters * sizeof(*ns));
	size_t i, n = samples_per_call(k, w);
	uint64_t med;

	if (ns == NULL) {
		fprintf(stderr, "kernels: out of memory\n");
		exit(1);
	}
	for (i = 0; i < WARMUP; i++) {
		call(k, w);
	}
	for (uint64_t until = now_ns() + WARMUP_NS; now_ns() < until;) {
		call(k, w);
	}
	for (i = 0; i < iters; i++) {
		uint64_t t0 = now_ns();

		call(k, w);
		ns[i] = now_ns() - t0;
	}
	qsort(ns, iters, sizeof(*ns), cmp_u64);
	med = ns[iters / 2u];
	printf("kernel %s samples=%zu iters=%zu cpu=%d min_ns=%llu "
	       "median_ns=%llu p99_ns=%llu msamples_per_s=%.2f\n",
	       names[k], n, iters, sched_getcpu(),
	       (unsigned long long)ns[0], (unsigned long long)med,
	       (unsigned long long)ns[(iters * 99u) / 100u],
	       med ? (double)n * 1000.0 / (double)med : 0.0);
	free(ns);
}

int main(int argc, char **argv)
{
	struct work w;
	size_t iters = 1000, i;
	int cpu = -1, a, k;
	double hold = 0.0, idle_w = -1.0;
	struct power_mean idle;

	memset(&w, 0, sizeof(w));
	w.block = 4096;
	for (a = 1; a < argc; a++) {
		if (strcmp(argv[a], "--iters") == 0 && a + 1 < argc) {
			iters = (size_t)strtoul(argv[++a], NULL, 10);
		} else if (strcmp(argv[a], "--block") == 0 && a + 1 < argc) {
			w.block = (size_t)strtoul(argv[++a], NULL, 10);
		} else if (strcmp(argv[a], "--cpu") == 0 && a + 1 < argc) {
			cpu = atoi(argv[++a]);
		} else if (strcmp(argv[a], "--hold") == 0 && a + 1 < argc) {
			hold = strtod(argv[++a], NULL);
		} else {
			fprintf(stderr, "usage: kernels [--iters N] [--block N] "
			                "[--cpu K] [--hold SECONDS]\n");
			return 2;
		}
	}
	if (iters < 100u || w.block < DSPREF_FFT_N ||
	    w.block % DSPREF_DECIMATE_M != 0u) {
		fprintf(stderr, "kernels: need iters >= 100 and a block of at "
		                "least %u, a multiple of %u\n",
		        DSPREF_FFT_N, DSPREF_DECIMATE_M);
		return 2;
	}
	if (cpu >= 0) {
		cpu_set_t set;

		CPU_ZERO(&set);
		CPU_SET(cpu, &set);
		if (sched_setaffinity(0, sizeof(set), &set) != 0) {
			perror("kernels: sched_setaffinity");
			return 1;
		}
	}

	if (dspref_selftest() != 0) {
		printf("selftest FAIL %s\n", dspref_selftest_failed_case);
		return 1;
	}
	printf("selftest pass\ncompiler %s\ncflags %s\n", __VERSION__,
	       BENCH_CFLAGS);

	w.x = malloc((w.block + DSPREF_FIR_TAPS - 1u) * sizeof(float));
	w.y = malloc(w.block * sizeof(float));
	w.re = malloc(DSPREF_FFT_N * sizeof(float));
	w.im = malloc(DSPREF_FFT_N * sizeof(float));
	w.tw = malloc(DSPREF_FFT_N * sizeof(float));
	w.raw = malloc(w.block * sizeof(int32_t));
	if (!w.x || !w.y || !w.re || !w.im || !w.tw || !w.raw) {
		fprintf(stderr, "kernels: out of memory\n");
		return 1;
	}
	for (i = 0; i < DSPREF_FIR_TAPS; i++) {
		w.h[i] = rnd() / (float)DSPREF_FIR_TAPS;
	}
	for (i = 0; i < w.block + DSPREF_FIR_TAPS - 1u; i++) {
		w.x[i] = rnd();
	}
	for (i = 0; i < w.block; i++) {
		w.raw[i] = (int32_t)(rnd() * 8388607.0f);
	}
	dspref_fft_twiddles(w.tw, DSPREF_FFT_N);
	if (hold > 0.0) {
		if (power_open() != 0) {
			printf("no %s power monitor\n", POWER_SENSOR);
			return 1;
		}
		idle_w = power_idle(5.0, &idle);
		printf("power_idle_w %.3f samples=%u\n", idle_w, idle.n);
	}

	for (k = 0; k < K_COUNT; k++) {
		run((enum kernel)k, &w, iters);
		if (hold > 0.0) {
			struct power_mean busy = { 0 };
			double until = power_now_s() + hold;
			size_t calls = 0;

			while (power_now_s() < until) {
				call((enum kernel)k, &w);
				calls++;
				power_sample(&busy);
			}
			printf("power kernel=%s cpu=%d idle_w=%.3f busy_w=%.3f "
			       "delta_w=%.3f samples=%u calls=%zu%s\n",
			       names[k], sched_getcpu(), idle_w, power_value(&busy),
			       power_value(&busy) - idle_w, busy.n, calls,
			       busy.failed ? " FAILED" : "");
		}
	}
	/* Printed so the compiler cannot discard the work being timed. */
	printf("sink %g\n", w.sink);
	return 0;
}

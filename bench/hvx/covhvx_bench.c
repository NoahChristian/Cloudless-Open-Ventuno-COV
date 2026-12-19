/* SPDX-License-Identifier: MIT
 *
 * Linux side of the compute digital signal processor (DSP) benchmark: run
 * each dspref kernel on the DSP, as dspref compiled for its scalar core and
 * as the Hexagon vector extensions (HVX) version, check every output against
 * dspref on this CPU, then time it.
 *
 *     covhvx_bench [--iters N] [--reps N] [--hold SECONDS]
 *
 * Inputs come from the same generator and seed as bench/kernels.c. A
 * kernel whose output differs from the CPU's is reported and not timed.
 *
 * Each kernel is timed per FastRPC call and per run inside one call;
 * --hold adds board power (bench/power.h).
 * See docs/notes/bench/hvx.md, "What each number includes".
 *
 * libcdsprpc is opened with dlopen; the declarations below are from the
 * BSD-licensed inc/remote.h of the FastRPC project, as in
 * bench/dsp/covdsp_probe.c.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dspref.h"
#include "power.h"

typedef uint64_t remote_handle64;
typedef struct { void *pv; size_t nLen; } remote_buf;
typedef union {
	remote_buf buf;
	uint32_t h;
	remote_handle64 h64;
	struct { int32_t fd; uint32_t offset; } dma;
} remote_arg;

#define SC_MAKE(m, in, out) ((((uint32_t)(m) & 0x1fu) << 24) | \
	(((uint32_t)(in) & 0xffu) << 16) | (((uint32_t)(out) & 0xffu) << 8))
#define DSPRPC_CONTROL_UNSIGNED_MODULE 2
#define CDSP_DOMAIN_ID 3
#define COV_MAGIC 0x43485658u
#define HVX_BIT 0x10u
#define BLOCK 4096u

typedef int (*ctl_fn)(uint32_t, void *, uint32_t);
typedef int (*open_fn)(const char *, remote_handle64 *);
typedef int (*inv_fn)(remote_handle64, uint32_t, remote_arg *);
typedef int (*close_fn)(remote_handle64);

static inv_fn inv;
static remote_handle64 handle;

enum { K_FIR, K_DECIMATE, K_FFT, K_S24, K_COUNT };
static const char *const names[K_COUNT] = {
	"fir64", "decimate16", "fft4096", "s24_to_f32",
};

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
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

	return x < y ? -1 : x > y;
}

/* One FastRPC call: kernel k, reps repetitions. Returns the rc, and the
 * DSP's cycle count through *cycles. */
static int dsp_run(uint32_t k, uint32_t reps, uint32_t n, const void *in,
                   size_t in_len, const float *coef, size_t coef_len,
                   float *out, size_t out_len, uint64_t *cycles)
{
	uint32_t prm[3] = { k, reps, n }, stats[4] = { 0 };
	remote_arg a[5];
	int rc;

	a[0].buf.pv = prm;
	a[0].buf.nLen = sizeof prm;
	a[1].buf.pv = (void *)in;
	a[1].buf.nLen = in_len;
	a[2].buf.pv = (void *)coef;
	a[2].buf.nLen = coef_len;
	a[3].buf.pv = out;
	a[3].buf.nLen = out_len;
	a[4].buf.pv = stats;
	a[4].buf.nLen = sizeof stats;
	rc = inv(handle, SC_MAKE(2, 3, 2), a);
	if (rc == 0 && (stats[2] != COV_MAGIC || stats[3] != 0u)) {
		rc = -1;
	}
	*cycles = (uint64_t)stats[1] << 32 | stats[0];
	return rc;
}

int main(int argc, char **argv)
{
	size_t iters = 200, reps = 200, i;
	double hold = 0.0, idle_w = -1.0;
	struct power_mean idle;
	int a, k, failed = 0;

	for (a = 1; a < argc; a++) {
		if (!strcmp(argv[a], "--iters") && a + 1 < argc) {
			iters = strtoul(argv[++a], NULL, 10);
		} else if (!strcmp(argv[a], "--reps") && a + 1 < argc) {
			reps = strtoul(argv[++a], NULL, 10);
		} else if (!strcmp(argv[a], "--hold") && a + 1 < argc) {
			hold = strtod(argv[++a], NULL);
		} else {
			fprintf(stderr, "usage: covhvx_bench [--iters N] [--reps N] "
			                "[--hold SECONDS]\n");
			return 2;
		}
	}
	if (iters < 100u || reps < 1u) {
		fprintf(stderr, "covhvx_bench: need --iters >= 100 and --reps >= 1\n");
		return 2;
	}

	void *lib = dlopen("libcdsprpc.so.1", RTLD_NOW);
	if (!lib) {
		printf("dlopen failed: %s\nresult ERROR\n", dlerror());
		return 3;
	}
	ctl_fn ctl = (ctl_fn)dlsym(lib, "remote_session_control");
	open_fn op = (open_fn)dlsym(lib, "remote_handle64_open");
	close_fn cl = (close_fn)dlsym(lib, "remote_handle64_close");
	inv = (inv_fn)dlsym(lib, "remote_handle64_invoke");
	if (!ctl || !op || !inv || !cl) {
		printf("missing symbol in libcdsprpc\nresult ERROR\n");
		return 3;
	}
	struct { int domain; int enable; } ureq = { CDSP_DOMAIN_ID, 1 };
	printf("session_control unsigned rc=0x%x\n",
	       ctl(DSPRPC_CONTROL_UNSIGNED_MODULE, &ureq, sizeof ureq));
	int rc = op("file:///libcovhvx_skel.so?covhvx_skel_handle_invoke"
	            "&_modver=1.0&_dom=cdsp", &handle);
	printf("open rc=0x%x\n", rc);
	if (rc) {
		printf("result REFUSED\n");
		return 2;
	}
	if (hold > 0.0) {
		if (power_open() != 0) {
			printf("no %s power monitor\nresult ERROR\n", POWER_SENSOR);
			return 3;
		}
		idle_w = power_idle(5.0, &idle);
		printf("power_idle_w %.3f samples=%u\n", idle_w, idle.n);
	}

	/* The inputs bench/kernels.c makes, in the same order from the same
	 * seed. */
	static float h[DSPREF_FIR_TAPS], x[BLOCK + DSPREF_FIR_TAPS - 1u];
	static float tw[DSPREF_FFT_N], ref[2u * BLOCK], got[2u * BLOCK];
	static int32_t raw[BLOCK];
	for (i = 0; i < DSPREF_FIR_TAPS; i++) {
		h[i] = rnd() / (float)DSPREF_FIR_TAPS;
	}
	for (i = 0; i < BLOCK + DSPREF_FIR_TAPS - 1u; i++) {
		x[i] = rnd();
	}
	for (i = 0; i < BLOCK; i++) {
		raw[i] = (int32_t)(rnd() * 8388607.0f);
	}
	dspref_fft_twiddles(tw, DSPREF_FFT_N);

	for (k = 0; k < K_COUNT; k++) {
		const void *in = x;
		size_t in_len = sizeof x, out_n = BLOCK, samples = BLOCK;
		const float *coef = h;
		size_t coef_len = sizeof h;
		static float re[DSPREF_FFT_N], im[DSPREF_FFT_N];

		switch (k) {
		case K_FIR:
			dspref_fir(h, DSPREF_FIR_TAPS, x, BLOCK, ref);
			break;
		case K_DECIMATE:
			dspref_decimate(h, DSPREF_FIR_TAPS, DSPREF_DECIMATE_M, x,
			                BLOCK, ref);
			out_n = BLOCK / DSPREF_DECIMATE_M;
			break;
		case K_FFT:
			for (i = 0; i < DSPREF_FFT_N; i++) {
				re[i] = x[i];
				im[i] = 0.0f;
			}
			dspref_fft(re, im, DSPREF_FFT_N, tw);
			memcpy(ref, re, sizeof re);
			memcpy(ref + DSPREF_FFT_N, im, sizeof im);
			coef = tw;
			coef_len = sizeof tw;
			out_n = 2u * DSPREF_FFT_N;
			samples = DSPREF_FFT_N;
			break;
		case K_S24:
			dspref_s24_to_f32(raw, BLOCK, ref);
			in = raw;
			in_len = sizeof raw;
			break;
		}

		for (uint32_t impl = 0; impl < 2u; impl++) {
			uint32_t kid = (uint32_t)k | (impl ? HVX_BIT : 0u);
			const char *iname = impl ? "hvx" : "scalar";
			uint64_t cyc, *ns = malloc(iters * sizeof(*ns));
			size_t diff = 0, first = 0;
			double maxerr = 0.0;

			memset(got, 0xff, sizeof got);
			rc = dsp_run(kid, 1, BLOCK, in, in_len, coef, coef_len, got,
			             out_n * sizeof(float), &cyc);
			if (rc || ns == NULL) {
				printf("kernel %s impl=%s rc=0x%x result ERROR\n",
				       names[k], iname, rc);
				failed = 1;
				free(ns);
				continue;
			}
			for (i = 0; i < out_n; i++) {
				if (memcmp(&got[i], &ref[i], sizeof(float)) != 0) {
					double e = fabs((double)got[i] - (double)ref[i]);

					if (diff++ == 0) {
						first = i;
					}
					if (e > maxerr || e != e) {
						maxerr = e;
					}
				}
			}
			if (diff) {
				printf("kernel %s impl=%s outputs=%zu differ=%zu "
				       "first=%zu max_abs_err=%g result MISMATCH\n",
				       names[k], iname, out_n, diff, first, maxerr);
				failed = 1;
				free(ns);
				continue;
			}

			/* Untimed, so timing does not start from an idle clock.
			 * See docs/notes/bench/engines.md, "Warm-up". */
			for (uint64_t until = now_ns() + 500000000ull;
			     now_ns() < until;) {
				if (dsp_run(kid, 1, BLOCK, in, in_len, coef, coef_len,
				            got, out_n * sizeof(float), &cyc)) {
					break;
				}
			}
			for (i = 0; i < iters; i++) {
				uint64_t t0 = now_ns();

				if (dsp_run(kid, 1, BLOCK, in, in_len, coef, coef_len,
				            got, out_n * sizeof(float), &cyc)) {
					break;
				}
				ns[i] = now_ns() - t0;
			}
			if (i < iters) {
				printf("kernel %s impl=%s timing call failed\n",
				       names[k], iname);
				failed = 1;
				free(ns);
				continue;
			}
			qsort(ns, iters, sizeof(*ns), cmp_u64);

			uint64_t t0 = now_ns();
			rc = dsp_run(kid, (uint32_t)reps, BLOCK, in, in_len, coef,
			             coef_len, got, out_n * sizeof(float), &cyc);
			uint64_t total = now_ns() - t0;
			double per_ns = (double)total / (double)reps;

			printf("kernel %s impl=%s samples=%zu bit_exact=yes "
			       "call_min_us=%.1f call_median_us=%.1f call_p99_us=%.1f "
			       "reps=%zu compute_us=%.2f dsp_cycles=%.0f "
			       "msamples_per_s=%.2f%s\n",
			       names[k], iname, samples, ns[0] / 1e3,
			       ns[iters / 2u] / 1e3, ns[(iters * 99u) / 100u] / 1e3,
			       reps, per_ns / 1e3, (double)cyc / (double)reps,
			       (double)samples * 1e3 / per_ns,
			       rc ? " compute_call_FAILED" : "");
			if (rc) {
				failed = 1;
			}
			if (hold > 0.0 && rc == 0) {
				struct power_mean busy = { 0 };
				double until = power_now_s() + hold;
				size_t batches = 0;

				while (rc == 0 && power_now_s() < until) {
					rc = dsp_run(kid, (uint32_t)reps, BLOCK, in, in_len,
					             coef, coef_len, got,
					             out_n * sizeof(float), &cyc);
					batches++;
					power_sample(&busy);
				}
				printf("power kernel=%s impl=%s idle_w=%.3f busy_w=%.3f "
				       "delta_w=%.3f samples=%u batches=%zu%s\n",
				       names[k], iname, idle_w, power_value(&busy),
				       power_value(&busy) - idle_w, busy.n, batches,
				       rc || busy.failed ? " FAILED" : "");
				if (rc || busy.failed) {
					failed = 1;
				}
			}
			free(ns);
		}
	}
	printf("close rc=0x%x\n", cl(handle));
	printf("result %s\n", failed ? "FAIL" : "PASS");
	return failed;
}

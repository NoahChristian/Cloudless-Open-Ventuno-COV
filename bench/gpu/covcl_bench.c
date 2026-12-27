/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Linux side of the graphics processing unit (GPU) benchmark: run each
 * dspref kernel through OpenCL on the GPU, check every output against
 * dspref on this CPU, then time it.
 *
 *     covcl_bench [--kernels FILE] [--iters N] [--reps N] [--hold SECONDS]
 *
 * FILE is bench/gpu/covcl_kernels.cl, compiled by the driver at start.
 * Inputs come from the same generator and seed as bench/kernels.c. A kernel
 * whose output differs from the CPU's is reported and not timed.
 *
 * Each kernel is timed per call, copies included, and per run with the
 * data in place; --hold adds board power (bench/power.h).
 * See docs/notes/bench/gpu.md, "What each number includes".
 *
 * libOpenCL.so.1 is opened with dlopen, so the build needs only Khronos's
 * OpenCL headers (Apache-2.0) and no import library.
 */
#define _GNU_SOURCE
#define CL_TARGET_OPENCL_VERSION 300
/* clCreateCommandQueue is the 1.2 call; every 3.0 driver still has it. */
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#include <CL/cl.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dspref.h"
#include "power.h"

#define BLOCK 4096u
#define LOG2_FFT 12u

#define FNS(X) X(clGetPlatformIDs) X(clGetPlatformInfo) X(clGetDeviceIDs) \
	X(clGetDeviceInfo) X(clCreateContext) X(clCreateCommandQueue) \
	X(clCreateProgramWithSource) X(clBuildProgram) X(clGetProgramBuildInfo) \
	X(clCreateKernel) X(clCreateBuffer) X(clSetKernelArg) \
	X(clEnqueueNDRangeKernel) X(clEnqueueWriteBuffer) \
	X(clEnqueueReadBuffer) X(clFinish) X(clWaitForEvents) \
	X(clGetEventProfilingInfo) X(clReleaseEvent)
#define DECL(f) static __typeof__(&f) p_##f;
FNS(DECL)

enum { K_FIR, K_DECIMATE, K_FFT, K_S24, K_COUNT };
static const char *const names[K_COUNT] = {
	"fir64", "decimate16", "fft4096", "s24_to_f32",
};

static cl_command_queue q;
static cl_kernel kern[K_COUNT], k_fft_load;
static cl_mem b_h, b_x, b_y, b_raw, b_tw, b_re, b_im;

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

static void die(const char *what, cl_int rc)
{
	printf("%s failed: %d\nresult ERROR\n", what, (int)rc);
	exit(3);
}

static void arg(cl_kernel k, cl_uint i, size_t sz, const void *v)
{
	cl_int rc = p_clSetKernelArg(k, i, sz, v);

	if (rc != CL_SUCCESS) {
		die("clSetKernelArg", rc);
	}
}

/* Enqueue one run of kernel k on data already on the GPU. The first and
 * last commands' events are returned for the GPU's own timing. */
static cl_int enqueue(int k, cl_event *first, cl_event *last)
{
	size_t n = BLOCK, half_n = DSPREF_FFT_N / 2u;
	cl_int rc;

	switch (k) {
	case K_DECIMATE:
		n = BLOCK / DSPREF_DECIMATE_M;
		/* fall through */
	case K_FIR:
	case K_S24:
		rc = p_clEnqueueNDRangeKernel(q, kern[k], 1, NULL, &n, NULL, 0,
		                              NULL, first);
		if (rc == CL_SUCCESS && last) {
			*last = *first;
		}
		return rc;
	case K_FFT:
		n = DSPREF_FFT_N;
		rc = p_clEnqueueNDRangeKernel(q, k_fft_load, 1, NULL, &n, NULL,
		                              0, NULL, first);
		for (cl_uint half = 1; rc == CL_SUCCESS && half < DSPREF_FFT_N;
		     half <<= 1) {
			arg(kern[K_FFT], 3, sizeof half, &half);
			rc = p_clEnqueueNDRangeKernel(q, kern[K_FFT], 1, NULL,
			                              &half_n, NULL, 0, NULL,
			                              half == DSPREF_FFT_N / 2u ?
			                              last : NULL);
		}
		return rc;
	default:
		return CL_INVALID_VALUE;
	}
}

/* Copy kernel k's input in, run it, copy its output out: one call. */
static cl_int call(int k, const float *x, const int32_t *raw, float *out,
                   size_t out_n)
{
	cl_int rc;

	if (k == K_S24) {
		rc = p_clEnqueueWriteBuffer(q, b_raw, CL_FALSE, 0,
		                            BLOCK * sizeof(int32_t), raw, 0,
		                            NULL, NULL);
	} else {
		size_t len = k == K_FFT ? DSPREF_FFT_N
		                        : BLOCK + DSPREF_FIR_TAPS - 1u;
		rc = p_clEnqueueWriteBuffer(q, b_x, CL_FALSE, 0,
		                            len * sizeof(float), x, 0, NULL, NULL);
	}
	if (rc == CL_SUCCESS) {
		rc = enqueue(k, NULL, NULL);
	}
	if (rc != CL_SUCCESS) {
		return rc;
	}
	if (k == K_FFT) {
		rc = p_clEnqueueReadBuffer(q, b_re, CL_FALSE, 0,
		                           DSPREF_FFT_N * sizeof(float), out, 0,
		                           NULL, NULL);
		if (rc == CL_SUCCESS) {
			rc = p_clEnqueueReadBuffer(q, b_im, CL_TRUE, 0,
			                           DSPREF_FFT_N * sizeof(float),
			                           out + DSPREF_FFT_N, 0, NULL,
			                           NULL);
		}
		return rc;
	}
	return p_clEnqueueReadBuffer(q, b_y, CL_TRUE, 0, out_n * sizeof(float),
	                             out, 0, NULL, NULL);
}

static char *read_file(const char *path)
{
	FILE *f = fopen(path, "rb");
	char *s;
	long n;

	if (f == NULL || fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 ||
	    fseek(f, 0, SEEK_SET) != 0 || (s = malloc((size_t)n + 1u)) == NULL ||
	    fread(s, 1, (size_t)n, f) != (size_t)n) {
		printf("cannot read %s\nresult ERROR\n", path);
		exit(3);
	}
	s[n] = '\0';
	fclose(f);
	return s;
}

int main(int argc, char **argv)
{
	const char *src_path = "covcl_kernels.cl";
	size_t iters = 200, reps = 200, i;
	double hold = 0.0, idle_w = -1.0;
	struct power_mean idle;
	int a, k, failed = 0;
	cl_int rc;

	for (a = 1; a < argc; a++) {
		if (!strcmp(argv[a], "--kernels") && a + 1 < argc) {
			src_path = argv[++a];
		} else if (!strcmp(argv[a], "--iters") && a + 1 < argc) {
			iters = strtoul(argv[++a], NULL, 10);
		} else if (!strcmp(argv[a], "--reps") && a + 1 < argc) {
			reps = strtoul(argv[++a], NULL, 10);
		} else if (!strcmp(argv[a], "--hold") && a + 1 < argc) {
			hold = strtod(argv[++a], NULL);
		} else {
			fprintf(stderr, "usage: covcl_bench [--kernels FILE] "
			                "[--iters N] [--reps N] [--hold SECONDS]\n");
			return 2;
		}
	}
	if (iters < 100u || reps < 1u) {
		fprintf(stderr, "covcl_bench: need --iters >= 100 and --reps >= 1\n");
		return 2;
	}

	void *lib = dlopen("libOpenCL.so.1", RTLD_NOW);
	if (lib == NULL) {
		printf("dlopen failed: %s\nresult ERROR\n", dlerror());
		return 3;
	}
#define LOAD(f) p_##f = (__typeof__(&f))dlsym(lib, #f); \
	if (p_##f == NULL) { printf("missing %s\nresult ERROR\n", #f); return 3; }
	FNS(LOAD)

	/* The first platform with a GPU. Its name says which driver it is. */
	cl_platform_id plats[8];
	cl_uint nplat = 0;
	cl_device_id dev = NULL;
	char text[256];

	rc = p_clGetPlatformIDs(8, plats, &nplat);
	if (rc != CL_SUCCESS) {
		die("clGetPlatformIDs", rc);
	}
	for (cl_uint p = 0; p < nplat && dev == NULL; p++) {
		if (p_clGetDeviceIDs(plats[p], CL_DEVICE_TYPE_GPU, 1, &dev,
		                     NULL) != CL_SUCCESS) {
			dev = NULL;
			continue;
		}
		p_clGetPlatformInfo(plats[p], CL_PLATFORM_NAME, sizeof text, text, NULL);
		printf("platform %s\n", text);
		p_clGetPlatformInfo(plats[p], CL_PLATFORM_VERSION, sizeof text, text, NULL);
		printf("platform_version %s\n", text);
	}
	if (dev == NULL) {
		printf("no OpenCL GPU device\nresult ERROR\n");
		return 3;
	}
	cl_uint units = 0, mhz = 0;
	p_clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof text, text, NULL);
	printf("device %s\n", text);
	p_clGetDeviceInfo(dev, CL_DEVICE_VERSION, sizeof text, text, NULL);
	printf("device_version %s\n", text);
	p_clGetDeviceInfo(dev, CL_DRIVER_VERSION, sizeof text, text, NULL);
	printf("driver_version %s\n", text);
	p_clGetDeviceInfo(dev, CL_DEVICE_MAX_COMPUTE_UNITS, sizeof units, &units, NULL);
	p_clGetDeviceInfo(dev, CL_DEVICE_MAX_CLOCK_FREQUENCY, sizeof mhz, &mhz, NULL);
	printf("compute_units %u max_clock_mhz %u\n", units, mhz);

	cl_context ctx = p_clCreateContext(NULL, 1, &dev, NULL, NULL, &rc);
	if (rc != CL_SUCCESS) {
		die("clCreateContext", rc);
	}
	q = p_clCreateCommandQueue(ctx, dev, CL_QUEUE_PROFILING_ENABLE, &rc);
	if (rc != CL_SUCCESS) {
		die("clCreateCommandQueue", rc);
	}
	const char *src = read_file(src_path);
	cl_program prog = p_clCreateProgramWithSource(ctx, 1, &src, NULL, &rc);
	if (rc != CL_SUCCESS) {
		die("clCreateProgramWithSource", rc);
	}
	uint64_t b0 = now_ns();
	rc = p_clBuildProgram(prog, 1, &dev, "", NULL, NULL);
	printf("build_ms %.1f\n", (now_ns() - b0) / 1e6);
	if (rc != CL_SUCCESS) {
		static char log[16384];

		p_clGetProgramBuildInfo(prog, dev, CL_PROGRAM_BUILD_LOG, sizeof log,
		                        log, NULL);
		printf("build log:\n%s\n", log);
		die("clBuildProgram", rc);
	}
	for (k = 0; k < K_COUNT; k++) {
		kern[k] = p_clCreateKernel(prog, k == K_FFT ? "fft_stage" : names[k], &rc);
		if (rc != CL_SUCCESS) {
			die("clCreateKernel", rc);
		}
	}
	k_fft_load = p_clCreateKernel(prog, "fft_load", &rc);
	if (rc != CL_SUCCESS) {
		die("clCreateKernel", rc);
	}

	/* The inputs bench/kernels.c makes, in the same order from the same
	 * seed. */
	static float h[DSPREF_FIR_TAPS], x[BLOCK + DSPREF_FIR_TAPS - 1u];
	static float tw[DSPREF_FFT_N], ref[2u * BLOCK], got[2u * BLOCK];
	static float re[DSPREF_FFT_N], im[DSPREF_FFT_N];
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

	cl_mem_flags ro = CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR;
	b_h = p_clCreateBuffer(ctx, ro, sizeof h, h, &rc);
	b_tw = rc == CL_SUCCESS ? p_clCreateBuffer(ctx, ro, sizeof tw, tw, &rc) : NULL;
	b_x = rc == CL_SUCCESS ? p_clCreateBuffer(ctx, ro, sizeof x, x, &rc) : NULL;
	b_raw = rc == CL_SUCCESS ? p_clCreateBuffer(ctx, ro, sizeof raw, raw, &rc) : NULL;
	b_y = rc == CL_SUCCESS ? p_clCreateBuffer(ctx, CL_MEM_READ_WRITE, BLOCK * 4u, NULL, &rc) : NULL;
	b_re = rc == CL_SUCCESS ? p_clCreateBuffer(ctx, CL_MEM_READ_WRITE, sizeof re, NULL, &rc) : NULL;
	b_im = rc == CL_SUCCESS ? p_clCreateBuffer(ctx, CL_MEM_READ_WRITE, sizeof im, NULL, &rc) : NULL;
	if (rc != CL_SUCCESS) {
		die("clCreateBuffer", rc);
	}
	cl_uint log2n = LOG2_FFT, fft_n = DSPREF_FFT_N;
	arg(kern[K_FIR], 0, sizeof b_h, &b_h);
	arg(kern[K_FIR], 1, sizeof b_x, &b_x);
	arg(kern[K_FIR], 2, sizeof b_y, &b_y);
	arg(kern[K_DECIMATE], 0, sizeof b_h, &b_h);
	arg(kern[K_DECIMATE], 1, sizeof b_x, &b_x);
	arg(kern[K_DECIMATE], 2, sizeof b_y, &b_y);
	arg(k_fft_load, 0, sizeof b_x, &b_x);
	arg(k_fft_load, 1, sizeof b_re, &b_re);
	arg(k_fft_load, 2, sizeof b_im, &b_im);
	arg(k_fft_load, 3, sizeof log2n, &log2n);
	arg(kern[K_FFT], 0, sizeof b_re, &b_re);
	arg(kern[K_FFT], 1, sizeof b_im, &b_im);
	arg(kern[K_FFT], 2, sizeof b_tw, &b_tw);
	arg(kern[K_FFT], 4, sizeof fft_n, &fft_n);
	arg(kern[K_S24], 0, sizeof b_raw, &b_raw);
	arg(kern[K_S24], 1, sizeof b_y, &b_y);
	if (hold > 0.0) {
		if (power_open() != 0) {
			printf("no %s power monitor\nresult ERROR\n", POWER_SENSOR);
			return 3;
		}
		idle_w = power_idle(5.0, &idle);
		printf("power_idle_w %.3f samples=%u\n", idle_w, idle.n);
	}

	for (k = 0; k < K_COUNT; k++) {
		size_t out_n = BLOCK, samples = BLOCK, diff = 0, first = 0;
		uint64_t *ns = malloc(iters * sizeof(*ns));
		double maxerr = 0.0;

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
			out_n = 2u * DSPREF_FFT_N;
			samples = DSPREF_FFT_N;
			break;
		case K_S24:
			dspref_s24_to_f32(raw, BLOCK, ref);
			break;
		}

		memset(got, 0xff, sizeof got);
		rc = call(k, x, raw, got, out_n);
		if (rc != CL_SUCCESS || ns == NULL) {
			printf("kernel %s impl=opencl rc=%d result ERROR\n", names[k], (int)rc);
			failed = 1;
			free(ns);
			continue;
		}
		for (i = 0; i < out_n; i++) {
			if (memcmp(&got[i], &ref[i], sizeof(float)) != 0) {
				double e = got[i] > ref[i] ? (double)got[i] - ref[i]
				                           : (double)ref[i] - got[i];

				if (diff++ == 0) {
					first = i;
				}
				if (e > maxerr || e != e) {
					maxerr = e;
				}
			}
		}
		if (diff) {
			printf("kernel %s impl=opencl outputs=%zu differ=%zu first=%zu "
			       "max_abs_err=%g result MISMATCH\n",
			       names[k], out_n, diff, first, maxerr);
			failed = 1;
			free(ns);
			continue;
		}

		/* Untimed, so timing does not start from an idle clock.
		 * See docs/notes/bench/engines.md, "Warm-up". */
		for (uint64_t until = now_ns() + 500000000ull; now_ns() < until;) {
			if (call(k, x, raw, got, out_n) != CL_SUCCESS) {
				break;
			}
		}
		for (i = 0; i < iters; i++) {
			uint64_t t0 = now_ns();

			if (call(k, x, raw, got, out_n) != CL_SUCCESS) {
				break;
			}
			ns[i] = now_ns() - t0;
		}
		if (i < iters) {
			printf("kernel %s impl=opencl timing call failed\n", names[k]);
			failed = 1;
			free(ns);
			continue;
		}
		qsort(ns, iters, sizeof(*ns), cmp_u64);

		/* Back to back, data in place: wall time, and the GPU's own
		 * timestamps from the start of the first command to the end of
		 * the last. */
		cl_event e_first = NULL, e_last = NULL;
		cl_ulong g0 = 0, g1 = 0;
		uint64_t t0 = now_ns();

		for (i = 0; i < reps && rc == CL_SUCCESS; i++) {
			cl_event ef = NULL, el = NULL;

			rc = enqueue(k, &ef, &el);
			if (rc != CL_SUCCESS) {
				break;
			}
			if (i == 0) {
				e_first = ef;
			}
			if (i + 1u == reps) {
				e_last = el;
			}
			if (ef != e_first && ef != e_last) {
				p_clReleaseEvent(ef);
			}
			if (el != ef && el != e_first && el != e_last) {
				p_clReleaseEvent(el);
			}
		}
		if (rc == CL_SUCCESS) {
			rc = p_clFinish(q);
		}
		uint64_t wall = now_ns() - t0;
		if (rc == CL_SUCCESS && e_first && e_last) {
			p_clGetEventProfilingInfo(e_first, CL_PROFILING_COMMAND_START,
			                          sizeof g0, &g0, NULL);
			p_clGetEventProfilingInfo(e_last, CL_PROFILING_COMMAND_END,
			                          sizeof g1, &g1, NULL);
		}
		double per_ns = (double)wall / (double)reps;
		double gpu_ns = g1 > g0 ? (double)(g1 - g0) / (double)reps : 0.0;

		printf("kernel %s impl=opencl samples=%zu bit_exact=yes "
		       "call_min_us=%.1f call_median_us=%.1f call_p99_us=%.1f "
		       "reps=%zu compute_us=%.2f gpu_us=%.2f msamples_per_s=%.2f%s\n",
		       names[k], samples, ns[0] / 1e3, ns[iters / 2u] / 1e3,
		       ns[(iters * 99u) / 100u] / 1e3, reps, per_ns / 1e3,
		       gpu_ns / 1e3, (double)samples * 1e3 / per_ns,
		       rc == CL_SUCCESS ? "" : " compute_FAILED");
		if (rc != CL_SUCCESS) {
			failed = 1;
		}
		if (e_first) {
			p_clReleaseEvent(e_first);
		}
		if (e_last && e_last != e_first) {
			p_clReleaseEvent(e_last);
		}
		if (hold > 0.0 && rc == CL_SUCCESS) {
			struct power_mean busy = { 0 };
			double until = power_now_s() + hold;
			size_t batches = 0;

			while (rc == CL_SUCCESS && power_now_s() < until) {
				for (i = 0; i < reps && rc == CL_SUCCESS; i++) {
					rc = enqueue(k, NULL, NULL);
				}
				if (rc == CL_SUCCESS) {
					rc = p_clFinish(q);
				}
				batches++;
				power_sample(&busy);
			}
			printf("power kernel=%s impl=opencl idle_w=%.3f busy_w=%.3f "
			       "delta_w=%.3f samples=%u batches=%zu%s\n",
			       names[k], idle_w, power_value(&busy),
			       power_value(&busy) - idle_w, busy.n, batches,
			       rc != CL_SUCCESS || busy.failed ? " FAILED" : "");
			if (rc != CL_SUCCESS || busy.failed) {
				failed = 1;
			}
		}
		free(ns);
	}
	printf("result %s\n", failed ? "FAIL" : "PASS");
	return failed;
}

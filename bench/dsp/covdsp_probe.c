/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Linux side of the compute DSP check: open libcovdsp_skel.so on the
 * compute DSP through the stock libcdsprpc, call it through the stub QAIC
 * generates from covdsp.idl, and compare its answer with the same sum
 * computed here.
 *
 *   covdsp_probe default    no unsigned request (the control: expected refused)
 *   covdsp_probe unsigned   request an unsigned session first
 *
 * libcdsprpc is opened with dlopen by bench/common/remote_dl.c.
 * See docs/notes/bench/dsp.md, "What the check proves".
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "covdsp.h"
#include "remote_dl.h"

#define COV_MAGIC 0x434f5644u
#define N 4096
#define ITERS 200

static double now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC_RAW, &t);
	return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

int main(int argc, char **argv)
{
	int want_unsigned = argc > 1 && !strcmp(argv[1], "unsigned");

	if (remote_dl_load() != 0) {
		printf("result ERROR\n");
		return 3;
	}
	printf("mode %s\n", want_unsigned ? "unsigned" : "default");
	if (want_unsigned) {
		struct remote_rpc_control_unsigned_module r = { CDSP_DOMAIN_ID, 1 };
		printf("session_control unsigned rc=0x%x\n",
		       cov_remote_session_control(DSPRPC_CONTROL_UNSIGNED_MODULE,
		                                  &r, sizeof r));
	}
	remote_handle64 h = 0;
	int rc = covdsp_open(covdsp_URI "&_dom=cdsp", &h);
	printf("open rc=0x%x\n", rc);
	if (rc) {
		printf("result REFUSED\n");
		return 2;
	}

	static unsigned int in[N];
	unsigned int got_sum = 0, got_mix = 0, magic = 0, cycles = 0;
	uint32_t sum = 0, mix = 0, s = 0x12345678u;
	for (int i = 0; i < N; i++) {
		s ^= s << 13; s ^= s >> 17; s ^= s << 5;
		in[i] = s;
		sum += s;
		mix = ((mix << 5) | (mix >> 27)) ^ s;
	}
	rc = covdsp_check(h, in, N, &got_sum, &got_mix, &magic, &cycles);
	printf("invoke rc=0x%x sum=0x%08x expect=0x%08x mix=0x%08x expect=0x%08x "
	       "magic=0x%08x dsp_cycles=%u\n", rc, got_sum, sum, got_mix, mix,
	       magic, cycles);
	int ok = !rc && got_sum == sum && got_mix == mix && magic == COV_MAGIC;

	double best = 1e18, tot = 0;
	for (int i = 0; ok && i < ITERS; i++) {
		double t0 = now_us();
		if (covdsp_check(h, in, N, &got_sum, &got_mix, &magic, &cycles)) {
			ok = 0;
			break;
		}
		double d = now_us() - t0;
		tot += d;
		if (d < best)
			best = d;
	}
	if (ok)
		printf("invoke_16KiB iters=%d min_us=%.1f mean_us=%.1f\n", ITERS, best, tot / ITERS);
	printf("close rc=0x%x\n", covdsp_close(h));
	printf("result %s\n", ok ? "PASS" : "FAIL");
	return ok ? 0 : 1;
}

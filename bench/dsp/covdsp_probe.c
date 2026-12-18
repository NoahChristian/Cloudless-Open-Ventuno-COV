/* SPDX-License-Identifier: MIT
 *
 * Linux side of the compute DSP check: open covdsp_skel.so on the compute
 * DSP through the stock libcdsprpc, call it, and compare its answer with
 * the same sum computed here.
 *
 *   covdsp_probe default    no unsigned request (the control: expected refused)
 *   covdsp_probe unsigned   request an unsigned session first
 *
 * The library is opened with dlopen so no FastRPC headers or import
 * library are needed to build; the few declarations below are from the
 * public BSD-licensed inc/remote.h of the FastRPC project.
 * See docs/notes/bench/dsp.md, "What the check proves".
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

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
#define COV_MAGIC 0x434f5644u
#define N 4096
#define ITERS 200

struct unsigned_req { int domain; int enable; };

typedef int (*ctl_fn)(uint32_t, void *, uint32_t);
typedef int (*open_fn)(const char *, remote_handle64 *);
typedef int (*inv_fn)(remote_handle64, uint32_t, remote_arg *);
typedef int (*close_fn)(remote_handle64);

static double now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC_RAW, &t);
	return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

int main(int argc, char **argv)
{
	int want_unsigned = argc > 1 && !strcmp(argv[1], "unsigned");
	void *lib = dlopen("libcdsprpc.so.1", RTLD_NOW);
	if (!lib) {
		printf("dlopen failed: %s\nresult ERROR\n", dlerror());
		return 3;
	}
	ctl_fn ctl = (ctl_fn)dlsym(lib, "remote_session_control");
	open_fn op = (open_fn)dlsym(lib, "remote_handle64_open");
	inv_fn inv = (inv_fn)dlsym(lib, "remote_handle64_invoke");
	close_fn cl = (close_fn)dlsym(lib, "remote_handle64_close");
	if (!ctl || !op || !inv || !cl) {
		printf("missing symbol in libcdsprpc\nresult ERROR\n");
		return 3;
	}
	printf("mode %s\n", want_unsigned ? "unsigned" : "default");
	if (want_unsigned) {
		struct unsigned_req r = { CDSP_DOMAIN_ID, 1 };
		printf("session_control unsigned rc=0x%x\n",
		       ctl(DSPRPC_CONTROL_UNSIGNED_MODULE, &r, sizeof r));
	}
	remote_handle64 h = 0;
	int rc = op("file:///libcovdsp_skel.so?covdsp_skel_handle_invoke"
		    "&_modver=1.0&_dom=cdsp", &h);
	printf("open rc=0x%x\n", rc);
	if (rc) {
		printf("result REFUSED\n");
		return 2;
	}

	static uint32_t in[N];
	uint32_t out[4] = {0}, sum = 0, mix = 0, s = 0x12345678u;
	for (int i = 0; i < N; i++) {
		s ^= s << 13; s ^= s >> 17; s ^= s << 5;
		in[i] = s;
		sum += s;
		mix = ((mix << 5) | (mix >> 27)) ^ s;
	}
	remote_arg a[2];
	a[0].buf.pv = in; a[0].buf.nLen = sizeof in;
	a[1].buf.pv = out; a[1].buf.nLen = sizeof out;
	rc = inv(h, SC_MAKE(2, 1, 1), a);
	printf("invoke rc=0x%x sum=0x%08x expect=0x%08x mix=0x%08x expect=0x%08x "
	       "magic=0x%08x dsp_cycles=%u\n", rc, out[0], sum, out[1], mix, out[2], out[3]);
	int ok = !rc && out[0] == sum && out[1] == mix && out[2] == COV_MAGIC;

	double best = 1e18, tot = 0;
	for (int i = 0; ok && i < ITERS; i++) {
		double t0 = now_us();
		if (inv(h, SC_MAKE(2, 1, 1), a)) {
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
	printf("close rc=0x%x\n", cl(h));
	printf("result %s\n", ok ? "PASS" : "FAIL");
	return ok ? 0 : 1;
}

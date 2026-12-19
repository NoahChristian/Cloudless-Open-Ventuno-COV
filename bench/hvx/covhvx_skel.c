/* SPDX-License-Identifier: MIT
 *
 * The four dspref kernels on the compute digital signal processor (DSP),
 * twice: as shared/dspref.c compiled for the DSP's scalar core, and written
 * with the Hexagon vector extensions (HVX) through upstream clang's
 * intrinsics. Built with upstream clang and never signed; loaded through
 * FastRPC in an unsigned session, as bench/dsp/covdsp_skel.c is.
 *
 * Every HVX kernel performs the reference's IEEE single-precision
 * operations in the reference's order, one vector lane per output, so its
 * output can be compared with the CPU's bit for bit.
 * See docs/notes/bench/hvx.md, "Why the outputs can match exactly".
 *
 * Methods follow the FastRPC module convention: 0 opens, 1 closes, 2 runs
 * (in: parameters, input, coefficients; out: output, statistics).
 */
#include <stddef.h>
#include <stdint.h>

#include <hexagon_types.h>
#include <hvx_hexagon_protos.h>

#include "dspref.h"

typedef uint64_t remote_handle64;
typedef struct { void *pv; size_t nLen; } remote_buf;
typedef union {
	remote_buf buf;
	uint32_t h;
	remote_handle64 h64;
	struct { int32_t fd; uint32_t offset; } dma;
} remote_arg;

#define SC_METHOD(sc)  (((sc) >> 24) & 0x1fu)
#define SC_INBUFS(sc)  (((sc) >> 16) & 0xffu)
#define SC_OUTBUFS(sc) (((sc) >> 8) & 0xffu)

#define COV_MAGIC 0x43485658u /* "CHVX" */
#define COV_EBADPARM 14

/* Kernel numbers: the low bits pick the kernel, HVX_BIT the HVX version. */
enum { K_FIR, K_DECIMATE, K_FFT, K_S24, K_COUNT };
#define HVX_BIT 0x10u

#define LANES   32u          /* floats in one 128-byte HVX vector */
#define TAPS    DSPREF_FIR_TAPS
#define M       DSPREF_DECIMATE_M
#define FFT_N   DSPREF_FFT_N
#define MAX_N   16384u       /* largest block, in samples */
#define PHASE_L (MAX_N / M + TAPS / M + LANES)

/* Working memory. The FFT works in place, so its input is copied in on
 * every repetition, as the CPU benchmark does. */
static float fft_re[FFT_N] __attribute__((aligned(128)));
static float fft_im[FFT_N] __attribute__((aligned(128)));
/* Per-stage twiddles for the stages HVX runs, contiguous so a vector load
 * reads 32 of them: stage `half` uses [half - LANES, 2 * half - LANES). */
static float stage_wr[FFT_N] __attribute__((aligned(128)));
static float stage_wi[FFT_N] __attribute__((aligned(128)));
static float phase[M][PHASE_L] __attribute__((aligned(128)));

static uint64_t upcycle(void)
{
	uint64_t v;
	__asm__ volatile("%0 = upcycle" : "=r"(v));
	return v;
}

static inline HVX_Vector ld(const float *p)
{
	return *(const HVX_UVector *)p;
}

static inline void st(float *p, HVX_Vector v)
{
	*(HVX_UVector *)p = v;
}

static inline HVX_Vector splat(float f)
{
	union { float f; int32_t i; } u = { f };
	return Q6_V_vsplat_R(u.i);
}

static inline HVX_Vector vmul(HVX_Vector a, HVX_Vector b)
{
	return Q6_Vsf_vmpy_VsfVsf(a, b);
}

static inline HVX_Vector vadd(HVX_Vector a, HVX_Vector b)
{
	return Q6_Vsf_vadd_VsfVsf(a, b);
}

static inline HVX_Vector vsub(HVX_Vector a, HVX_Vector b)
{
	return Q6_Vsf_vsub_VsfVsf(a, b);
}

/* y[i] = sum over k ascending of h[k] * x[i + TAPS - 1 - k]: fir_one in
 * shared/dspref.c, one lane per output. n is a multiple of LANES. */
static void hvx_fir(const float *h, const float *x, size_t n, float *y)
{
	for (size_t i = 0; i < n; i += LANES) {
		const float *newest = &x[i + TAPS - 1u];
		HVX_Vector acc = splat(0.0f);

		for (size_t k = 0; k < TAPS; k++) {
			acc = vadd(acc, vmul(splat(h[k]), ld(newest - k)));
		}
		st(&y[i], acc);
	}
}

/* Decimate by M in polyphase form. phase[p][t] = x[M * t + p], so output j
 * needs x[M * j + r] = phase[r % M][j + r / M] for r = TAPS - 1 - k. The
 * products are summed over k ascending, as fir_one does. n / M is a
 * multiple of LANES. */
static void hvx_decimate(const float *h, const float *x, size_t n, float *y)
{
	size_t outs = n / M, len = n + TAPS - 1u, rows = outs + TAPS / M;

	for (size_t t = 0; t < rows; t++) {
		for (size_t p = 0; p < M; p++) {
			size_t at = M * t + p;
			phase[p][t] = at < len ? x[at] : 0.0f;
		}
	}
	for (size_t j = 0; j < outs; j += LANES) {
		HVX_Vector acc = splat(0.0f);

		for (size_t k = 0; k < TAPS; k++) {
			size_t r = TAPS - 1u - k;
			acc = vadd(acc, vmul(splat(h[k]), ld(&phase[r % M][j + r / M])));
		}
		st(&y[j], acc);
	}
}

/* The reference's bit reversal and its stages up to half = LANES / 2, in
 * the same C, then the wider stages with one lane per butterfly. */
static void fft_scalar_stages(float *re, float *im, const float *tw)
{
	size_t i, j, bit, len;

	for (i = 1, j = 0; i < FFT_N; i++) {
		for (bit = FFT_N >> 1; j & bit; bit >>= 1) {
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
	for (len = 2; len <= LANES; len <<= 1) {
		size_t half = len >> 1, step = FFT_N / len;

		for (i = 0; i < FFT_N; i += len) {
			for (j = 0; j < half; j++) {
				float wr = tw[2u * j * step];
				float wi = tw[2u * j * step + 1u];
				size_t a = i + j, b = a + half;
				float vr = re[b] * wr - im[b] * wi;
				float vi = re[b] * wi + im[b] * wr;

				re[b] = re[a] - vr;
				im[b] = im[a] - vi;
				re[a] = re[a] + vr;
				im[a] = im[a] + vi;
			}
		}
	}
}

static void fft_stage_twiddles(const float *tw)
{
	for (size_t half = LANES; half < FFT_N; half <<= 1) {
		size_t step = FFT_N / (2u * half);

		for (size_t j = 0; j < half; j++) {
			stage_wr[half - LANES + j] = tw[2u * j * step];
			stage_wi[half - LANES + j] = tw[2u * j * step + 1u];
		}
	}
}

static void hvx_fft(float *re, float *im, const float *tw)
{
	fft_scalar_stages(re, im, tw);
	for (size_t half = LANES; half < FFT_N; half <<= 1) {
		const float *wr_s = &stage_wr[half - LANES];
		const float *wi_s = &stage_wi[half - LANES];

		for (size_t i = 0; i < FFT_N; i += 2u * half) {
			for (size_t j = 0; j < half; j += LANES) {
				size_t a = i + j, b = a + half;
				HVX_Vector wr = ld(&wr_s[j]), wi = ld(&wi_s[j]);
				HVX_Vector br = ld(&re[b]), bi = ld(&im[b]);
				HVX_Vector ar = ld(&re[a]), ai = ld(&im[a]);
				HVX_Vector vr = vsub(vmul(br, wr), vmul(bi, wi));
				HVX_Vector vi = vadd(vmul(br, wi), vmul(bi, wr));

				st(&re[b], vsub(ar, vr));
				st(&im[b], vsub(ai, vi));
				st(&re[a], vadd(ar, vr));
				st(&im[a], vadd(ai, vi));
			}
		}
	}
}

/* The low 24 bits as two's complement, by shifting up and arithmetically
 * back down, then the exact conversion and scale dspref uses. */
static void hvx_s24(const int32_t *x, size_t n, float *y)
{
	HVX_Vector scale = splat(1.0f / 8388608.0f);

	for (size_t i = 0; i < n; i += LANES) {
		HVX_Vector v = *(const HVX_UVector *)&x[i];

		v = Q6_Vw_vasr_VwR(Q6_Vw_vasl_VwR(v, 8), 8);
		st(&y[i], vmul(Q6_Vsf_equals_Vw(v), scale));
	}
}

/* One repetition of kernel k. Returns 0, or COV_EBADPARM. */
static int run_once(uint32_t k, const void *in, size_t n, const float *coef,
                    float *out)
{
	const float *x = in;

	switch (k) {
	case K_FIR:
		dspref_fir(coef, TAPS, x, n, out);
		return 0;
	case K_FIR | HVX_BIT:
		hvx_fir(coef, x, n, out);
		return 0;
	case K_DECIMATE:
		return dspref_decimate(coef, TAPS, M, x, n, out) ? COV_EBADPARM : 0;
	case K_DECIMATE | HVX_BIT:
		hvx_decimate(coef, x, n, out);
		return 0;
	case K_FFT:
	case K_FFT | HVX_BIT:
		for (size_t i = 0; i < FFT_N; i++) {
			fft_re[i] = x[i];
			fft_im[i] = 0.0f;
		}
		if (k & HVX_BIT) {
			hvx_fft(fft_re, fft_im, coef);
		} else if (dspref_fft(fft_re, fft_im, FFT_N, coef) != 0) {
			return COV_EBADPARM;
		}
		for (size_t i = 0; i < FFT_N; i++) {
			out[i] = fft_re[i];
			out[FFT_N + i] = fft_im[i];
		}
		return 0;
	case K_S24:
		dspref_s24_to_f32(in, n, out);
		return 0;
	case K_S24 | HVX_BIT:
		hvx_s24(in, n, out);
		return 0;
	default:
		return COV_EBADPARM;
	}
}

/* Sizes each kernel needs, in bytes: input, coefficients, output. */
static int sizes_ok(uint32_t k, size_t n, size_t in_len, size_t coef_len,
                    size_t out_len)
{
	if (n == 0u || n > MAX_N || n % LANES != 0u) {
		return 0;
	}
	switch (k & ~HVX_BIT) {
	case K_FIR:
		return in_len >= (n + TAPS - 1u) * 4u && coef_len >= TAPS * 4u &&
		       out_len >= n * 4u;
	case K_DECIMATE:
		return (n / M) % LANES == 0u && in_len >= (n + TAPS - 1u) * 4u &&
		       coef_len >= TAPS * 4u && out_len >= (n / M) * 4u;
	case K_FFT:
		return n == FFT_N && in_len >= FFT_N * 4u &&
		       coef_len >= FFT_N * 4u && out_len >= 2u * FFT_N * 4u;
	case K_S24:
		return in_len >= n * 4u && out_len >= n * 4u;
	default:
		return 0;
	}
}

__attribute__((visibility("default")))
int covhvx_skel_handle_invoke(remote_handle64 h, uint32_t sc, remote_arg *pra)
{
	switch (SC_METHOD(sc)) {
	case 0:
		if (SC_INBUFS(sc) != 2) {
			return COV_EBADPARM;
		}
		pra[2].h64 = COV_MAGIC;
		return 0;
	case 1:
		return 0;
	case 2: {
		/* in: {kernel, repetitions, n}, input, coefficients;
		 * out: output, {cycles low, cycles high, magic, status}. */
		if (h != COV_MAGIC || SC_INBUFS(sc) != 3 || SC_OUTBUFS(sc) != 2 ||
		    pra[0].buf.nLen < 12u || pra[4].buf.nLen < 16u) {
			return COV_EBADPARM;
		}
		const uint32_t *prm = pra[0].buf.pv;
		uint32_t k = prm[0], reps = prm[1];
		size_t n = prm[2];
		uint32_t *stats = pra[4].buf.pv;

		if (reps == 0u || !sizes_ok(k, n, pra[1].buf.nLen, pra[2].buf.nLen,
		                            pra[3].buf.nLen)) {
			return COV_EBADPARM;
		}
		if (k == (K_FFT | HVX_BIT)) {
			fft_stage_twiddles(pra[2].buf.pv);
		}
		uint64_t t0 = upcycle();
		int rc = 0;
		for (uint32_t r = 0; r < reps && rc == 0; r++) {
			rc = run_once(k, pra[1].buf.pv, n, pra[2].buf.pv, pra[3].buf.pv);
		}
		uint64_t dt = upcycle() - t0;
		stats[0] = (uint32_t)dt;
		stats[1] = (uint32_t)(dt >> 32);
		stats[2] = COV_MAGIC;
		stats[3] = (uint32_t)rc;
		return rc;
	}
	default:
		return COV_EBADPARM;
	}
}

/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * The four dspref kernels in OpenCL C, for the Adreno graphics processing
 * unit (GPU) through Mesa's Rusticl. Each performs the reference's IEEE
 * single-precision operations in the reference's order, one work-item per
 * output, and contraction into fused multiply-add is switched off, so the
 * output can be compared with the CPU's bit for bit.
 * See docs/notes/bench/gpu.md, "Why the outputs can match exactly".
 */
#pragma OPENCL FP_CONTRACT OFF

#define TAPS 64
#define M 16

/* fir_one in shared/dspref.c. */
static float fir_one(__global const float *h, __global const float *newest)
{
	float acc = 0.0f;

	for (int k = 0; k < TAPS; k++) {
		acc += h[k] * newest[-k];
	}
	return acc;
}

__kernel void fir64(__global const float *h, __global const float *x,
                    __global float *y)
{
	size_t i = get_global_id(0);

	y[i] = fir_one(h, &x[i + TAPS - 1]);
}

__kernel void decimate16(__global const float *h, __global const float *x,
                         __global float *y)
{
	size_t j = get_global_id(0);

	y[j] = fir_one(h, &x[j * M + TAPS - 1]);
}

/* The reference copies its input, sets the imaginary part to zero and
 * permutes into bit-reversed order; this does all three in one pass. */
__kernel void fft_load(__global const float *x, __global float *re,
                       __global float *im, uint log2n)
{
	uint i = (uint)get_global_id(0), r = 0u;

	for (uint b = 0u; b < log2n; b++) {
		r |= ((i >> b) & 1u) << (log2n - 1u - b);
	}
	re[r] = x[i];
	im[r] = 0.0f;
}

/* One radix-2 stage of dspref_fft: one work-item per butterfly. */
__kernel void fft_stage(__global float *re, __global float *im,
                        __global const float *tw, uint span, uint n)
{
	uint t = (uint)get_global_id(0);
	uint j = t % span;
	uint a = (t / span) * 2u * span + j;
	uint b = a + span;
	uint step = n / (2u * span);
	float wr = tw[2u * j * step];
	float wi = tw[2u * j * step + 1u];
	float vr = re[b] * wr - im[b] * wi;
	float vi = re[b] * wi + im[b] * wr;
	float ar = re[a], ai = im[a];

	re[b] = ar - vr;
	im[b] = ai - vi;
	re[a] = ar + vr;
	im[a] = ai + vi;
}

__kernel void s24_to_f32(__global const int *x, __global float *y)
{
	size_t i = get_global_id(0);
	uint u = (uint)x[i] & 0xFFFFFFu;
	int v = (u & 0x800000u) != 0u ? (int)u - 0x1000000 : (int)u;

	y[i] = (float)v * (1.0f / 8388608.0f);
}

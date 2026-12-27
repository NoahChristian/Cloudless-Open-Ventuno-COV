<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `bench/gpu/`

The reasoning behind the graphics processing unit (GPU) benchmark for
Phase 8. Each heading is a name a comment in the source cites.

## Why the outputs can match exactly

The argument is the one in [`hvx.md`](hvx.md), "Why the outputs can match
exactly": Institute of Electrical and Electronics Engineers (IEEE) 754
single-precision multiplies and adds are correctly rounded, so the same
operations in the same order give the same bits. OpenCL C
requires single-precision add, subtract and multiply to be correctly
rounded, so the kernels in `covcl_kernels.cl` keep the reference's order,
one work-item per output:

- **The finite impulse response (FIR) filter and decimate-by-16** run `fir_one`, the reference's
  loop, once per output.
- **The fast Fourier transform (FFT)** is one pass that copies the input into bit-reversed order with
  a zero imaginary part, then one launch per radix-2 stage, twelve in all,
  each work-item doing one butterfly with the reference's expressions.
- **24-bit to float** is the reference's expression per sample.

OpenCL C allows a compiler to fuse a multiply and an add into one rounding
unless told otherwise, and that would change the bits. The file starts with
`#pragma OPENCL FP_CONTRACT OFF`. The Linux side is built with
`-ffp-contract=off` for the same reason.

## What each number includes

`covcl_bench` prints three timings for each kernel:

| Number | What it covers |
|---|---|
| `call_*_us` | Copy the block to the GPU, run the kernel, copy the result back, as one blocking sequence. Minimum, median and 99th percentile of wall time over `--iters` calls. |
| `compute_us` | `--reps` runs queued back to back with the data already on the GPU, by wall time, divided by `--reps`. `msamples_per_s` is computed from it. |
| `gpu_us` | The same runs by the GPU's own event timestamps, from the start of the first command to the end of the last, divided by `--reps`. |

The FFT's numbers cover all thirteen launches. Compiling the kernels
happens once at start and is printed as `build_ms`.

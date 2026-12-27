<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `bench/hvx/`

The reasoning behind the compute digital signal processor (DSP) benchmark
for Phase 8. Each heading is a name a comment in the source cites.

## Why the outputs can match exactly

Every engine is checked against `shared/dspref.c` on the central
processing unit (CPU), and the check is equality of every output bit, not
a tolerance. That is possible because the four kernels do nothing but
Institute of Electrical and Electronics Engineers (IEEE) 754
single-precision multiplies, adds and subtracts, and one exact conversion,
and each of those has exactly one correctly rounded answer. Two engines that perform the same operations, on
the same inputs, in the same order, therefore produce the same bits. A
difference means one of them did something else: a different order, a
fused multiply-add, a lower-precision format, or a bug.

So the Hexagon vector extensions (HVX) code keeps the reference's order and
gives each output its own vector lane:

- **The finite impulse response (FIR) filter** computes 32 outputs per vector. For each tap, in the
  reference's order, it multiplies the tap by 32 neighboring inputs and adds
  the products to a running sum, exactly as `fir_one` does for one output.
- **Decimate-by-16** first splits the input into its 16 phases, so the 32
  outputs a vector holds read 32 neighboring values of one phase. Then it is
  the FIR above.
- **The fast Fourier transform (FFT)** runs the reference's own bit reversal and its five narrowest
  stages as the same scalar C. The seven wider stages give each butterfly a
  lane, with each stage's twiddles copied into a contiguous table first.
- **24-bit to float** sign-extends by shifting left 8 and arithmetically
  right 8, converts the 32-bit integer to float, and multiplies by 2^-23.
  All three are exact for 24-bit values.

Three settings keep the compiler from changing the arithmetic:

- `-mhvx-ieee-fp`, and the `Q6_Vsf_*` intrinsics, which are the IEEE forms.
  The `qf32` forms keep extra precision between operations and would not
  match.
- `-ffp-contract=off` on every build, the DSP's and Linux's, so no compiler
  fuses a multiply and an add into one rounding. `bench/kernels.c` gets the
  same effect from `-std=c11`.
- `-fno-builtin`, so the copy loops are not turned into calls to a
  `memcpy` the module would have to import.

Upstream clang does not turn `dspref.c`'s loops into HVX code by itself,
with or without `-ffast-math`. That was checked by counting HVX
instructions in the build, and is why the HVX versions are written out.

## What each number includes

`covhvx_bench` prints two timings for each kernel:

| Number | What it covers |
|---|---|
| `call_*_us` | One FastRPC call that runs the kernel once: the block copied to the DSP, the kernel, and the result copied back. Minimum, median and 99th percentile of Linux's wall time over `--iters` calls. This is what a program pays to hand one block to the DSP. |
| `compute_us` | `--reps` runs inside one call, by Linux's wall time, divided by `--reps`. The call's own cost is spread over the runs, so this is close to the kernel alone. `msamples_per_s` is computed from it. |
| `dsp_cycles` | The DSP's own user-mode cycle count for the same runs, divided by `--reps`. With `compute_us`, it gives the DSP's clock while busy. |

The FFT's numbers include copying its input in and setting the imaginary
part to zero on every run, as `bench/kernels.c` does on the CPU. Building
the per-stage twiddle tables happens once per call, before the timed runs.

Not done: voting the DSP's clock up through the DSP runtime's power
interface. The DSP runs at whatever clock its own frequency scaling picks
for the load.

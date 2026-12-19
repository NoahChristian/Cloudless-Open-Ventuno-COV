# Compute benchmarks on the Ventuno Q

A summary of the Phase 8 measurements: the same four signal-processing
kernels on each compute engine of the board. The evidence, with the exact
programs, compilers and package versions, is
[`MEASURED.md`, "2026-12-18, Phase 8"](MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine).
This file adds nothing to it.

## What was run

Four kernels from `shared/dspref.c`, each on a block of 4096 samples:

- a 64-tap finite impulse response (FIR) filter;
- decimate-by-16, the same filter keeping every 16th output;
- a 4096-point fast Fourier transform (FFT);
- 24-bit converter samples to 32-bit floating point.

On these engines:

- three central processing unit (CPU) cores, one per cluster: 0, 2 and 4;
- the compute digital signal processor (DSP), as plain C on its scalar core
  and with the Hexagon vector extensions (HVX);
- the Adreno 623 graphics processing unit (GPU), through OpenCL with Mesa's
  Rusticl driver.

Board: kernel `6.8.0-1093-qcom`, login manager stopped, no desktop session.
Command: `tools/enginebench.py --cpus 0,2,4 --repeat 3 --hold 10`.

## Correctness

Every output of every kernel on every engine equals the CPU's `dspref`
output bit for bit: 36 of 36 comparisons, over three runs. Nothing was
timed until its output matched.

## Throughput

Million samples per second. CPU rows are one run; DSP and GPU cells are the
lowest and highest of three runs.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 19.6 | 299 | 41.1 | 925 |
| CPU core 2 | 21.9 | 333 | 45.9 | 1021 |
| CPU core 4 | 3.31 | 53.8 | 7.34 | 130 |
| DSP, scalar | 4.68–5.26 | 79.5–85.0 | 5.86–6.01 | 242–371 |
| DSP, HVX | 103–111 | 190–273 | 9.02–11.5 | 594–1477 |
| GPU, OpenCL | 4.30–7.62 | 4.60–8.95 | 0.37–0.64 | 8.53–9.94 |

## Latency for one block

Median microseconds to process one 4096-sample block, seen from the calling
program on Linux: a function call on the CPU, one FastRPC call on the DSP,
and copy in, run, copy out on the GPU.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 209 | 13.7 | 99.7 | 4.43 |
| CPU core 2 | 187 | 12.3 | 89.2 | 4.01 |
| CPU core 4 | 1236 | 76.2 | 558 | 31.5 |
| DSP, scalar | 961–1684 | 209–221 | 857–865 | 145–651 |
| DSP, HVX | 221–697 | 173–692 | 542–1420 | 143–692 |
| GPU, OpenCL | 2989–3130 | 1295–3112 | 6910–16300 | 1432–2856 |

## DSP cycles per block

From the DSP's own counter; these varied by under 0.2% across runs.

| Implementation | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| Scalar | 1,162,653 | 71,215 | 1,016,014 | 15,525 |
| HVX | 42,225 | 21,536 | 524,220 | 2,863 |
| Ratio | 27.5 | 3.3 | 1.9 | 5.4 |

## Power

Rise in the whole board's input power over idle, in watts, while the kernel
ran back to back for 10 s. Idle was 8.82 to 8.96 W. The DSP and GPU figures
include the CPU core issuing the calls.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 1.21 | 1.19 | 1.91 | 1.29 |
| CPU core 2 | 1.63 | 1.70 | 2.07 | 2.02 |
| CPU core 4 | 0.38 | 0.37 | 0.42 | 0.38 |
| DSP, scalar | 0.63–0.92 | 0.61–0.68 | 0.63–1.40 | 0.37–0.61 |
| DSP, HVX | 1.13–2.60 | 0.92–1.15 | 0.61–0.67 | 0.56–2.15 |
| GPU, OpenCL | 1.43–1.93 | 1.08–1.13 | 1.36–1.85 | 1.02–1.12 |

## Closed parts each engine needed

| Engine | Closed parts |
|---|---|
| CPU | none |
| DSP | its firmware, `qcom/qcs8300/cdsp0.mbn`, and the DSP-side process image `fastrpc_shell_unsigned_3`; the kernels themselves are built with upstream clang and unsigned |
| GPU | the Adreno microcode, `qcom/a650_sqe.fw` and `qcom/a623_gmu.bin`; the driver is Mesa |
| Hexagon matrix extensions (HMX) | not measured yet: open compiler support exists only on LLVM's unreleased main branch, and the request that powers HMX up has no open definition found; the one found is in Qualcomm's Hexagon software development kit (SDK), confidential under its license agreement; see [`MEASURED.md`, "An open route to the matrix extensions"](MEASURED.md#2026-12-19-an-open-route-to-the-matrix-extensions) |

## Reading the results

- **For the FIR filter, HVX is the fastest engine:** 103 to 111 million
  samples per second, about five times the fastest CPU core, in 27.5 times
  fewer DSP cycles than the scalar build.
- **For the FFT, the fastest CPU core is faster than HVX,** 45.9 against
  9 to 11.5: only the seven widest of its twelve stages are vectorized.
- **At this block size, the GPU's launch cost is larger than the work.** The
  GPU took 258 to 321 us of its own time for a 24-bit conversion the fastest
  CPU core does in 4 us. Most of a launch's cost is in the OpenCL driver on
  the CPU, so larger blocks are needed to see the GPU's arithmetic.
- **One DSP call costs at least 143 us,** and moved between about 150 and
  690 us across runs while the DSP's cycle counts did not change. So a
  block shorter than the call's cost gains nothing from the DSP.
- **The slow cluster is cheap and slow:** core 4 adds 0.4 W where core 2 adds
  1.6 to 2.1 W, and runs each kernel 6 to 8 times slower.

Why the outputs can be equal bit for bit, and what each timing includes, is
in [`notes/bench/hvx.md`](notes/bench/hvx.md),
[`notes/bench/gpu.md`](notes/bench/gpu.md) and
[`notes/bench/engines.md`](notes/bench/engines.md).

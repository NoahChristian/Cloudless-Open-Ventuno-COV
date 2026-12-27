<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `tools/enginebench.py`

How to read what the Phase 8 benchmark prints. Each heading is a name a
comment in the source cites.

## Reading the report

The report starts with what was run: the board, its kernel, the user, each
compiler with its flags, the packages the engines depend on, and the hash
of every file copied to the board. Then one section per engine:

- `== cpu core K`: `bench/kernels.c` pinned to central processing unit
  (CPU) core K, as in Phase 1.
- `== dsp (scalar and hvx)`: `bench/hvx/`, each kernel as `impl=scalar`,
  which is `shared/dspref.c` compiled for the compute digital signal
  processor (DSP), and as `impl=hvx`, the Hexagon vector extensions (HVX)
  version.
- `== gpu (opencl)`: `bench/gpu/`, each kernel as `impl=opencl` on the
  graphics processing unit (GPU).

In the DSP and GPU sections, each `kernel` line starts with the check:
`bit_exact=yes` means every output equals the CPU's `dspref` output bit for
bit, and only then are timings printed. `result MISMATCH` names how many
outputs differ, the first one, and the largest difference, and that kernel
is not timed. What the timings include is in [`hvx.md`](hvx.md) and
[`gpu.md`](gpu.md), "What each number includes".

With `--hold`, a `power_idle_w` line comes first in each section, and a
`power` line follows each kernel: `busy_w` while it ran, and `delta_w`, the
rise over idle. What that covers is in [`power.md`](power.md), "What the
reading covers".

The last line is `result PASS` when every section exited 0, which includes
every check matching.

## Pinning the host side

The DSP and GPU programs run on a CPU core too. For the GPU, that core
does most of the work: each launch goes through the OpenCL driver on the
CPU, and at 4096 samples a launch's CPU-side cost is far larger than the
GPU's arithmetic. Unpinned, the scheduler chose the core, and the same GPU
run measured two to three times slower when it landed on core 4 than on
core 2. Pinned by hand to each, 24-bit to float took 714 us of GPU time on
core 2 and 2214 us on core 4. So `--gpu-cpu`, default 2, pins the GPU
program with `taskset`, and the section title names the core.

The DSP program is not pinned, because pinning did not steady it. One
pinned run took a median of about 690 us per one-block call, where an
unpinned run had taken about 200 us, but the final unpinned run swung
between the same two levels, from 143 us to 697 us. Through all of it,
the DSP's own cycle count for each kernel stayed the same to within 0.2%.
So the DSP did the same work each time, and the extra time was on the
Linux side of the call. What sets it was not measured.

Even pinned, two GPU runs on core 2 differed by up to a factor of two,
and the DSP's wall times also moved between runs while its cycle counts
did not. So `--repeat` runs the DSP and GPU sections more than once,
and a record quotes the spread, not one run.

## Warm-up

Each kernel runs untimed for half a second before it is timed, on every
engine. Without that, the first kernel after the idle power reading was
timed while the clocks were still rising from idle: in the first full run,
core 0's finite impulse response (FIR) filter measured 10.45 million
samples per second, while the same code ran 46,427 calls in its 10-second
power hold straight afterward, which is 19.0. The other three kernels on
that core, timed later, were within 1% of Phase 1. With the half-second
warm-up, the next run measured core 0's FIR filter at 19.57, and every CPU
kernel on cores 0, 2 and 4 was within 2% of Phase 1. The DSP's first
kernel showed the same effect: its median call fell from 1570 us to
961 us.

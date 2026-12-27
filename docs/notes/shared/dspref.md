<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `shared/dspref.c`

The reasoning behind the reference kernels. The source keeps what each
function does and the constraint that keeps it correct; each heading here is
a name a comment in the source cites.

## Why these four

[`docs/PLAN.md`](../../PLAN.md) names them for Phase 8: a 64-tap finite
impulse response (FIR) filter, a 4096-point fast Fourier transform (FFT),
decimate-by-16, and 24-bit converter samples to 32-bit floating point. They
are the operations the acquisition path in Phase 6 would apply to a
converter's output, in roughly the order it would apply them, so a
throughput number for each is a statement about a pipeline someone would
actually build:

- **24-bit to float** is first in that pipeline and almost free. It sets the
  ceiling: no later stage can run faster than its input is converted.
- **The FIR filter** is a multiply-accumulate loop, the shape vector units
  are built for. It is the kernel most likely to show a large gain on the
  Hexagon vector extensions (HVX) and the one that shows a compiler's
  auto-vectorization most clearly.
- **Decimate-by-16** is the same filter evaluated at one output in 16. Its
  throughput is counted in input samples, so it reads as the rate a
  converter can feed it.
- **The FFT** reads its data with a stride that changes every stage. It
  answers a different question from the FIR: how an engine copes with data
  that does not arrive in order.

## Written to be correct, not fast

This is the CPU (central processing unit) result every other engine is
checked against, so it must be the one nobody has to doubt. No intrinsics,
no hand unrolling, a textbook radix-2 FFT. A faster CPU version is a
separate kernel with its own name, compared against this one like any other
engine.

That makes the Phase 1 numbers a floor for the CPU rather than its best: they
measure what a compiler makes of plain C.

## How the selftest decides

Each kernel is checked against an answer computed a different way:

- the FIR filter against a direct sum in double precision, plus an impulse,
  whose response must be the taps exactly, and a block split, which must
  change nothing;
- the FFT against a direct transform in double precision at sizes 2 to 256,
  then at 4096 against two closed forms: a single cosine must land in its
  two bins with nothing elsewhere, and Parseval's theorem must hold;
- the decimator against the FIR filter, bit for bit, which holds because
  both call the same inner function;
- the 24-bit conversion against values worked by hand, including garbage in
  the top byte, which must be ignored.

The FFT tolerances are set for single precision at these sizes. A failure is
a wrong result and is not fixed by widening one.

## Timing on the board

`bench/kernels.c` runs the selftest on its own build first, so a compiler
that miscompiles a kernel produces no number rather than a wrong one. Each
call is timed alone; the report is the minimum, median and 99th percentile.

The FFT figure includes copying a fresh 4096-sample input in before each
call, because transforming its own output repeatedly would grow without
bound until it overflowed. The copy's share of the FFT time is not measured
separately; it is the same copy on every engine.

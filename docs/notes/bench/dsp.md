# Notes on `bench/dsp/` and `tools/dspcheck.py`

The reasoning behind the compute digital signal processor (DSP) check. Each
heading is a name a comment in the source cites.

## What the check proves

[`docs/PLAN.md`](../../PLAN.md) asks whether the stock Ventuno Q image lets
unsigned user code run on the compute DSP. The question is about what the
DSP firmware will load, not what Linux allows. So the check runs code
instead of reading settings:

- **The module is ours and unsigned.** `covdsp_skel.c` is built with
  upstream clang for Hexagon, with no Qualcomm toolchain, software
  development kit (SDK) or signing step. It imports nothing.
- **Its answer can only come from the DSP.** It returns a sum and a
  checksum over 4096 words, which the probe compares with its own, plus a
  magic word and a count from the Hexagon user-mode cycle counter.
- **It runs as the ordinary login user.** No root: access comes from the
  stock `fastrpc` group, which owns `/dev/fastrpc-cdsp`.
- **The control must be refused.** Run without the unsigned request, the
  library starts a signed process on the DSP, and the same module has to
  fail there with a signature error. If the control passed, the check would
  not be telling signed from unsigned, and the answer is reported as
  inconclusive.

What it does not prove: anything about Hexagon vector extensions (HVX) or
the matrix unit, which this module does not touch, or about speed. The call
times it prints vary run to run and are not a baseline. Phase 8 measures
those.

The Linux side calls the stock `libcdsprpc.so.1` through `dlopen`, so it
needs no FastRPC headers or import library to build. The few declarations
it repeats (the argument union, the scalars encoding, request identifier 2 for
unsigned sessions, domain 3 for the compute DSP) are from the public
`inc/remote.h` of Qualcomm's BSD-licensed FastRPC project, the source of the
board's `qcom-fastrpc1` package.

## The segment layout the loader wants

The first build loaded in neither session. With DSP-side logging turned on
(a `covdsp_probe.farf` file holding `0x1f` in the library search path), the
DSP said `Cannot protect segment 1 ./libcovdsp_skel.so with err:-1`.

lld's default layout gave three loadable segments (read-only, then
executable, then read-write) aligned to 64 KiB, with file offsets not on
page boundaries. The DSP's own modules have two (read and execute, then
read-write) aligned to 4 KiB, with page-aligned offsets. Linking with 4 KiB
pages, the read-only data folded into the executable segment, no separate
read-only-after-relocation segment and page-padded segments
(`-z max-page-size=0x1000 --no-rosegment -z norelro
-z separate-loadable-segments`) produces that shape, and the module loads.
Which of those flags the loader actually needs was not narrowed down.

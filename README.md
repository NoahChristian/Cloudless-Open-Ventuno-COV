# Cloudless Open Ventuno

A fully open, cloud-free Arduino Ventuno Q (ABX00181).

Every layer should be usable with no Arduino Cloud, no App Lab and no
containers. Every component is listed with its license in
[`LEDGER.md`](LEDGER.md), and every closed part is named there with its
measured cost.

**Status: Phases 0 to 6 passed; Phase 7 closed, not possible on this board;
Phase 8 closed, with the signal processor's matrix unit left unmeasured.**
The microcontroller runs this project's own Zephyr image in place of
Arduino's bootloader. It answers `whoami` over USB and renders a status page
with its own values, which Linux serves over HTTP. Its own USB bulk link
carries the same frames from Linux user space, with no kernel module: with
deep idle held off, a round trip of 1 to 224 bytes takes 132 to 249
microseconds median, against 1515 to 3376 for stock Bridge, and payloads
reach 1013 bytes where Bridge stops at 232. Its three CAN controllers appear
on Linux as `can0` to `can2`. Two of the wires between the processors carry
handshake lines, so Linux learns that the microcontroller has data from one
interrupt instead of asking, and uses no measurable processor time while it
waits; on the updated kernel, which claims one of those lines as a Sleep
button, it reads that line through the kernel's key device instead. Its
analog-to-digital converter, paced by a hardware timer, streams to Linux
with every block numbered and timed: lossless at 120 kHz with Linux as
shipped, and losing blocks from 140 kHz. The stock storage and
microcontroller flash are backed up, and the central processing unit (CPU)
kernels, stock Bridge in both directions and the compute digital signal
processor (DSP) have been measured on the board. The same four
signal-processing kernels give bit-exact results on the CPU, on the DSP's
vector unit and on the graphics processor through open OpenCL, each timed
with the board's power. Linux writes the microcontroller only from signed
images, reads each one back, and reverts one that fails its health check by
itself. [`STATUS.md`](STATUS.md) lists what is proved and where the proof
is.

## What you need

- Python 3.13 or newer for the host tools and selftests, with one package,
  `cryptography`, at the version [`QUICKSTART.md`](QUICKSTART.md) pins.
- A C compiler (gcc, clang or cc) for the shared-library selftests. On
  Windows, MSYS2's gcc works: set `CC` to it.
- For board work: a Ventuno Q running its stock image, reached over Android
  Debug Bridge (adb), and the compilers and Zephyr toolchain named in
  [`QUICKSTART.md`](QUICKSTART.md).

## What you get

- [`LEDGER.md`](LEDGER.md): the openness ledger. One row per component:
  license, source, whether this project replaces it, and whether it needs a
  cloud service or a container.
- `shared/`: portable, MIT-licensed C libraries with no operating system
  dependency. Self-delimiting frames for a byte pipe (`linkframe`), a verb
  table (`linkverb`), a transport self-description (`linkstatus`), an
  acquisition seam with a synthetic source (`acq`), the identity report
  glue (`whoami_app`), and the reference signal-processing kernels every
  compute engine is checked against (`dspref`).
- `bench/`: programs cross-built for the board: the kernel timings, and the
  check that unsigned code runs on its compute DSP.
- `vendor/whoami-spec/`: the identity report reference, pinned by hash.
- `tools/`: the host tools and the selftests that gate every commit.

Later phases add: a microcontroller unit (MCU) firmware image of this project's
own, a fast transport (Universal Serial Bus (USB) bulk) with an MIT
user-space client,
a loader that flashes the MCU from Linux and reverts a bad image by itself,
and measured compute benchmarks on the system on chip (SoC). The order and the
gate for each are in [`docs/PLAN.md`](docs/PLAN.md).

## Start at

```
python tools/selftests.py
python tools/buildpins.py
python tools/ledgercheck.py
```

All three run in continuous integration on every push. Then read
[`STATUS.md`](STATUS.md) and [`LEDGER.md`](LEDGER.md).

## Ground rules

- **No claim without a capture.** Every row of `STATUS.md` points at a dated
  entry in [`docs/MEASURED.md`](docs/MEASURED.md).
- **Measure the stock stack first.** Arduino's Bridge over its stock link is
  the baseline every later number is compared against.
- **Keep the vendor path working**, or say here what it costs.
- **Sources:** open-licensed code, published documents and this project's own
  measurements. GPL-3.0 tools such as `arduino-router` and App Lab are
  benchmarked as black boxes and never read for implementation. Every fact
  taken from another source is logged in
  [`docs/PROVENANCE.md`](docs/PROVENANCE.md).

`docs/` holds the evidence behind the claims; it is not needed to get started.

## License

MIT, see [`LICENSE`](LICENSE). Files under `vendor/` keep their own license
file. The boundary is in [`docs/LICENSING.md`](docs/LICENSING.md).

## Why the matrix unit is not measured yet

The Ventuno Q's compute digital signal processor (DSP) has a matrix unit,
the Hexagon matrix extensions (HMX). Phase 8 measured every other compute
engine on the board. HMX is not measured yet:

- **Open compiler support is new and unreleased.** LLVM added the HMX
  instructions to its main branch in November and December 2026. No LLVM
  release has them yet, so HMX code needs a clang built from that branch;
  the rest of this project's DSP code builds with a released clang.
- **The request that powers HMX up has no open definition found.**
  Qualcomm's own open code powers HMX up through the DSP's runtime before
  using it, and takes that request's layout from Qualcomm's Hexagon software
  development kit (SDK). The SDK is available only under Qualcomm's license
  agreement, which makes it confidential, so nothing built with it can be
  published here and no reader could rebuild it. Whether the request is
  needed at all has not been measured.
- **Unsigned code using HMX on this board is reported, not measured here.**
  Another open project reports HMX results on this board from an unsigned
  DSP session, built with the SDK.

The SDK was also set aside for a reason of this project's own: it is built
with an artificial intelligence (AI) assistant, and where the assistant
processes what it reads could not be confirmed. Reading the SDK through it
was stopped when that was found, and nothing from the SDK is in this
repository.

HMX results measured by someone working under Qualcomm's agreement could
still be added, as results only. The record is in
[`docs/MEASURED.md`, "An open route to the matrix extensions"](docs/MEASURED.md#2026-12-19-an-open-route-to-the-matrix-extensions).

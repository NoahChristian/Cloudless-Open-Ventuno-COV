<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Plan

The phases, in order, each with a gate. A phase does not start until the
previous gate passes and is recorded in [`MEASURED.md`](MEASURED.md). Every
gate after Phase 0 also requires its [`LEDGER.md`](../LEDGER.md) rows
updated.

One board: the Arduino Ventuno Q (ABX00181). Every phase runs on it, and
every measurement names it. The Arduino UNO Q (ABX00162) was in scope until
2026-12-18 and is in no phase now; what Phase 0 read about it stays in
[`PROVENANCE.md`](PROVENANCE.md) and `LEDGER.md` for reference and is not
maintained.

## The board

| | Arduino Ventuno Q (ABX00181) |
|---|---|
| Linux system on chip (SoC) | Qualcomm QCS8275 (Dragonwing IQ-8275) |
| Microcontroller (MCU) | STM32H5F5 (Cortex-M33, 250 MHz) |
| Stock Bridge link | Universal Serial Bus (USB) CDC-ACM, high speed |
| SoC to MCU fast path available | USB 2.0 high speed; `PG9` to `PG14` as six GPIO lines |
| Compute digital signal processor (DSP) and neural processing unit (NPU) | Hexagon v75 |

CDC-ACM is the USB communications device class, abstract control model,
which is how a USB device presents itself as a serial port. GPIO is
general-purpose input/output. The Hexagon version is the one the board's
own DSP libraries are built for, and code built for it runs there
([`MEASURED.md`](MEASURED.md), 2026-12-18).

The net-by-net connections, and where each fact came from, are in
[`PROVENANCE.md`](PROVENANCE.md).

## Phase 0: repository (no board)

The skeleton, the portable libraries, the host selftests in continuous
integration (CI), and a seeded `LEDGER.md`.

**Gate:** CI runs `tools/selftests.py` and `tools/buildpins.py` and both
pass; `LEDGER.md` is seeded.

## Phase 1: baseline the stock stack

Measure before changing anything.

- A full backup of the stock storage first, verified by checksum.
- How Bridge uses its link: `lsusb -v`, `dmesg` and `/sys/bus/usb/devices`
  (class, endpoints, speed), and which `/dev` node `arduino-router` opens
  and with which settings.
- How the stock image flashes the MCU: scripts and service units, read.
- `tools/bridgebench.py`, written against the documented MessagePack remote
  procedure call (RPC) protocol and never against the router's source:
  round-trip latency (50th and 99th percentile) and sustained throughput,
  both directions, for `call` and `notify`, payloads 1 B to 64 KiB.
- Whether the stock image lets unsigned user code run on the compute DSP.
  This is a go or no-go for the Phase 8 Hexagon steps and for the NPU
  section, so it is answered before any transport work, not after it.
- The four Phase 8 reference kernels on the central processing unit (CPU),
  cross-compiled with GCC into one static binary and run on the stock image
  with nothing installed (it ships no compiler): throughput and latency,
  each core separately. These are the numbers every Phase 8 engine is
  compared against, and they say whether the CPU alone keeps up with
  Phase 6 rates.

**Gate:** stock numbers in `MEASURED.md` with method and command, the DSP
answer recorded with how it was established, and the CPU kernel numbers.
This is the bar every later phase is measured against.

## Phase 2: Linux owns the MCU flash over SWD

Serial Wire Debug (SWD) driven from SoC GPIOs through the Open On-Chip
Debugger (OpenOCD), with reset and BOOT0 on their own lines.

- Signed images (Elliptic Curve Digital Signature Algorithm (ECDSA) P-256
  over SHA-256, a new key for this project), independent read-back, a health
  gate, keep or revert. Every refusal rehearsed.
- A boot-time resync unit: the MCU has its own reset line, so a Linux
  reboot does not resync the link. Read identity first, reset only if
  silent, retry at most three times.

**Gate:** flash, gate and confirm, and a forced-bad image reverts by itself,
all with Linux uptime unbroken. The stock firmware restorable from backup.

## Phase 3: this project's own MCU firmware

- A board definition for the Ventuno Q's MCU if upstream Zephyr has none.
- First image: `whoami` and nothing else. Register its appid token first.
- Then a `page` verb: the MCU renders a server-side-include template with
  its own live values and streams it; Linux serves HTTP and proxies.

**Gate:** `whoami` answers 20 of 20 from Linux and parses cleanly with the
specification's reference parser; the health gate passes on it.

## Phase 4: USB transport

- A composite USB device: the CDC interface stock Bridge uses, kept, plus a
  vendor interface with bulk IN and OUT endpoints for this transport. The
  stock image also exposes a CAN interface on the same device (`gs_usb`);
  keep it, or say in the README what dropping it costs.
- The Linux side in user space (libusb or usbfs), so no kernel module.
- `linkframe` over bulk, with numbered chunks and a dropped counter for
  streams.
- Keep high-speed enumeration (480 Mbit/s), which the stock device has
  (Phase 1). Full speed stops the phase.

**Gate:** every transfer length both directions with zero check errors, and
throughput and latency against Phase 1 by the same method.

## Phase 5: handshake lines

`PG9` to `PG14` as ready, wake and data-waiting lines. Wait on the edge,
never poll.

**Gate:** idle adds no traffic; one pending block raises exactly one
interrupt.

## Phase 6: acquisition demo

Stream the MCU's analog-to-digital converters through the `acq` seam.

**Gate:** a lossless rate, and the rate where loss starts, both measured.

## Phase 7: optional second transport over PG9 to PG14

Only if both the QCS8275 pin multiplexing and the STM32H5F5 alternate
functions allow a Serial Peripheral Interface (SPI) there.

**Result, 2026-12-18:** they do not. The QCS8275 offers no serial engine
across these lines, so the phase is closed without a gate
([`MEASURED.md`](MEASURED.md), Phase 7).

## Phase 8: compute engines on the SoC

The same reference kernels on each engine, checked against the Phase 1 CPU
result: a 64-tap finite impulse response (FIR) filter,
a 4096-point fast Fourier transform (FFT), decimate-by-16, and 24-bit
converter blocks to 32-bit floating point.

| Engine | Open toolchain | Closed parts to record |
|---|---|---|
| Kryo CPU | GCC, LLVM | none |
| Adreno 623 graphics processing unit (GPU) | Mesa freedreno and Rusticl (OpenCL) | GPU microcode |
| Hexagon v75 vector extensions (HVX) | `toolchain_for_hexagon` or upstream clang, QEMU for tests; QAIC, Qualcomm's open interface compiler, for the calls from Linux | DSP runtime and firmware |
| Hexagon v75 matrix extensions (HMX) | clang built from LLVM's main branch, which added HMX in November and December 2026; no release has it yet | as HVX; the request that powers HMX up has no open definition found |

QNN is Qualcomm AI Engine Direct. Phase 1 found that the image allows
unsigned user code on the compute DSP, so HVX and HMX are not QNN-only.

**Gate:** a table of throughput, latency, power if measurable, and which
closed parts each engine needed.

**Closed 2026-12-18 on the CPU, the DSP and the GPU; HMX is a follow-up.**
Open compiler support for HMX exists only on LLVM's main branch, and the
request that powers HMX up has no open definition found. The one definition
found is in Qualcomm's Hexagon software development kit (SDK), which is
confidential under Qualcomm's license agreement, so nothing built with it
could be published here or rebuilt by a reader. See
[`MEASURED.md`, "An open route to the matrix extensions"](MEASURED.md#2026-12-19-an-open-route-to-the-matrix-extensions).

## Python, and the NPU

- An MIT Python package, installed with `pip`, with no container and no App
  Lab: the transport client, `whoami`, the `acq` block reader and the `page`
  proxy.
- Optionally a `call` / `notify` / `provide` compatibility shim written from
  documented behavior, so existing App Lab Python code can move with an
  import change.
- AI runs as a tenant on the Linux side with open runtimes (LiteRT, ONNX
  Runtime, llama.cpp); the QNN delegate is the only closed piece, in its own
  process, never linked statically.
- The end-to-end measurement: camera frame, NPU inference, result over the
  link, MCU acts on a pin. Latency and jitter for stock Bridge against this
  transport.

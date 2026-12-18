# Plan

The phases, in order, each with a gate. A phase does not start until the
previous gate passes and is recorded in [`MEASURED.md`](MEASURED.md). Every
gate after Phase 0 also requires its [`LEDGER.md`](../LEDGER.md) rows
updated.

Two boards, one method. Every phase runs on both unless it says otherwise,
and every measurement names its board.

## The two boards

| | Arduino UNO Q (ABX00162) | Arduino Ventuno Q (ABX00181) |
|---|---|---|
| Linux system on chip (SoC) | Qualcomm QRB2210 | Qualcomm QCS8275 (Dragonwing IQ-8275) |
| Microcontroller (MCU) | STM32U585 (Cortex-M33) | STM32H5F5 (Cortex-M33, 250 MHz) |
| Stock Bridge link | low-power UART 1 (LPUART1) at 1 Mbit/s | Universal Serial Bus (USB) CDC-ACM |
| SoC to MCU fast path available | SPI3, MCU as slave, `PG13` as ready line | USB 2.0 high speed; `PG9` to `PG14` as six GPIO lines |
| Neural processing unit (NPU) | none marketed | Hexagon V73 |

UART is universal asynchronous receiver-transmitter; CDC-ACM is the USB
communications device class, abstract control model, which is how a USB
device presents itself as a serial port. SPI is Serial Peripheral Interface
and GPIO is general-purpose input/output.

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
- How Bridge uses its link: on the Ventuno Q, `lsusb -v`, `dmesg` and
  `/sys/bus/usb/devices` (class, endpoints, speed); on both, which `/dev`
  node `arduino-router` opens and with which settings.
- How the stock image flashes the MCU: scripts and service units, read.
- `tools/bridgebench.py`, written against the documented MessagePack remote
  procedure call (RPC) protocol and never against the router's source:
  round-trip latency (50th and 99th percentile) and sustained throughput,
  both directions, for `call` and `notify`, payloads 1 B to 64 KiB.
- Ventuno Q only: whether the stock image lets unsigned user code run on
  the compute digital signal processor (DSP). This is a go or no-go for the
  Phase 8 Hexagon steps and for the NPU section, so it is answered before
  any transport work, not after it.
- The four Phase 8 reference kernels on the central processing unit (CPU),
  cross-compiled with GCC into one static binary and run on the stock image
  with nothing installed (it ships no compiler): throughput and latency,
  each core separately, both boards. These are the numbers every Phase 8 engine is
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
  The UNO Q already has `arduino_uno_q` upstream.
- First image: `whoami` and nothing else. Register one appid token per
  image first.
- Then a `page` verb: the MCU renders a server-side-include template with
  its own live values and streams it; Linux serves HTTP and proxies.

**Gate:** `whoami` answers 20 of 20 from Linux and parses cleanly with the
specification's reference parser; the health gate passes on it.

## Phase 4b: UNO Q, SPI transport (may run before Phase 4)

Linux `spidev` master to the STM32U585's SPI3 slave, `PG13` as the ready and
flow-control line. The stock LPUART1 router link keeps working beside it.

**Gate:** every exchange length, both directions, zero check errors;
throughput against the 1 Mbit/s UART baseline.

## Phase 4: Ventuno Q, USB transport

- A composite USB device: the CDC interface stock Bridge uses, kept, plus a
  vendor interface with bulk IN and OUT endpoints for this transport. The
  stock image also exposes a CAN interface on the same device (`gs_usb`);
  keep it, or say in the README what dropping it costs.
- The Linux side in user space (libusb or usbfs), so no kernel module.
- `linkframe` over bulk, with numbered chunks and a dropped counter for
  streams.
- Confirm high-speed enumeration (480 Mbit/s). Full speed stops the phase.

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

## Phase 7: optional second Ventuno Q transport over PG9 to PG14

Only if both the QCS8275 pin multiplexing and the STM32H5F5 alternate
functions allow an SPI there.

## Phase 8: compute engines on the SoC (Ventuno Q NPU; CPU and GPU on both)

The same reference kernels on each engine, checked against the Phase 1 CPU
result: a 64-tap finite impulse response (FIR) filter,
a 4096-point fast Fourier transform (FFT), decimate-by-16, and 24-bit
converter blocks to 32-bit floating point.

| Engine | Open toolchain | Closed parts to record |
|---|---|---|
| Kryo CPU | GCC, LLVM | none |
| Adreno 623 graphics processing unit (GPU) | Mesa freedreno and Rusticl (OpenCL) | GPU microcode |
| Hexagon V73 vector extensions (HVX) | `toolchain_for_hexagon`, QEMU for tests | DSP runtime and firmware |
| Hexagon V73 matrix extensions (HMX) | llama.cpp `ggml-hexagon` | as HVX, plus QNN if used |

QNN is Qualcomm AI Engine Direct. If Phase 1 found that the image does not
allow unsigned user code on the compute DSP, HVX and HMX are QNN-only, and
that is recorded and the HVX and HMX steps stop.

**Gate:** a table of throughput, latency, power if measurable, and which
closed parts each engine needed.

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

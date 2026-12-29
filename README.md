<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Cloudless Open Ventuno

Open firmware and a faster, cloud-free link for the Arduino Ventuno Q
(ABX00181).

- **You need:** Python 3.13 or newer and a C compiler, for the host tests;
  they need no board. For board work, a Ventuno Q on its stock image,
  reached over Android Debug Bridge (adb), plus the cross-compilers and
  Zephyr toolchain [`QUICKSTART.md`](QUICKSTART.md) names.
- **You get:** Zephyr firmware for the board's microcontroller unit (MCU),
  under the MIT License, that replaces Arduino's bootloader; a link between
  the MCU and Linux, driven from Linux user space, whose round trips are
  11 to 14 times faster than Arduino's stock Bridge with Linux's deep idle
  held off, and 12 to 20 times as the board ships; an analog input
  streamed to Linux with every block numbered and checked; and signed
  flashing that reads each image back and reverts it by itself if it fails
  a health check; and a 35-billion-parameter language model run on the
  board's signal processor with open tools only. No Arduino Cloud, no App
  Lab, no containers.
- **Start at:** [`QUICKSTART.md`](QUICKSTART.md). Its first section needs no
  board. The [releases](https://github.com/NoahChristian/Cloudless-Open-Ventuno-COV/releases)
  carry a signed image and the `cov` wheel, so the board needs no
  toolchain and no key of your own.

## What this is

The Ventuno Q carries two processors. A Qualcomm QCS8275 system on chip
(SoC) runs Linux, and an STMicroelectronics STM32H5F5 MCU sits beside it,
wired to it by Universal Serial Bus (USB), inter-integrated circuit (I2C)
and a handful of general-purpose input/output (GPIO) lines.

As shipped, every message between them is a MessagePack remote procedure
call (RPC). It goes from an App Lab app in a container, through a second
Linux process, `arduino-router`, over a USB serial port, to Arduino's
Bridge library in a sketch. A message stops at 232 bytes, a round trip
takes milliseconds, and a burst of messages from Linux can leave the MCU
answering nothing until it is reset.

This project replaces the MCU side and the link. Linux stays on Arduino's
stock image, with a few settings changed that `QUICKSTART.md` lists:

| Part | Stock | Here |
|---|---|---|
| MCU firmware | Arduino's bootloader, then a sketch on the Arduino Zephyr core | this project's own Zephyr image, MIT |
| The link | RPC messages on a USB serial port, through `arduino-router` | numbered, checked frames on a USB bulk interface, read straight from user space; no second process, no kernel module |
| Linux programs | App Lab apps, in containers | the Python package `cov`, installed with `pip`, or your own C program using the `covlink` reader |
| Signaling | none: Linux asks | three GPIO lines, so Linux sleeps until the MCU has data |
| Updates to the MCU | written over Serial Wire Debug (SWD) | the same, but signed, read back, health-checked, and reverted by itself on failure |

The image still does what the stock firmware did for the board: its three
Controller Area Network (CAN) controllers appear on Linux as `can0` to
`can2`, Linux's fan and light drivers find the controllers they expect, and
the power button reaches Linux as its Sleep key.

Beside the firmware, [`LEDGER.md`](LEDGER.md) lists every software
component on the board with its license and whether it needs a cloud
service or a container, and names each closed part with its measured cost.
The board's compute engines were measured too: four signal-processing
kernels run bit-exact on the central processing unit (CPU), on the compute
digital signal processor's (DSP's) vector unit, and on the graphics
processing unit (GPU) through open OpenCL, each timed with the board's
power ([`docs/BENCHMARKS.md`](docs/BENCHMARKS.md)).

## What it measured

Against stock Bridge on the same board. Every figure, and the image and
date behind it, is in [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md), "What
it measured".

| Measure | Stock Bridge | This project |
|---|---|---|
| Round trip, 1-byte payload, median, deep idle held off | 1515 µs | 132 µs |
| Round trip, 224-byte payload, median, deep idle held off | 3376 µs | 249 µs |
| Round trip, 1-byte payload, median, as the board ships | 2758 µs | 222 µs |
| Round trip, 224-byte payload, median, as the board ships | 4480 µs | 228 µs |
| Largest payload in one message | 232 bytes | 1013 bytes |
| Sustained, MCU to Linux | 0.94 megabytes (MB) a second | 35.65 MB/s |
| Sustained, Linux to MCU, deep idle held off | 0.062 MB/s | 21.24 MB/s; 16.25 MB/s as the board ships |
| Analog input streamed to Linux, no block lost, every sample's value checked | no stock path | 3.158 MHz, on one channel or two |
| Analog input streamed to Linux, no block lost, values not yet shown right | no stock path | 7.869 MHz, on one channel |

Deep idle is the low-power state Linux's cores fall into between messages;
waking from it takes 1.25 to 1.76 ms. This project's "as the board ships"
round trips are the middle of 20 runs on image 0.6.14; two or three runs in
the 20 were slow, with medians of 1.6 to 2 ms. The "deep idle held off"
ones are from image 0.3.3, and Bridge's are one run each. Above 3.158 MHz
the converters take turns on one channel: every block arrives, but 940 of
2,060 checked failed the values check on image 0.6.11, because the test
signal's steps land inside the samples. A test signal that no sample catches
mid-step is still to come.

### A language model on the board

Tokens a second, with 4-bit weights. The models and engines differ between
rows, so compare within a row, not down the table.

| Model | Runs on | What it needs | Writing | Writing, same engine on the CPU |
|---|---|---|---|---|
| Qwen4, 35 billion parameters, about 3 billion used for each token | the DSP's vector unit and 4 CPU cores | open tools only: upstream clang, no Qualcomm kit; an added M.2 drive | 11.3 to 15.4 | 2.2 to 2.7 |
| Qwen3.5, 4 billion | the DSP as a neural processing unit (NPU), through llama.cpp | Arduino's container image | 5.2 | 7.9 |
| Qwen3.5, 4 billion, the same file | the NPU, through GenieX | Qualcomm's open application, with its DSP code already built | 14.1 to 14.3 | 5.9 |
| Granite 4.0 H Tiny, 7 billion, 6 of 64 experts used for each token | the NPU, through GenieX | the same | 21.9 to 22.1 | 19.7 |
| any | the DSP's matrix unit, with code built here | Qualcomm's software development kit (SDK) | not measured, see [`docs/HMX.md`](docs/HMX.md) | |

The 35-billion model read a 2,632-token document in 73 seconds, 3.8 times
faster than the CPU and for a third of the energy. Through GenieX the
4-billion model reads a 512-token prompt at about 1,520 tokens a second,
against 116 through Arduino's image. Every measured row still runs on
Qualcomm's closed DSP firmware. The commands and conditions are in
[`docs/BENCHMARKS.md`](docs/BENCHMARKS.md#the-neural-processing-unit-npu).

**Status:** Phases 0 to 6 passed. Phase 7, a second link over the GPIO
lines, closed as not possible on this board. Phase 8, the compute engines,
closed with the DSP's matrix unit unmeasured; why is
[`docs/HMX.md`](docs/HMX.md). The last section of the plan, Python and the
NPU, is in progress. The NPU runs synthetic 8-bit
networks at up to 18.3 trillion operations a second, through Qualcomm's
closed runtime, which you install yourself. Through llama.cpp, an open
runtime, run from Arduino's container image, it reads a 4-billion-parameter
language model's prompt 3.9 times faster than the CPU and writes its
answer 1.5 times slower; through Qualcomm's GenieX, which carries a newer
llama.cpp, the NPU is faster at both
([`docs/BENCHMARKS.md`](docs/BENCHMARKS.md#the-neural-processing-unit-npu)).
[`STATUS.md`](STATUS.md) lists every claim and where its proof is;
[`docs/PLAN.md`](docs/PLAN.md) has the gate for each phase.

## What it costs

- **Arduino sketches, Bridge and App Lab stop working.** The image replaces
  Arduino's bootloader, and the router and App Lab are stopped and disabled
  while it is on the chip, because the router opens the same serial port.
  A program written against Bridge needs porting to this link. A package
  upgrade of `arduino-router` enables them again, so check after every
  update.
- **Back up before the first flash; the flasher keeps one rollback.** Each
  flash replaces its rollback with what it found on the chip, so after two
  flashes of this project's images, a revert restores the first of them,
  not Arduino's firmware. [`QUICKSTART.md`](QUICKSTART.md), "back up,
  flash, go back", takes the backups, saves the first rollback, and has
  the steps back to Arduino.
- **The flasher accepts only images signed by the key in `keys/`.** A
  release image is signed with it. To flash an image you built, make your
  own pair with `python tools/mcuimg.py keygen` and replace the public key
  there, as the same section shows; release images then stop being
  accepted until the project's key is put back.
- **Inputs are 0 to 3.3 V, and a run given `--drive-a0` drives A0.** From
  release v0.6.15, which carries `cov` 0.2.6, a converter run drives nothing
  without it. The wheel in release v0.6.14, `cov` 0.2.5, does by default:
  there a run given no `--pins` puts the
  digital-to-analog converter's (DAC) test triangle on A0, and on A1 with
  two channels, and leaves the DAC driving there until `cov acqstream
  release`: connect nothing to those pins, or name your pin with `--pins`.
  A 1 MHz sine on A3 came through at its own frequency.
- **Closed parts remain.** The DSP's runtime, the NPU libraries and the
  GPU's microcode are Qualcomm's; [`LEDGER.md`](LEDGER.md) names each one
  and what it costs.
- **The DSP's matrix unit stays closed.** Building code for it needs two
  headers found only in Qualcomm's SDK;
  [`qualcomm/fastrpc#451`](https://github.com/qualcomm/fastrpc/issues/451)
  asks Qualcomm to publish them, and [`docs/HMX.md`](docs/HMX.md) says why
  they matter.

## The fan, the lights and the power button

From image 0.6.16 the microcontroller runs these with code of this project's own
([`docs/notes/mcu/board-duties.md`](docs/notes/mcu/board-duties.md)).

**A restart you can see coming, and stop.** Hold the power button, the one lying
flat near the UNO marking, and the lights count down:

| Held for | Lights | If you let go |
|---|---|---|
| 0 to 9 s | the first light blinks yellow | nothing happens |
| 9 to 10 s | all four are red | nothing happens |
| 10 s | dark | too late: the board has restarted |

Linux keeps running until the restart, so letting go loses nothing. The restart
itself cuts the power without shutting Linux down. For the first 2 minutes after
power-on the button cannot restart the board, which leaves time to reach a
faulty one over the network and put it right.

**When Linux is not in control,** while it starts or if it never does, the
microcontroller looks after the board by itself:

- One light glows dim white from power-on until Linux takes over the lights, so a
  starting board does not look dead.
- The fan stays off while Linux starts. If Linux has not set it after 5 minutes,
  it runs at 20%.
- One light blinks red if the processor has not come up, for example on a USB
  supply that is too weak.
- The power button still restarts the board.

**The true values.** `cov board` prints the fan's counted speed and its drive, and
what each light shows, straight from the microcontroller. Linux's own files show
less: they go through drivers for chips this board does not have.

## Where the rest is

To get started you need only [`QUICKSTART.md`](QUICKSTART.md). Everything
under `docs/` is the evidence and the reasoning; none of it is required
reading.

| File | What it holds |
|---|---|
| [`QUICKSTART.md`](QUICKSTART.md) | host tests, the `cov` package, building, signing and flashing the image |
| [`STATUS.md`](STATUS.md) | what is proved, one row per claim, each linked to its evidence |
| [`LEDGER.md`](LEDGER.md) | every software component on the board, its license, and what is closed |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | every wire between the processors, stock against this project, where the speed came from, and where each part of the tree lives |
| [`docs/PROTOCOL.md`](docs/PROTOCOL.md) | the link's frames and verbs |
| [`docs/VERBS.md`](docs/VERBS.md) | adding a verb of your own: a function, a table row and a call from Linux |
| [`docs/TENANT.md`](docs/TENANT.md) | adding your own code at the acquisition seam |
| [`docs/BENCHMARKS.md`](docs/BENCHMARKS.md) | the compute engines compared |
| [`docs/MEASURED.md`](docs/MEASURED.md) | every measurement, dated, with the command that produced it |
| [`docs/PLAN.md`](docs/PLAN.md) | the phases and the gate for each |
| [`docs/PROVENANCE.md`](docs/PROVENANCE.md) | every fact taken from another source |
| [`docs/LICENSING.md`](docs/LICENSING.md) | where the license boundary falls |

## Ground rules

- **No claim without a capture.** Every row of `STATUS.md` points at a dated
  entry in `docs/MEASURED.md`.
- **Measure the stock stack first.** Arduino's Bridge over its stock link is
  the baseline every later number is compared against.
- **Keep the vendor path working**, or say here what it costs.
- **Sources:** open-licensed code, published documents and this project's own
  measurements. GPL-3.0 tools such as `arduino-router` and App Lab are
  benchmarked as black boxes and never read for implementation.

## License

MIT, see [`LICENSE`](LICENSE), except one bench script that closely follows
Arduino's and the patches to Zephyr, which are Apache-2.0
([`LICENSES/Apache-2.0.txt`](LICENSES/Apache-2.0.txt)). Files under `vendor/`
keep their own license file. The boundary is in [`docs/LICENSING.md`](docs/LICENSING.md).

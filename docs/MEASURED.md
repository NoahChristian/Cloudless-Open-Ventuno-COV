# Measured

Dated entries, newest first. Each says what was run, on what, with which
command, and what came back. `STATUS.md` rows point here; a claim with no
entry here is not a claim this project makes.

Every entry names its board, or `none` for host-only work.

The Phase 1 entries below cover the stock storage, the microcontroller unit
(MCU), the central processing unit (CPU) cores, the compute digital signal
processor (DSP) and the Bridge link over Universal Serial Bus (USB). They
were taken on one Ventuno Q over Android Debug
Bridge (adb), with times from the bench personal computer (PC): the board's
own clock reads 2026-06-05, so times in its logs are wrong. Before the
backup, the expired default password of the login user `arduino` was
changed on the board's first-login prompt; nothing else was changed before
it.

## 2026-12-19, an open route to the matrix extensions

**Board:** none. **What was checked:** whether code for the Hexagon matrix
extensions (HMX) of the Ventuno Q's compute digital signal processor (DSP)
can be built with open tools. It was prompted by an open project that runs
Hexagon vector extensions (HVX) code on this board's DSP without Qualcomm's
Hexagon software development kit (SDK).

**LLVM's main branch has HMX; no release does.** The HMX instructions,
intrinsics, builtins and the header `hmx_hexagon_protos.h` landed on LLVM's
main branch in commits `96b0a96f1a` (2026-11-19) and `72a04b85b2`
(2026-12-15). Release `llvmorg-23.1.8` has neither, and Qualcomm's open
`toolchain_for_hexagon` follows LLVM releases, newest 23.1.6. Ubuntu's clang
21.1.8, which builds this project's HVX kernels, refuses
`bias = mxmem2(...)` as an unrecognized instruction and has no `-mhmx`
option.

**A clang built from main assembles them.** clang and lld were built from
LLVM commit `f55a4524915`, for the Hexagon target only, in Windows Subsystem
for Linux (WSL) on the bench personal computer (PC): 27 minutes from
download to finish with 16 compile jobs, and a 2.1 GiB build tree. The
configuration, with CMake from PyPI in a virtual environment and nothing
installed system-wide:

```
cmake -G Ninja -S llvm -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DLLVM_USE_LINKER=lld \
  -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=Hexagon \
  -DLLVM_ENABLE_ASSERTIONS=OFF -DLLVM_PARALLEL_COMPILE_JOBS=16 -DLLVM_PARALLEL_LINK_JOBS=2 \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF \
  -DLLVM_INCLUDE_DOCS=OFF -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_ENABLE_ARCMT=OFF
ninja -C build clang lld llvm-objdump llvm-nm llvm-readelf
```

With it, `--target=hexagon -mv75 -mhvx -mhmx` defines `__HMX__` and
`__HMX_ARCH__` 75. A test file using the four HMX instruction forms of the
project below compiles, and `llvm-objdump --mcpu=hexagonv75 --mattr=+hmx`
decodes it back to the same four instructions; without `--mattr=+hmx` it
prints them as unknown. Without `-mhmx` the file is refused. Whether these
encodings run correctly on the DSP is not measured.

```
9203c3fe { bias = mxmem2(r3) }
920044e2 { activation.hf = mxmem(r0,r4):deep
9201e4ef   weight.hf = mxmem(r1,r4) }
a6e2e504 { mxmem(r2,r5):after.hf = acc }
```

**Powering HMX up.** Qualcomm's open `hexagon-mlir` (BSD-3-Clause) powers
HMX up with an HMX request to the DSP runtime's `HAP_power_set`, after a
core clock vote, because an HMX-only vote drops the core clock on v75. It
takes the request's layout from the SDK's `HAP_power.h` instead of defining
it, and Qualcomm's open stand-in for that header in `QcNode` has no HMX
request. No open definition of the request was found.

**Unsigned code.** A port of `afsozer/hexagon-qwen4` to this board,
`zenodante/hexagon-qwen4-v75`, published under the MIT License, reports HMX
results from a DSP session opened in unsigned mode, the way this project's
benchmark opens it. Its HMX build uses Qualcomm's `hexagon-clang` 19.0.07
and the Hexagon SDK 6.6 headers. This is that project's report, not a
measurement here.

**Correction to the 2026-12-18 entry.** It said no open toolchain targets
HMX; that holds for LLVM's releases, and LLVM's main branch was not checked.
It also said a benchmark built with the SDK could not be published here.
That refers to the program: results measured under Qualcomm's agreement can
still be recorded here as results.

**Result:** HMX is still not measured. Next is a minimal check on the board,
built with this clang and using only the calls that reserve and lock HMX, to
find out whether unsigned code can use HMX here and whether the power
request is needed.

## 2026-12-18, Phase 8 closed without the matrix extensions

**Corrected 2026-12-19:** LLVM's main branch has HMX support, and the
publication point below refers to programs, not results; see [the 2026-12-19
entry](#2026-12-19-an-open-route-to-the-matrix-extensions).

**Board:** none. **What was checked:** which toolchains can build code for
the Hexagon matrix extensions (HMX) of the Ventuno Q's compute digital
signal processor (DSP), Hexagon v75.

**No open toolchain does.** Upstream clang, which builds this project's
Hexagon vector extensions (HVX) kernels, has no HMX target. The llama.cpp
`ggml-hexagon` backend that `PLAN.md` named is built with Qualcomm's Hexagon
software development kit (SDK), not with open tools.

**Qualcomm's Hexagon SDK is the only route found.** Version 6.7.0.1 was
installed on the bench personal computer (PC) through Qualcomm Software
Center, under Qualcomm's license agreement for it. Under that agreement, the
SDK and everything in it is Qualcomm's confidential material. So a benchmark
built with it could not be published here, and a reader could not rebuild or
check it without entering the same agreement. This project publishes only
what any reader can rebuild from what is in the repository and open
toolchains.

**The work on this project is done with an artificial intelligence (AI)
assistant whose processing location could not be confirmed.** Reading the
SDK's contents through it was stopped once that was found, and no HMX code
was written. Nothing from the SDK is in this repository.

**Result:** HMX is not measured. Phase 8 is closed on the central processing
unit (CPU), the DSP's scalar core and HVX, and the graphics processing unit
(GPU), all measured in the Phase 8 entry below. HMX numbers can still be
added, measured by someone working under Qualcomm's agreement and recorded
as results only.

## 2026-12-18, Phase 5 on kernel 1093: the ready line through the key device

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, the MCU on its own image
0.5.5, the router units disabled, sleep disabled as in the entry below.
**Tools:** `tools/handshake.py`, run on the board as the login user;
`tools/mcuflash.py`.

**The ready line.** General-purpose input/output (GPIO) 69 belongs to the
kernel's key driver on this kernel, so `handshake.py` now reads it through
that driver's input device when it cannot request the line, and prints
`ready_via=key device /dev/input/event0`. Why this way, and what it needs,
is in [`notes/mcu/handshake.md`](notes/mcu/handshake.md), "Ready through the
key device". Every Phase 5 check passed:

| Check | Result |
|---|---|
| `levels` | ready 1, attention 0, wake 0, read through the key device |
| `ready`, twice | ready fell once and rose once, 0.55 s after each reset; no extra edge; the MCU counted one change |
| `idle --sec 60` | no attention event or interrupt, one MCU main-loop wake, 10 ms of the tool's own CPU time |
| `blocks --count 1000` | 1000 received, none lost, late or damaged; 1000 rising edges and 1000 interrupts |
| `burst --count 20` | 20 received in one edge and one `take` call |
| `wakegate` | no edge while nobody listened; 5 queued; one edge after wake rose; 5 received |

Each reset reached `systemd-logind` as "Suspend key pressed short", and the
board stayed up.

**BOOT0 was floating.** The first `ready` run left the MCU in
STMicroelectronics' bootloader, `0483:df11`, not on its own image. The stock
router's start-up is what drove line 47 (BOOT0) low, and with the router
disabled since Phase 3, nothing drove it after a reboot. With line 47 driven
low, one more reset brought the own image back, answering `whoami` 5 of 5.
`mcuflash.py` now drives BOOT0 before every reset, and `resync`, which the
boot unit runs, drives it low first. After a reboot, the boot unit logged
`resync: line 47 (BOOT0) driven low`, line 47 read back as an output, and
`ready` passed again with the own image back after the reset. See
[`notes/mcu/flash.md`](notes/mcu/flash.md), "BOOT0".

## 2026-12-18, Phase 8: the reference kernels on each compute engine

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, after the board changes in
the next entry, with the login manager stopped. **Tool:**
`tools/enginebench.py --cpus 0,2,4 --repeat 3 --hold 10`, which builds every
program from this repository, copies it to the board and runs it as the login
user, without root. The report, with the compilers, flags, package versions
and a hash of every file it ran, is kept with the board's backups.

Every output of every kernel on every engine was compared with `dspref` on
the central processing unit (CPU) before anything was timed, and **all 36
comparisons were bit-exact**: the finite impulse response (FIR) filter,
decimate-by-16, the 4096-point fast Fourier transform (FFT) and 24-bit to
float, on the compute digital signal processor (DSP) as scalar code and with
the Hexagon vector extensions (HVX), and on the graphics processing unit
(GPU) through OpenCL, three runs each. Why exact equality is possible is in
[`notes/bench/hvx.md`](notes/bench/hvx.md), "Why the outputs can match
exactly".

**Throughput,** million samples per second. CPU rows are one run each; DSP
and GPU cells give the lowest and highest of three runs.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 19.6 | 299 | 41.1 | 925 |
| CPU core 2 | 21.9 | 333 | 45.9 | 1021 |
| CPU core 4 | 3.31 | 53.8 | 7.34 | 130 |
| DSP, scalar | 4.68–5.26 | 79.5–85.0 | 5.86–6.01 | 242–371 |
| DSP, HVX | 103–111 | 190–273 | 9.02–11.5 | 594–1477 |
| GPU, OpenCL | 4.30–7.62 | 4.60–8.95 | 0.37–0.64 | 8.53–9.94 |

**Latency,** the median time in microseconds for one 4096-sample block, from
the calling program on Linux: a function call on the CPU, one FastRPC call on
the DSP, and copy in, run and copy out on the GPU.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 209 | 13.7 | 99.7 | 4.43 |
| CPU core 2 | 187 | 12.3 | 89.2 | 4.01 |
| CPU core 4 | 1236 | 76.2 | 558 | 31.5 |
| DSP, scalar | 961–1684 | 209–221 | 857–865 | 145–651 |
| DSP, HVX | 221–697 | 173–692 | 542–1420 | 143–692 |
| GPU, OpenCL | 2989–3130 | 1295–3112 | 6910–16300 | 1432–2856 |

**DSP cycles per block,** from the DSP's own counter, which varied by under
0.2% across the three runs: scalar 1,162,653 / 71,215 / 1,016,014 / 15,525,
HVX 42,225 / 21,536 / 524,220 / 2,863, in the column order above. So HVX does
the FIR filter in 27.5 times fewer cycles, decimation in 3.3, the FFT in 1.9
and the conversion in 5.4. The wall times move between runs while the cycle
counts do not, so the variation is on the Linux side of the call.

**Power,** the rise in the board's input power over idle, in watts, while the
kernel ran back to back for 10 s. Idle was 8.82 to 8.96 W.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 1.21 | 1.19 | 1.91 | 1.29 |
| CPU core 2 | 1.63 | 1.70 | 2.07 | 2.02 |
| CPU core 4 | 0.38 | 0.37 | 0.42 | 0.38 |
| DSP, scalar | 0.63–0.92 | 0.61–0.68 | 0.63–1.40 | 0.37–0.61 |
| DSP, HVX | 1.13–2.60 | 0.92–1.15 | 0.61–0.67 | 0.56–2.15 |
| GPU, OpenCL | 1.43–1.93 | 1.08–1.13 | 1.36–1.85 | 1.02–1.12 |

The DSP and GPU figures include the CPU core that keeps issuing the calls.
What the reading covers is in [`notes/bench/power.md`](notes/bench/power.md).

**Closed parts each engine needed:**

| Engine | Closed parts |
|---|---|
| CPU | none |
| DSP, scalar and HVX | the DSP firmware `qcom/qcs8300/cdsp0.mbn`, and the DSP-side process image `fastrpc_shell_unsigned_3` in `/usr/lib/dsp/cdsp`, both as in Phase 1. The module itself was built with upstream clang and is unsigned |
| GPU | the Adreno microcode `qcom/a650_sqe.fw` and `qcom/a623_gmu.bin`, from Ubuntu's `linux-firmware`; `qcom/qcs8300/a623_zap.mbn` is present too, and whether it was loaded was not checked. The driver, Mesa 25.2.8 with Rusticl, is open |
| Hexagon matrix extensions (HMX) | not measured: no open toolchain targets it; see below |

**What it shows:**

- **HVX is the fastest engine for the FIR filter,** 103–111 million samples
  per second against 21.9 on the fastest CPU core, and for 24-bit to float
  when its calls run at their faster level. For the FFT, the fastest CPU core
  beats it: only the seven widest FFT stages are vectorized.
- **At 4096 samples, a GPU launch costs more than the work.** 24-bit to float
  took 258–321 us of GPU time per block, by the GPU's own timestamps, for work
  the fastest CPU core does in 4 us. Most of each launch's cost is on the CPU,
  in the OpenCL driver, so this block size measures that cost, not the GPU's
  arithmetic.
- **The DSP's call cost sets its latency.** One FastRPC call took 143 us at
  best, more than the HVX FIR filter's own 42,225 cycles, which is about 30 us
  at the measured clock.

**Not shown:** HMX, because nothing open targets it:
upstream clang 21 has no HMX target feature, and llama.cpp's Hexagon backend
builds its DSP code only with Qualcomm's Hexagon software development kit
(SDK). The GPU at block sizes large enough to hide the launch cost. Why the
DSP's call time moves between about 150 us and 690 us.

## 2026-12-18, board changes before Phase 8

**Board:** Ventuno Q. **Tools:** `apt-get`, `systemctl`, `journalctl` and the
board's device tree under `/proc/device-tree`, as root over Android Debug
Bridge (adb).

Connecting the board to Ethernet let it install updates, and from here on
every entry is on the updated board:

- **Updates.** The board's own unattended upgrades, then one
  `apt-get upgrade` for the rest, installed about 510 Ubuntu 24.04 updates
  from `noble`, `noble-updates` and `noble-security`, with no release
  upgrade. They brought kernel `6.8.0-1093-qcom` (from `1078`), and five
  Arduino packages: `arduino-router` 0.11.0, `arduino-app-cli` 0.15.0,
  `arduino-app-lab` 0.13.0, `arduino-cli` 1.6.0 and
  `arduino-ventunoq-config` 0.4.1. `linux-firmware-dragonwing` stayed held.
  `dpkg --audit` was clean after each step.
- **Rusticl.** `mesa-opencl-icd` and `clinfo` were installed, with Mesa
  25.2.8-0ubuntu0.24.04.5. The earlier Mesa 25.2.8-0ubuntu0.24.04.1 packages
  were saved on the board first, checked against the installed files'
  checksums, for a rollback.
- **The router came back.** The `arduino-router` upgrade enabled and started
  the four units Phase 3 had disabled. They were disabled again, as in
  [`QUICKSTART.md`](../QUICKSTART.md), and stayed down across a reboot. The
  microcontroller's (MCU's) own image, 0.5.5, was intact: 20 of 20 `whoami`
  replies parsed.
- **General-purpose input/output (GPIO) 69 is now a Sleep button.** On kernel
  1093, the device tree has a `gpio-keys` node, `sleep-button`, on GPIO 69
  with key code `0x8e` (Sleep) and `wakeup-source`. GPIO 69 is the MCU's ready
  line from Phase 5, so Linux now holds it, and requesting it fails with
  `EBUSY`. An MCU reset held the line long enough for `systemd-logind` to log
  "Suspend key pressed long" and suspend the board into deep sleep, from which
  nothing reachable woke it: it took a power cycle.
- **Sleep is now off.** `/etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf`
  sets `HandleSuspendKey`, `HandleSuspendKeyLongPress`, `HandleHibernateKey`
  and `HandleHibernateKeyLongPress` to `ignore`, and `sleep.target`,
  `suspend.target`, `hibernate.target`, `hybrid-sleep.target` and
  `suspend-then-hibernate.target` are masked. `systemd-logind` answers
  `CanSuspend` with `no`. Undo: delete the file, and `systemctl unmask` the
  five targets.
- **The login manager never starts without a monitor.** Arduino's drop-in
  `show_distribution_terms.conf` runs a terms screen before `gdm`. With no
  display it fails and retries every few seconds, and it used 5 min 25 s of
  CPU time in its first 19 minutes. It ran through the earlier phases too,
  and it ends when the terms are accepted on a screen. For Phase 8, `gdm` was
  stopped before measuring, which ends the loop until the next boot.
- **A bootloader burn waits on a flag.** `arduino-ventunoq-config` installs
  `arduino-burn-bootloader-ventunoq.service`, which writes Arduino's
  bootloader to the MCU through `arduino-cli burn-bootloader -P jlink` unless
  `/var/lib/arduino-ventunoq-config/bootloader_burned.flag` exists. The flag
  exists, and the unit was skipped on both boots since. Deleting the flag
  would replace this project's MCU image at the next boot.

## 2026-12-18, Phase 7: no Serial Peripheral Interface on PG9 to PG14

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`). **Tools:** the board's own pin controller tables, read as root
from `/sys/kernel/debug/pinctrl/f100000.pinctrl/pinmux-functions` and
`pinmux-pins`; STMicroelectronics' pin data for the board's package,
`stm32h5f5ljhxq-pinctrl.dtsi`; the schematic, V1.0. Nothing was written to
either processor.

Phase 7's condition is that both processors allow a Serial Peripheral
Interface (SPI) on these six lines. The microcontroller (MCU) side allows
part of one; the Qualcomm side allows none.

| MCU pin | Linux line | SPI on the STM32H5F5 | Functions on the QCS8275, besides general-purpose input/output (GPIO) |
|---|---|---|---|
| `PG9` | 69 | SPI1 master in, slave out (MISO) | `cam_mclk`, `ddr_pxi0` |
| `PG10` | 92 | SPI1 chip select | `qup1_se6`, a serial engine shared with GPIO 89, 90 and 91 |
| `PG11` | 42 | SPI1 clock | `qup1_se3`, a serial engine shared with GPIO 41 |
| `PG12` | 63 | SPI6 MISO | none |
| `PG13` | 95 | SPI6 clock | none |
| `PG14` | 96 | SPI6 master out, slave in (MOSI) | none |

The pairs are as measured in Phase 5. All six lines were unclaimed on Linux
at the time, neither muxed nor held as GPIO.

- **On the MCU,** SPI1 has no MOSI in this range, and SPI6 has no chip
  select. SPI6 on `PG12` to `PG14`, with a GPIO as its chip select, is the
  only complete SPI the six lines allow on that side.
- **On Linux,** an SPI needs its clock and data lines from one Qualcomm
  serial engine. Only two of the six lines belong to any serial engine, and
  each belongs to a different one. GPIO 63, 95 and 96, the lines SPI6
  would need, offer nothing but GPIO.
- **The engines' other pins do not reach the MCU.** In the schematic's text,
  GPIO 41 and 91 appear only on the module's pages (1 to 3). GPIO 89 and 90
  also run through a level translator to the 40-pin header (page 27). None
  of the four appears on the MCU's page (11).

So Linux cannot run a hardware SPI over these lines, and **Phase 7 is
closed as not possible on this board.** Driving SPI from Linux by toggling
GPIO was not attempted; the plan asks for an SPI the hardware provides. The
lines stay as Phase 5 uses them.

The record of the pin tables is `pinmux-functions.txt` in the phase's
folder of records, kept outside the repository.

## 2026-12-18, Phase 6: the converter through the acq seam

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.5.0 to 0.5.5, each
flashed by `mcuflash.py`, health-checked and kept with the Linux session
unbroken; `tools/acqstream.py` on the board as `arduino` through group
`plugdev`, or as root for `--idle-off`; the board's OpenOCD over Serial
Wire Debug (SWD) for register reads, as root, with the MCU running and never halted. 0.5.5 is on
the board: 80956 bytes, SHA-256 `8e1d0664…416e`, and a rebuild from the
committed tree is identical to it byte for byte. How it works:
[`docs/notes/mcu/acq_run.md`](notes/mcu/acq_run.md).

**The gate, on 0.5.5.** `acqstream.py run` and `sweep`. LOSSLESS means every
block the MCU numbered arrived, in order, with a measured interval within a
quarter of the expected one and values within the bounds of the predicted
triangle, and the MCU counted no drop, interval refusal, direct memory
access (DMA) or converter overrun, send failure or DMA error. Samples per second is what arrived,
over the run's wall-clock time.

| Linux idle states | Rate | Runs | Result |
|---|---|---|---|
| as shipped | 100 kHz | 1 of 60 s | LOSSLESS: 125005 blocks, 6.0 million samples |
| as shipped | 120 kHz | 3 of 30 s | LOSSLESS each: 75002, 75007 and 75018 blocks; queue peak 26 to 33 of 64 |
| as shipped | 140 kHz | 1 of 10 s | **loss starts:** 1425 of 29183 blocks dropped with the queue full; 129192 samples/s arrived |
| as shipped | 160 to 800 kHz | 1 of 10 s each | dropped, queue full; 138177, 147833, 165268, 282767 and 250530 samples/s arrived at 160, 180, 200, 400 and 800 kHz |
| deep idle held off | 100 to 140 kHz | 1 of 10 s each | LOSSLESS |
| deep idle held off | 160 kHz | 1 of 10 s, then 3 of 30 s | 20 of 33336 dropped in the first, in one burst that filled the queue; then LOSSLESS three times, 100000 to 100002 blocks each |
| deep idle held off | 180, 200 kHz | 1 of 10 s each | LOSSLESS |
| deep idle held off | 400 kHz | 1 of 10 s, then 3 of 30 s | LOSSLESS, then 42 of 250005 dropped in one of three; the queue peaked at 55 to 64 of 64 in all four |
| deep idle held off | 600, 800 kHz | 1 of 10 s each | dropped, queue full; 455084 and 397912 samples/s arrived |
| either | 1.2 MHz | 1 each | refused at start, status 3 |

Every run above reported 0 interval refusals, 0 DMA or converter overruns, 0
send failures, 0 blocks with values off the triangle, and a measured median
interval equal to the expected one to the microsecond. A0 read 1533 to 1536
with the digital-to-analog converter (DAC) held at 1536. Deep idle was held off by holding
`/dev/cpu_dma_latency` open at 0, as in the Phase 4 entry.

So, with Linux as shipped: **lossless at 120 kHz, and loss starts at
140 kHz**, where fewer samples arrive each second than are made and the
queue fills. With deep
idle held off, 160 kHz held for 90 s, but a single pause long enough to fill
the queue was seen once at 160 kHz and once at 400 kHz.

**How the image got there.** Each fault below was found from a counter, an
SWD register read or Zephyr's source, then fixed in the next image:

| Image | What was seen | Why |
|---|---|---|
| 0.5.0 | `acq` start returned status 5 | Over SWD, ADC1 was enabled and its data register held 1537 with the DAC at 1536, so the converter and the loopback worked. Zephyr's general-purpose direct memory access (GPDMA) driver refuses a burst length that is not a whole number of data items, and it counts burst length in bytes; 1 was given for 2-byte items. |
| 0.5.1 | 1 block in 3 s, refused on its interval | Over SWD during a run: GPDMA1 channel 7 idle (`CSR` 0x201: idle, half-transfer flag set and never serviced), linked-list register 0, block count 0, destination at the end of the buffer: one pass and stop. The driver builds its circular list and enables the half-transfer interrupt only when the block's `source_reload_en` is set; `cyclic` is read only on its hardware abstraction layer (HAL) path. A second run's loopback read 1987, not 1536: with the triangle on, the DAC adds a counter that only a timer trigger moves. |
| 0.5.2 | 625 of 625 blocks at 10 kHz, every interval 4800 µs, no overrun; every block failed the first values check | The check assumed neighbors differ by about a code. Captured at 1 and 10 kHz (688 blocks): values 1528 to 2569, slope ±1.0 code per sample in 97% of blocks and a turn in the rest, and every eighth code about 20 low, the same at both rates. The check now fits the triangle once and predicts each block by its number: nine in ten samples within 20 codes, all within 33; every captured block passes, and every one fails when numbered one off. |
| 0.5.2 | 5 of 1042 blocks lost at 10 kHz; about 800 blocks/s arrived at any higher rate | All losses were overwrites of the depth-one slot, which loses a block whenever the reader pauses for more than one block (4.8 ms here). The reader spent 46 µs a block on the board, so it was not the limit. `usblink.py stream` on the same image: 251-byte frames at 3660 a second, 1011-byte frames at 1.28 megabytes (MB) per second. |
| 0.5.3 | 64-block queue, up to 4096 bytes per transfer: 10 kHz LOSSLESS; 7, 62 and 194 dropped at 50, 100 and 200 kHz; at 400 kHz the stop request got no reply and the MCU answered nothing | The sender looped until the queue was empty, which never happens when blocks come faster than USB takes them, so the main loop never read the stop. `mcuflash.py resync` reset it. |
| 0.5.4 | One transfer per main-loop pass, and a reader fit of 6.7 ms on the board where it had tried all 2046 phases: 10, 50 and 100 kHz LOSSLESS; stop answered up to 1.2 MHz | At 1.2 MHz, 2 DMA overruns and every received block off the triangle, median interval 42 µs against 40; why the values broke was not traced. At 2.4 MHz the stop was never answered and the next request timed out on Linux: a callback every 20 µs left the main thread no time. Reset again by `resync`. |
| 0.5.5 | The rate capped at 800 kHz, the fastest with neither fault | the gate, above |

Both 0.5.4 changes landed in one image, so which of them ended the 50 kHz
drops is not known.

**The gates were seen to fire:** the values check failed every block on
0.5.2 against the real signal, before it was understood. In the reader's
selftest, each planted fault failed by name and the file was restored byte
for byte: a values check that always passes (5 checks failed), the fit
without its smallest-offset rule (1 failed), and a first block that no
longer counts the numbers before it as lost (1 failed). The phase-fit case
caught that ambiguity in the fit before it reached the board.

**Not shown:** why every eighth code reads low; why the values broke at
1.2 MHz; whether a reader in C, or the analog switch on `PI8` the board's
Arduino core names for the voltage reference, VREF+, changes any of this.

## 2026-12-18, Phase 5: the handshake lines

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.4.0 and 0.4.1;
`tools/handshake.py` on the board as `arduino` through groups `gpiod` and
`plugdev`; the board's OpenOCD over SWD for the wiring tests, as root, with
the MCU running and never halted. How it works:
[`docs/notes/mcu/handshake.md`](notes/mcu/handshake.md).

**Which MCU pin reaches which Linux GPIO.** Every Linux line made an input
first: line 95 had been left an output by the stock router unit. Then over
SWD each of `PG9` to `PG14` was driven high and low while Linux read all six
lines, and Linux drove each line while SWD read the port's input register.
Both directions, the same pairing, and every other line stayed low:

| MCU drives high | Linux reads 42 63 69 92 95 96 | Linux drives high | MCU reads PG9..PG14 |
|---|---|---|---|
| `PG9` | 0 0 1 0 0 0 | 69 | 1 0 0 0 0 0 |
| `PG10` | 0 0 0 1 0 0 | 92 | 0 1 0 0 0 0 |
| `PG11` | 1 0 0 0 0 0 | 42 | 0 0 1 0 0 0 |
| `PG12` | 0 1 0 0 0 0 | 63 | 0 0 0 1 0 0 |
| `PG13` | 0 0 0 0 1 0 | 95 | 0 0 0 0 1 0 |
| `PG14` | 0 0 0 0 0 1 | 96 | 0 0 0 0 0 1 |

With the MCU's own pull-up, `PG9` to `PG11` still read low on both sides and
`PG12` to `PG14` read high; driven, all six followed. The port was put back
to its reset state afterward and read back as `0xffffffff`. The first run's
MCU-side readings were wrong, through the test script's own fault: it read
OpenOCD's register words, printed without `0x`, as octal. The second run
fixed that; the table is from it, and from the first run's Linux side.

**Only 69 and 92 interrupt Linux.** Image 0.4.0 put ready on `PG12` (63) and
attention on `PG14` (96). Linux read both lines' levels change, but blocks
were never taken: line 96's row in `/proc/interrupts`,
`msmgpio 96 Edge cov-handshake`, stayed at 0 while the MCU counted one
attention raise, and line 63 showed no edge across an MCU reset. Toggling
`PG14` over SWD three times gave Linux level changes and 0 interrupts. Then
edge requests on 42, 63, 69, 92 and 96, and each `PG` pin pulsed over SWD:

| Line | Interrupts for one pulse |
|---|---|
| 42 | 0 |
| 63 | 0 |
| 69 | 2 |
| 92 | 2 |
| 96 | 0 |

Interrupts on this pin controller do work: other `msmgpio` rows had counted
(lines 3 and 16). Why three lines do not was not found. Image 0.4.1 moved
ready to `PG9` (69) and attention to `PG10` (92); wake stays on 95 to `PG13`,
an MCU input, which counted its edges on both images.

**Flashes:** 0.4.0 (75716 bytes, SHA-256 `0ad108f8…3ca3`) and 0.4.1 (75716
bytes, `497d02ec…88de`), each through the signed path, read back matching,
health-checked and kept, the Linux session unbroken. 0.4.1 is on the board.

**The gate on 0.4.1, `handshake.py`:**

| Run | Result |
|---|---|
| `idle --sec 60`, listening, nothing pending | 0 attention events, 0 interrupts on line 92, MCU main loop woke once (for the closing `hsstat` request), the tool used 0.0 ms of processor time and was switched in once |
| `blocks --count 1000 --interval-ms 20 --size 64`, twice | 1000 received, 0 lost, late or damaged; **1000 rising edges, 1000 interrupts, 1000 MCU raises**, 1000 `take` calls; edge to blocks in hand 584 and 583 µs median, 2662 and 3730 µs p99 |
| `blocks --count 200 --interval-ms 5 --size 1011` | 200 received intact; 200 edges, 200 interrupts, 200 raises; 1798 µs median |
| `burst --count 20 --size 64`, queued at once | 1 edge, 1 raise, one `take`, all 20 received |
| `burst --count 40 --size 64`, three times | the queue holds 32: 32 received intact, 8 dropped after them, 1 edge, 1 raise |
| `wakegate` | 5 blocks queued with wake low: 0 edges in 1 s; wake raised: exactly 1 edge, all 5 received; MCU counted 1 wake rise and 1 fall |
| `ready` | an MCU reset gave 1 falling edge and 1 rising edge 0.52 s later, no others |

The first run of `burst --count 40` reported `FAIL`: its check wanted the gap
count to equal the drops, and drops after the last block kept leave no gap.
The check now asks what `usblink.py stream` asks; the same run then passed.

**The gates were seen to fire:** the `blocks` check failed on 0.4.0, on the
real fault above. An attention pulse planted over SWD 4 s into a 10 s
`idle` run failed it with 1 event and 1 interrupt. A wrong ioctl number
planted in `handshake.py` failed its selftest by name, and the file was
restored byte for byte.

**Not shown:** what limits 42, 63 and 96; an I2C bus between the two
processors, whose net name appears on the schematic.

## 2026-12-18, Phase 4: the USB bulk link and CAN

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.3.0 to 0.3.3, built
as before with CANnectivity v1.5.0 added to `west.yml`;
`tools/mcuflash.py`, `tools/usblink.py`, `tools/canloop.py`,
`tools/pageproxy.py` and `board/udev/60-cov-mcu.rules` on the board.
`usblink.py` ran as `arduino` through group `plugdev` (`sg plugdev`), except
where deep idle was held off, which needs root; `canloop.py` ran as root,
since setting a CAN link's mode needs it. How it works:
[`docs/notes/mcu/usb_link.md`](notes/mcu/usb_link.md).

**Flashes:** four images through the signed path, each read back matching,
health-checked by `whoami` over the serial port and kept: 0.3.0 (the bulk
link and CAN), 0.3.1 (CAN and link counters on the status page; a fatal
error restarts the MCU and reports itself), 0.3.2 (CAN registered first),
0.3.3 (one transfer in flight). The Linux session was unbroken throughout.
0.3.3 is on the board: 72980 bytes, SHA-256 `39a0a24b…d500`.

**Enumeration:** high speed, `speed` 480, on every image. On 0.3.3:
interface 0 vendor class bound to `gs_usb`; 1 and 2 CDC-ACM bound to
`cdc_acm`; 3 vendor class, subclass 0xC0, protocol 0x01, endpoints 0x04 and
0x84, 512 bytes, no driver. The udev rule made the device node
`root:plugdev 0660`.

**CAN was not there on 0.3.0, and why.** `can0` to `can2` did not appear.
The kernel log:

```
gs_usb 3-1:1.3: Configuring for 3 interfaces
gs_usb 3-1:1.3: Couldn't get bit timing const for channel 0 (-EPIPE)
```

0.3.1's status page then read registration `0`, the transceiver and all
three controllers ready, each at 48000000 Hz, so the devices were not the
cause. The bit-timing request for channels 0 to 2 sent from user space
through usbfs, addressed to interface 3, was answered, 40 bytes each:
feature `0x00002503`, clock 48000000, phase segment 1 2 to 256, phase
segment 2 2 to 128, jump width up to 128, prescaler 1 to 512. Addressed to
interface 2 or 0, it was refused. 0.3.2 registers CAN first, as interface
0, and `can0` to `can2` appeared.

**CAN loopback, `sudo python3 canloop.py --count 200`,** each channel in
the controller's internal loopback at 500 kbit/s with a 2 Mbit/s data
phase, 100 classic and 100 FD frames per channel, both identifier kinds,
every FD length:

| Channel | Sent | Missing | Damaged | Extra |
|---|---|---|---|---|
| `can0` | 200 | 0 | 0 | 0 |
| `can1` | 200 | 0 | 0 | 0 |
| `can2` | 200 | 0 | 0 | 0 |

Run eight times in all on 0.3.2 and 0.3.3, with the same result each
time. This stops at the controllers' pins; see `vq-can-transceiver` in
`tools/linkgaps.py`.

**Every frame length, `usblink.py lengths`, 0.3.3:** `echo` with every
argument length 0 to 1014, so every request frame length from 8 to 1024
bytes and every reply frame length from 9 to 1024 that the format can
produce crossed the link, including 512 and 1024, which take a zero-length
packet. 1014 answered intact, 0 errors; the one argument length whose
reply cannot fit a frame, 1014, was refused with status 4 as specified.

**Latency, `usblink.py latency --iters 1000`, 0.3.3,** Phase 1's method:
round trip timed on Linux, once stock and once with `/dev/cpu_dma_latency`
held at 0. Times in microseconds; every echo came back intact:

| Size | min | median | p99 | calls/s | median, deep idle off | p99, deep idle off | Phase 1 Bridge median, stock / deep idle off |
|---|---|---|---|---|---|---|---|
| 1 B | 103.1 | 156.0 | 2284.3 | 1651 | 131.8 | 166.9 | 2757.6 / 1515.2 |
| 16 B | 104.8 | 140.5 | 1647.4 | 4586 | 159.6 | 196.6 | 3188.8 / 1736.4 |
| 64 B | 117.9 | 505.2 | 3859.9 | 1159 | 165.5 | 188.9 | 3258.6 / 2047.1 |
| 128 B | 321.2 | 2733.4 | 5170.1 | 364 | 171.2 | 229.2 | 3609.9 / 2536.9 |
| 192 B | 220.7 | 598.6 | 3587.5 | 1029 | 248.9 | 253.6 | 4782.6 / 3028.2 |
| 224 B | 345.8 | 2879.4 | 5162.7 | 351 | 248.7 | 275.2 | 4479.7 / 3376.2 |
| 512 B | 311.9 | 861.4 | 3210.2 | 990 | 373.6 | 414.8 | Bridge refuses above 232 |
| 1000 B | 494.7 | 1820.9 | 2499.8 | 554 | 498.9 | 796.2 | Bridge refuses above 232 |

Stock medians vary from run to run: an earlier stock run on 0.3.2 gave
132.6, 157.7, 163.0, 203.3, 248.5, 248.5, 914.9 and 1817.8 for the same
sizes. With deep idle held off they repeat to within a few microseconds,
and sit near multiples of 125 µs, the USB high-speed microframe: about 160
up to 128 bytes, 249 at 192 and 224, 374 at 512, 499 at 1000. That pattern
is observed; its cause was not traced.

**The first latency run measured Python, not USB.** Before the change,
latency grew about 3.3 µs a byte with deep idle held off (1000 bytes:
3438.9 µs median). `tools/linkframe.py` computed the frame check one bit at
a time in Python and parsed one byte per call. It now uses
`binascii.crc_hqx`, the same check computed in C, and parses a whole
transfer at once; `tools/test_linkframe.py` compares the two checks and
whole against byte-at-a-time parsing, and each was seen to fail with a
planted defect.

**Streams, 20000 chunks each, `usblink.py stream` and `sink`, 0.3.3.**
Megabytes (MB) per second of chunk data, timed on Linux:

| Direction | Chunk data | Stock | Deep idle off | Lost, late or damaged |
|---|---|---|---|---|
| MCU to Linux | 1011 B | 0.719 | 3.332 | 0 |
| MCU to Linux | 507 B | 0.386 | 2.839 | 0 |
| MCU to Linux | 64 B | 0.103 | 0.548 | 0 |
| Linux to MCU | 1011 B | 1.281 | 2.935 | 0 |
| Linux to MCU | 507 B | 0.701 | 2.712 | 0 |
| Linux to MCU | 64 B | 0.822 | 1.033 | 0 |

Phase 1's best was 0.94 MB/s, Bridge notifications from the MCU at 224
bytes; a burst of notifications from Linux stopped the MCU's Bridge. Here
the MCU counted all 20000 chunks from Linux at each size with 0 frame check
errors. `--no-wait`, where the MCU drops a chunk it has no room for: 2054
sent, 17946 dropped and numbered, 2054 received, 17934 gaps, 0 late; the
12 drops after the last chunk received leave no gap. The host reads one
transfer per system call in Python, which may be what bounds these rates;
that was not tested.

**Streams stopped on 0.3.0 to 0.3.2, with eight transfers in flight.** The
first 20000-chunk stream of 1011 bytes got no chunk and no reply. Read over
SWD with the MCU halted and resumed (`halt`, `mdw`, `resume`, each wrapped
in `capture`, since OpenOCD prints nothing from a script otherwise):

| Read | Value | Meaning |
|---|---|---|
| verb requests | 33018 | the stream request arrived |
| IN transfers completed | 33017 | every reply before it went out; none of its chunks did |
| `in_slots` | count 0 of 8, main thread waiting on it | eight chunks queued, none completed |
| sends that found no slot | 762 | the stream waiting one second per chunk |
| receive buffers queued | 0 | so every later write timed out |

It happened in two of eleven streams of 1011-byte chunks, which make
1024-byte frames and so take a zero-length packet, and in none of the
smaller ones. The mechanism read in Zephyr's driver is in
[`docs/notes/mcu/usb_link.md`](notes/mcu/usb_link.md), "One transfer in
flight". 0.3.3 keeps one transfer in flight and ends a waiting stream at its
first send that times out; then five rounds of `canloop.py` followed by a
20000-chunk stream of 1011 bytes passed, 100000 chunks, none lost, late or
damaged.

**Linux drivers.** With the dynamic ID, `gs_usb` probed the link interface
too and logged `Couldn't send data format (err=-32)` and
`probe of 3-1:1.3 failed with error -32`; the interface stayed free and
`usblink.py` claimed it.

**Corrections to this session's own notes.** An earlier OpenOCD attach was
first read as having reset the MCU; it had not, since the uptime it was
judged by counted from the flash. Its reads printed nothing because they
were not wrapped in `capture`. And `mcuflash.py resync` run under `sudo`
reads root's state directory, finds no image recorded and does nothing;
run as `arduino`, as the service does, it reset the stuck MCU once and it
answered.

**The status page on 0.3.3 after the gate:** frames refused for their check
field 0 on both transports; transfers in 221552, out 239094; failed sends
0; replies dropped 0; buffer pool empty 0; receive queue full 0. The 17946
sends that found no free slot are the `--no-wait` run's drops.

**Not shown:** a frame on a real CAN bus; which controller the schematic
routes to the transceiver; throughput with a host reader in C.

## 2026-12-18, the page verb: the MCU's page, served over HTTP

**Board:** Ventuno Q, the same session as the entry below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.2.0, built as
before; `tools/mcuflash.py`, `tools/mcuwhoami.py` and `tools/pageproxy.py`
on the board, run as `arduino`; for the refusals, a script asking the
device directly through `mcuwhoami.Port`. How it works:
[`docs/notes/mcu/page.md`](notes/mcu/page.md) and
[`docs/notes/shared/linkpage.md`](notes/shared/linkpage.md).

**Flash:** image 0.2.0, 57484 bytes, SHA-256 `804bd04a…377c`, over the
0.1.0 image. Rollback 65536 bytes from 0x08000000; read back matches;
`whoami` answered with the token after 0.6 s; KEPT, exit 0.

**Gate, on 0.2.0:** `mcuwhoami.py --count 20`, 20 of 20 parsed cleanly
with token `ventunoq-mcu-whoami`, reporting `fw 0.2.0`.

**Pages:** `pageproxy.py --count 20`, twice. Each fetch was required to be
a whole page, fully rendered, with a later uptime than the one before.

| Run | Result | Page | Time per fetch |
|---|---|---|---|
| 1 | 20 of 20; renders 1 to 20; 0 stale restarts | 1576 to 1577 bytes, 2 chunks | 5.5 to 9.9 ms for fetches 1 to 10, 16.6 to 29.5 ms for 11 to 20 |
| 2 | 20 of 20; renders 24 to 43; 0 stale restarts | 1577 to 1579 bytes | 6.2 to 9.3 ms for fetches 1 to 4, 18.0 to 30.0 ms for 5 to 20 |

The time is measured on Linux around one whole fetch, both chunks and the
50 ms pause between fetches excluded. **Not explained:** the step from
about 9 ms to about 29 ms. In run 1 it came with the page growing by one
byte; in run 2 it came between two fetches of the same size, so the size
is not the cause.

**Refusals,** asked of the device directly:

| Request | Answer |
|---|---|
| render 0, `index` | status 0: render 21, total 1577, offset 0, 1000 bytes |
| chunk at 1000 of render 21 | status 0: 577 bytes |
| render 0 again | status 0: render 22 |
| chunk at 1000 naming render 21 | status 5, "stale render; ask again with render 0" |
| chunk at 1000 naming render 22 | status 0: 577 bytes |
| offset 1578 | status 3, "offset past the end" |
| offset 1577, the total | status 0: no bytes |
| render 0 with offset 5 | status 3, "render 0 needs offset 0" |
| page `absent` | status 3, "no such page" |
| page `../x` | status 3, "bad page name" |
| verb 0x7E | status 1, "no such verb on this build" |

**HTTP,** `pageproxy.py` on 127.0.0.1:8080, asked with curl on the board:

| Request | Answer |
|---|---|
| `GET /` | 200, 1579 bytes, `text/html; charset=utf-8`, 11.9 ms |
| `GET /index` | 200, 1579 bytes, 7.3 ms |
| `GET /index?x=1` | 200, 1579 bytes |
| `GET /absent` | 404, "no such page: absent" |
| `GET /a/b` | 404, without asking the device |
| `HEAD /` | 200, `Cache-Control: no-store`, `X-Render: 47` |
| 10 `GET /` at once | all 200 |

The rendered page showed `fw` 0.2.0, the board and link text `whoami`
reports, uptime, 240 MHz, restart "reset pin", and the counters: 74
requests, 1 unknown verb, 74 frames, 0 check-field errors, 0 abandoned
frames, 22 renders, 1 stale request. No variable rendered as `(none)`.

**Not shown:** the server reached from another machine (`--bind`); the
image across a Linux reboot.

## 2026-12-18, the MCU's own image: whoami over USB

**Board:** Ventuno Q, the same session as the entry below (`boot_id`
`5e92d936…` throughout; no Linux restart). **Tools:** `mcu/` built with
west against the pinned workspace and Zephyr SDK 1.0.1 on the bench PC;
`tools/mcuimg.py sign --target app`; on the board, `tools/mcuflash.py`,
`tools/mcuwhoami.py`, `tools/linkframe.py` and the specification's
reference parser, run as `arduino`. How the image works is in
[`docs/notes/mcu/whoami.md`](notes/mcu/whoami.md); how it is flashed, in
[`docs/notes/mcu/flash.md`](notes/mcu/flash.md), "Own images".

**Images**, each `build/zephyr/zephyr.bin` in a signed `.covimg` for
`ventunoq-mcu-app` at 0x08000000:

| Image | Bytes | SHA-256 | Health |
|---|---|---|---|
| whoami 0.1.0, first build | 53332 | `89c6d1fe…5fb8` | `whoami:ventunoq-mcu-whoami` |
| whoami 0.1.0, first build with debug kept alive in sleep | 53332 | `ca9a48ac…5888` | the same |
| whoami 0.1.0, fixed | 53336 | `f5e0197a…d365` | the same |
| the fixed image, forced bad | 53336 | `f5e0197a…d365` | `whoami:not-this-token` |
| the fixed image past its vector table XORed with 0x5A, forced bad | 53336 | `e06deeb0…154c` | `whoami:ventunoq-mcu-whoami` |

**Line 95 of GPIO chip 2,** which the router unit drives high after
starting and low after stopping. With the four router units stopped, a
script polled `lsusb` every 0.5 s:

| Line 95 | Seen |
|---|---|
| left low after the router's stop (which also pulses the reset line) | no MCU USB device for 45 s |
| set high by hand, router still stopped | 1209:ca01 appeared 10.9 s later |
| set low again | 1209:ca01 still present 20 s later |

**The router must be held down by four units.** `systemctl stop
arduino-router` alone was cancelled: the unit is `Restart=always`,
`arduino-app-cli` wants it, and `arduino-router-serial.path` restarts the
serial proxy, which requires it. A runtime mask had no effect, because all
four unit files are in `/etc/systemd/system`. Stopping all four held.

**Refusal:** with the router running, `mcuflash.py flash` of the whoami
image exited 2, `router-running`, nothing written.

**First flash, and two faults found.** With the router units disabled:

1. The first build was written and read back (`9436b12c…`, the image
   padded to the 303104-byte rollback, matches). It enumerated as
   1209:0001, but no whoami reply came in 20 s.
2. The automatic revert then failed: OpenOCD reported `timeout waiting for
   algorithm` writing at 0x08000000. Its connect sequence was `reset` then
   `halt`, so the own image ran first and turned on the memory protection unit (MPU), and
   OpenOCD's flash routine runs from static random-access memory (SRAM). With `reset halt` instead,
   `mcuflash.py revert` wrote Arduino's bootloader back and read it back
   matching (`bf7fd478…`, equal to the first 303104 bytes of the
   2026-12-17 flash backup).
3. The debug build was flashed through the flasher, which again reverted
   by itself after 10 s with no reply. On a further flash, Linux attached
   over SWD without a reset 25 s into the health window and read:

   | Read | Value | Meaning |
   |---|---|---|
   | program counter | 0x0800ac78 | `arch_system_halt`, from `k_sys_fatal_error_handler` |
   | `r0` | 0x19 | Zephyr's `K_ERR_ARM_BUS_PRECISE_DATA_BUS` |
   | verb counters | requests 1, replies 1 | the request arrived and a reply was built |
   | transmit ring | 339 bytes written, 0 read | the reply never left |
   | exception frame | `r0` 0, stacked PC in `memcpy`, called from `ring_buf_get`, called from `mcu/src/main.c` line 149 | a copy to address 0 |

   Line 149 was `ring_buf_get(&tx_ring, NULL, sent)`. In this Zephyr that
   discards only with `CONFIG_RING_BUFFER`, which the build had dropped as
   deprecated. The fix passes the buffer that already holds those bytes.

**The gate,** fixed image, uptime in seconds:

| Step | Result | Uptime start to end |
|---|---|---|
| flash whoami 0.1.0 | rollback Arduino's bootloader, 303104 bytes; read back matches; whoami answered with the token after 0.6 s; KEPT, exit 0 | 3893.4 to 3930.3 |
| `mcuwhoami.py --count 20` | **20 of 20 parsed cleanly** by the reference parser with token `ventunoq-mcu-whoami`, 1.4 to 2.5 ms each | |
| flash, wrong token | rollback the whoami image, 57344 bytes; read back matches; 20 s of replies naming the wrong token; reverted, rollback read back matching and answering after 0.6 s; REVERTED, exit 1 | 3930.6 to 3965.6 |
| flash, scrambled | no USB device for 20 s; reverted the same way; REVERTED, exit 1 | 3965.8 to 4000.5 |
| `mcuwhoami.py --count 20` | 20 of 20 | |
| `mcuflash.py resync` | answered at once; 0 resets | |

The times are measured on Linux around a Python call, port I/O included.
The first report, as the board returned it:

```
schema     1.0005
speaks     1
appid      ventunoq-mcu-whoami fw 0.1.0
project    cloudless-open-ventuno
board      Arduino Ventuno Q, STM32H5F5 microcontroller
built      Dec 18 2026 05:21:34
uptime     0d 00:00:01
attest     none
link       USB CDC-ACM 1209:0001 to the Linux processor
core clock 240 MHz
restart    reset pin
```

**Not shown:** the own image across a Linux reboot; the health of Arduino's
bootloader after a revert to it, which goes through the router and was
checked only by read-back; the `page` verb.

## 2026-12-18, signed MCU flash from Linux: keep, revert, resync, BOOT0

**Board:** Ventuno Q, MCU bootloader as shipped. **Tools:**
`tools/mcuflash.py` with `tools/mcuimg.py`, `tools/bridgebench.py` and
`keys/mcu-sketch-p256.pub.pem`, copied to the board and run there as
`arduino`; images signed on the bench PC with this project's key. How it
works is in [`docs/notes/mcu/flash.md`](notes/mcu/flash.md).

**Images**, each the `.elf-zsk.bin` the core builds, in a signed
`.covimg`:

| Image | Bytes | SHA-256 | Health method |
|---|---|---|---|
| `bench/bridge_echo` | 86436 | `8a61dd52…a525` | `cov_bench_echo` |
| factory sketch, from the 2026-12-17 backup, forced bad | 86856 | `eecd5a71…ad07` | `cov_bench_echo`, which it does not provide |
| echo sketch header with a scrambled body, forced bad | 86436 | `65dc69cf…b17c` | `cov_bench_echo` |
| factory sketch, stock restore | 86856 | `eecd5a71…ad07` | none |

**Refusals,** `mcuflash.py flash`, every one exit 2 with nothing written:

| Given | Refused as |
|---|---|
| the echo image with one bit flipped | `bad-signature` |
| the echo image signed with a throwaway key | `bad-signature` |
| a good image, with the UNO Q's bootloader named as the one to require | `bootloader-differs`, after reading the chip |

**Flashes,** in this order (uptime in seconds, from `/proc/uptime`; the
`boot_id` was the same at the start and end of every run):

| Image | Rollback saved | Read back | Health | Result | Uptime start to end |
|---|---|---|---|---|---|
| echo | factory sketch, `eecd5a71…` | matches | echoed after 1.0 s | KEPT, exit 0, 13.7 s | 25962.0 to 25975.5 |
| factory, forced bad | echo | matches | `method cov_bench_echo not available` for 20 s | REVERTED, exit 1; echo read back, echoed after 1.0 s | 25983.5 to 26024.5 |
| scrambled, forced bad | echo | matches | the same, 20 s | REVERTED, exit 1; echo read back, echoed after 1.0 s | 26024.8 to 26066.1 |
| factory, stock restore | echo | matches | none named; read-back is the gate | KEPT, exit 0 | 26195.4 to 26207.7 |

After the stock restore, `tools/mcuread.py` read the whole flash: the
bank's SHA-256 was `e57e9acf…7eda4b`, the same as the 2026-12-17 backup.

**Resync,** `mcuflash.py --health-timeout 5 resync`, with the echo
sketch on the chip:

| State | What it did |
|---|---|
| answering | echoed at once; no reset; exit 0 |
| silenced by 5 notifications of 224 bytes (the stall in the Bridge entry below) | no echo in 5 s; one reset; echoed after 1.0 s; exit 0 |
| `current.json` pointed at a method nothing provides | no echo, three resets, no echo after each; `STILL SILENT`, exit 1 |

**BOOT0,** `mcuflash.py boot0`: line 47 of GPIO chip 2 set, the reset
line pulsed, the USB device read with `lsusb` 3 s later:

| Line 47 | The MCU presented |
|---|---|
| 0 | `1209:ca01` Generic Arduino |
| 1 | `0483:df11` STMicroelectronics STM Device in DFU Mode |
| 0 | `1209:ca01` Generic Arduino |

So line 47 is the MCU's BOOT0: high, the part starts ST's bootloader
from system memory, which presents a USB device firmware upgrade (DFU)
device. Attaching over SWD without a reset did not read the program
counter in any of the three states.

**The resync unit across a reboot.** `board/systemd/cov-mcu-resync.service`
installed and enabled; the echo sketch flashed and kept; the MCU silenced
with the same 5-notification burst; then, after `sync`, a forced reboot
(`systemctl reboot --force --force`), which skips stopping services. That
matters: the stock router unit resets the MCU when it is stopped, so after
a clean reboot the MCU comes back answering whatever this unit does. A
forced reboot is the case of a crash or power cut. From that boot's
journal (seconds since boot):

| Time | Event |
|---|---|
| 19.5 | the unit starts, after `arduino-router` |
| 39.7 | check 0: `method cov_bench_echo not available` for 20 s; reset 1 of 3 |
| 40.6 | the router reopens `/dev/ttyACM0` |
| 40.8 | check 1: echoed after 1.0 s; in step after 1 reset |
| 40.9 | the unit exits, status 0 |

The `boot_id` changed across the reboot, as it must. The root file
system's journal was replayed at mount (`recovery complete`), with no
errors logged. The stock factory sketch was then written back the same way
and kept, and the unit left enabled: with no health method recorded for
the stock sketch, it does nothing at boot.

**Not shown:** writing over the bootloader, which no tool here does.

## 2026-12-18, stock Bridge calls to the MCU, both directions

**Board:** Ventuno Q, `arduino-router` 0.9.0, MCU bootloader as shipped.
**MCU side:** `bench/bridge_echo` in place of the factory sketch, built with
the board's own core and Bridge libraries (`Arduino_RouterBridge` 0.4.3)
and written to the sketch region only; image SHA-256 `8a61dd52…a525`. How,
and how the factory sketch was put back, is in
[`docs/notes/bench/bridge.md`](notes/bench/bridge.md).

**Commands,** run on the board:

```
python3 tools/bridgebench.py --method cov_bench_echo --sizes 1,16,64,128,192,224 --iters 1000 --notifies 0
python3 tools/bridgebench.py --mcu-calls --sizes 1,16,64,128,192,224 --iters 500 --notifies 0
python3 tools/bridgebench.py --method cov_bench_echo --sink cov_bench_sink --count cov_bench_count --sizes S --iters 1 --notifies N
python3 tools/bridgebench.py --mcu-calls --sizes S --iters 1 --notifies N
```

each call set once on the stock image and once with deep idle held off
(`/dev/cpu_dma_latency` held at 0, as in the latency entry below). A call
from Linux is timed by Linux; a call from the MCU is timed by the MCU's own
microsecond clock and read back afterwards.

**Linux calls the MCU** (times in microseconds; every echo came back
intact):

| Size | min | median | p99 | calls/s | median, deep idle off | calls/s, deep idle off |
|---|---|---|---|---|---|---|
| 1 B | 1093.3 | 2757.6 | 4334.5 | 355 | 1515.2 | 645 |
| 16 B | 1241.2 | 3188.8 | 4840.4 | 310 | 1736.4 | 577 |
| 64 B | 1661.8 | 3258.6 | 5021.5 | 293 | 2047.1 | 476 |
| 128 B | 2225.6 | 3609.9 | 5647.3 | 268 | 2536.9 | 384 |
| 192 B | 2687.9 | 4782.6 | 6431.8 | 217 | 3028.2 | 309 |
| 224 B | 2835.9 | 4479.7 | 6576.7 | 209 | 3376.2 | 279 |

**The MCU calls Linux** (500 calls per size, no errors):

| Size | min | median | p99 | median, deep idle off |
|---|---|---|---|---|
| 1 B | 1273 | 2400 | 4599 | 1297 |
| 16 B | 1198 | 2500 | 4694 | 1397 |
| 64 B | 1515 | 3493 | 4836 | 1788 |
| 128 B | 1891 | 3293 | 4435 | 2205 |
| 192 B | 3664 | 4789 | 5960 | 2613 |
| 224 B | 2773 | 4984 | 6263 | 2814 |

**The largest payload is 232 bytes.** A 232-byte echo was answered; at 234
bytes the router refused the call with `message size exceeds the limit`
and logged `Request exceeded buffer limit`. The Bridge library tells the
router its buffer size, 256 bytes, when it starts.

**MCU to Linux notifications:** 1000 in a burst, every one received:
16-byte payloads in 100.8 ms of sending on the MCU, 224-byte payloads in
237.7 ms, which is 0.94 megabytes (MB) per second of payload.

**Linux to MCU notifications stop the MCU's Bridge.** A burst of
notifications sent back to back, followed by a call, either arrived whole
or left the MCU answering nothing at all, calls included, until it was
reset. Restarting `arduino-router` resets it, and it answered again.

| Payload | largest burst that arrived whole | smallest burst that stopped it |
|---|---|---|
| 1 B | 100 | 300 |
| 16 B | 50 | 60 |
| 64 B | 10 | 15 |
| 128 B | 6 | 8 |
| 224 B | 3 | 5 |

The bytes in the burst do not predict it: 1776 bytes of 128-byte
notifications stopped it while 2100 bytes of 1-byte ones did not. The
cause was not established.

**Afterwards** the factory sketch was written back and the whole MCU flash
read again: the bank's SHA-256 was `e57e9acf…7eda4b`, the same as the
2026-12-17 backup.

**Not shown:** payloads above 232 bytes, which the stock router refuses;
sustained Linux-to-MCU notification throughput, which the stall above
prevents measuring.

## 2026-12-18, the compute DSP runs unsigned user code

**Board:** Ventuno Q, kernel 6.8.0-1078-qcom, `qcom-fastrpc1`
1.0.15+repack2. **Built on:** the PC, in Windows Subsystem for Linux (WSL):
the module with Ubuntu clang 21.1.8 for Hexagon v75, the probe with
aarch64-linux-gnu-gcc 11.4.0.

**Command:**

```
python tools/dspcheck.py --wsl Ubuntu-22.04 --hexagon-wsl Ubuntu
```

**Result:** run as `arduino` (uid 1000, in group `fastrpc`), no root.

```
libcovdsp_skel.so sha256 437ee0eb4cd78f3feef1c4fb238980f26c482a5921df72e9c053deeaec6e7adf

mode default
open rc=0x80000406
result REFUSED
log: Successfully opened /usr/lib/dsp/cdsp/fastrpc_shell_3, domain 3
log: Created user PD on domain 3, ... Unsigned:N, Signed:Y, ...
log: ... dynamic loading failed for file:///libcovdsp_skel.so?... (dlerror signature verify start failed for libcovdsp_skel.so)

mode unsigned
session_control unsigned rc=0x0
open rc=0x0
invoke rc=0x0 sum=0x616a5909 expect=0x616a5909 mix=0xdd0e4eab expect=0xdd0e4eab magic=0x434f5644 dsp_cycles=12604
close rc=0x0
result PASS
log: remote_session_control Unsigned PD enable 1 request for domain 3
log: Successfully opened /usr/lib/dsp/cdsp/fastrpc_shell_unsigned_3, domain 3
log: Created user PD on domain 3, ... Unsigned:Y, Signed:N, ...

answer YES: unsigned user code runs on the compute DSP
```

**What it shows:** the Phase 1 DSP answer is **yes**. A module built with
upstream clang, never signed, loads in an unsigned DSP process opened by the
login user and returns the right sum and checksum. The same module is
refused with a signature error when the unsigned request is left out, so
the check tells the two apart. The stock image ships the unsigned process
image (`fastrpc_shell_unsigned_3` in `/usr/lib/dsp/cdsp`), and the DSP
firmware is `qcom/qcs8300/cdsp0.mbn`. The reasoning, and the link layout the
DSP loader required, are in
[`docs/notes/bench/dsp.md`](notes/bench/dsp.md).

**Not shown:** Hexagon vector extensions (HVX), the matrix unit, or speed.
The call times printed (139 to 345 microseconds mean for a 16 KiB call
across three runs) vary too much to be a baseline.

## 2026-12-18, Bridge link survey and the call latency spread

**Board:** Ventuno Q. **Command:** read-only shell commands over adb
(`systemctl cat`, `/proc/<pid>/fd`, `stty -a`, `/sys/bus/usb/devices`,
`lsusb -v -t`, `dmesg`), then `tools/bridgebench.py` run on the board under
six conditions, 500 calls and 200 notifications per size.

**The link:**

- `arduino-router` opens `/dev/ttyACM0` (and its socket
  `/var/run/arduino-router.sock`). It is started by a generated drop-in with
  `--serial-port /dev/ttyACM0 --serial-baudrate 115200`, and the drop-in
  also drives general-purpose input/output (GPIO) chip 2: line 47 low
  before start, line 95 high after
  start, and on stop line 95 low then line 78 low and high again.
- `/dev/ttyACM0` is the MCU as a USB device on the board's own bus 3:
  `1209:ca01`, "Arduino Generic board", **480 Mbit/s (high speed)**, USB
  2.00, `bcdDevice` 4.04. Three interfaces: a vendor-class interface bound
  to `gs_usb` (Controller Area Network, CAN) with bulk endpoints 0x01, 0x02
  and 0x81; the USB communications device class, abstract control model
  (CDC-ACM) control interface with interrupt endpoint 0x82; and its data
  interface with bulk endpoints 0x03 and 0x83, 512 bytes each.
- The 115200 baud setting is carried to a CDC-ACM port, which has no baud
  rate on the wire; the link runs at the USB bulk rate.
- `arduino-router-serial` is `socat` between the USB gadget port
  `/dev/ttyGS0` (9600 baud) and Transmission Control Protocol (TCP) port
  7500 on the board.

**How the stock image flashes the MCU** (read, not run):

- `arduino-burn-bootloader-ventunoq.service` runs once, at first boot, until
  `/var/lib/arduino-ventunoq-config/bootloader_burned.flag` exists:
  `arduino-cli burn-bootloader -b arduino:zephyr:ventunoq -P jlink`.
- The board's Arduino core (`0.56.3-0.head.monza-1.0.1.62+fcf3e1ab`) uploads
  with `remoteocd`, which runs `/opt/openocd/bin/openocd` with
  `/opt/openocd/openocd_gpiod.cfg` (Serial Wire Debug, SWD, bit-banged on
  GPIO chip 2: clock 71, data 70, reset 78) and the variant's
  `flash_sketch.cfg`. That script rewrites the bootloader only when
  `flash verify_image` finds it different, writes the sketch at
  **0x8100000**, resets, and writes 0xCAFFEEEE to 0x40036400.
- `boards.txt` says `upload.address=0x80F0000`, but only the non-default
  upload tools (OpenOCD direct, dfu-util, bossac) read it. The default tool
  writes 0x8100000, which is where the read-back of 2026-12-17 found the
  sketch.
- The board carries no MCU compiler (`arm-zephyr-eabi` is not installed),
  so sketches are built elsewhere.

**The call latency spread**, 16-byte call median and 99th percentile in
microseconds, from the same run:

| Condition | 16 B median | 16 B p99 | 4 KiB median | 64 KiB median |
|---|---|---|---|---|
| A: stock | 1570.9 | 2558.1 | 2428.5 | 4347.0 |
| B: both processes on cores 2-3 | 937.0 | 1592.2 | 973.5 | 2453.9 |
| C: both on cores 4-7 | 2442.0 | 3565.5 | 2630.2 | 4726.1 |
| D: deep idle held off | 351.2 | 472.4 | 441.6 | 2469.9 |
| E: deep idle held off, cores 2-3 | 701.4 | 868.6 | 809.8 | 1621.9 |
| F: stock again | 910.9 | 2445.4 | 1533.2 | 3204.4 |

Deep idle was held off by holding `/dev/cpu_dma_latency` open with a value
of 0 for the length of runs D and E; it ends when the file closes, so
nothing outlived the script. The cores' idle states, from `cpuidle`: wait
for interrupt (WFI, 1 microsecond exit), then `cpu-sleep` states with exit
latencies of 1250 to 1763 microseconds.

**What it shows:** the spread between fastest and median calls on the stock
image is the cost of the cores waking from deep idle between messages of a
call. Holding deep idle off cuts the 16-byte median by a factor of 2.6 to 4.5
and the 99th percentile from about 2.5 ms to 0.47 ms. The stock numbers in
the 2026-12-17 entry are what the stock image does, and they are kept as the
baseline, with this as their explanation. Run E being slower than D was not
investigated.

The journal during these runs carried a graphical program on the board
restarting in a loop (`Error 71 (Protocol error) dispatching to Wayland
display`); its effect on these numbers, if any, was not measured.

## 2026-12-17, Bridge loopback on the stock router

**Board:** Ventuno Q, `arduino-router` 0.9.0. **Command,** run on the board
as `arduino`:

```
python3 tools/bridgebench.py --iters 1000 --notifies 1000
```

It registers its own methods with the router and calls them through it, so
every call crosses the router twice and never reaches the MCU. The provider
runs as a separate process.

**Result** (times in microseconds; notification throughput in megabytes,
MB, per second, payload only):

| Size | call min | call median | call p99 | calls/s | notify MB/s |
|---|---|---|---|---|---|
| 1 B | 706.9 | 1360.2 | 2562.1 | 666 | 0.013 |
| 16 B | 257.4 | 857.0 | 1610.0 | 1111 | 0.223 |
| 256 B | 785.3 | 1921.3 | 2860.2 | 557 | 4.285 |
| 1 KiB | 262.6 | 961.7 | 1630.3 | 1142 | 16.329 |
| 4 KiB | 485.9 | 2238.5 | 3151.7 | 471 | 31.583 |
| 16 KiB | 454.0 | 2062.7 | 3591.2 | 487 | 73.645 |
| 64 KiB | 977.9 | 4630.5 | 6477.1 | 226 | 126.685 |

All 1000 notifications arrived at every size.

**What it shows:** the router's own cost, Linux to Linux: about 0.9 to 4.6 ms
per call at the median and up to 127 MB/s of one-way notifications. Why
the median sits far above the minimum is in the 2026-12-18 entry.

**Not shown:** anything over the USB link to the MCU; that is the
2026-12-18 entry on Bridge calls to the MCU.

## 2026-12-17, CPU reference kernels on each core

**Board:** Ventuno Q, kernel 6.8.0-1078-qcom. **Built on:** the PC, WSL
Ubuntu 22.04, aarch64-linux-gnu-gcc 11.4.0, one static binary,
`-std=c11 -Wall -Wextra -Werror -static -O2`.

**Command:**

```
python tools/kernelbench.py --wsl Ubuntu-22.04 --out <report file>
```

**Cores**, as the run recorded them:

```
core 0-1 part=0xd4b (Cortex-A78C) max_khz=2112000 governor=schedutil
core 2-3 part=0xd4b (Cortex-A78C) max_khz=2361600 governor=ondemand
core 4-7 part=0xd05 (Cortex-A55)  max_khz=1958400 governor=schedutil
```

**Result:** the selftest passed on every core before timing. Median
throughput in millions of samples per second; the cores within each group
agreed to within 2%.

| Kernel | cores 0-1 | cores 2-3 | cores 4-7 |
|---|---|---|---|
| 64-tap finite impulse response (FIR) filter | 18.6 | 20.8 | 3.30 |
| decimate-by-16 (input samples) | 298 | 334 | 53.8 |
| 4096-point fast Fourier transform (FFT) | 41.3 | 46.2 | 7.38 |
| 24-bit to 32-bit float | 925 | 1030 | 130 |

**What it shows:** the CPU numbers every Phase 8 engine is compared against,
for this compiler and these flags, with the stock governors. The kernels
are written for correctness, not speed
([`docs/notes/shared/dspref.md`](notes/shared/dspref.md)), so these are a
floor for the CPU, not its best.

**Not shown:** any other board; the project covers the Ventuno Q only.

## 2026-12-17, MCU flash read back over SWD

**Board:** Ventuno Q. **Command:**

```
python tools/mcuread.py --out <backup folder>/mcu
```

It runs the board's own `/opt/openocd/bin/openocd` with the board's own
`/opt/openocd/openocd_gpiod.cfg` as `arduino`, halts the MCU, reads every
flash bank with `flash read_bank`, and resets it. Nothing was written to the
MCU. Run twice, with identical results.

**Result:**

```
device idcode = 0x1001647a (STM32HE5/H5F5X - Rev Z : 0x1001)
TZEN = 0xC3 : TrustZone disabled by option bytes
Product State = 0xED : 'Open'
flash size = 4096kbytes
bank0.bin  e57e9acf245cb26edd94f4d443439f51425836c422569e1a4cd38f908c7eda4b
```

OpenOCD lists two banks, at 0x08000000 and at the secure alias
0x0C000000; both read back the same 4 MiB, with the same hash.

- 0x08000000 to 0x0804A000 holds the bootloader. It matches the core's
  shipped `zephyr-arduino_ventuno_q_stm32h5f5xx.bin` except two 4-byte
  words, at 0x080247F4 and 0x08025CD4, which are 0x00000000 on the chip and
  0xFFFFFFFF in the file. Both lie in alignment gaps between sections of the
  matching `.elf`. That they come from writing the `.elf`, not the `.bin`, is
  likely and was not verified.
- 0x08100000 to 0x08116000 holds the sketch, an 86,856-byte loadable module
  built with core `0.55.3-0.head.monza-1.0.1.62+fcf3e1ab`. Its strings
  name light-emitting diodes (LEDs) and test steps (`FINGER`,
  `STOP_FINGER`, `EndOfTest`), so it is likely a factory test.
- Everything else, 90.8% of the flash, reads 0xFF.
- The MCU came back up after each read: its USB device enumerated again and
  the router reopened `/dev/ttyACM0`.

**What it shows:** the MCU is not read-protected, the stock image can read
and write it from Linux over SWD without a probe, and its whole stock
content is now backed up. The images are kept off the repository.

## 2026-12-17, stock storage backup

**Board:** Ventuno Q, embedded MultiMediaCard (eMMC) of 63,652,757,504
bytes with 71 partitions. **Command:**

```
python tools/boardbackup.py --out <backup folder>
```

It stops `arduino-app-cli`, `arduino-router-serial` and `arduino-router`,
syncs, and streams each device through `dd`, `sha256sum` and `zstd` on the
board, over adb, into this PC, where the stream is hashed while it arrives
and hashed again by reading the saved file back.

**Result:** 21:40 to 22:10 PC time.

| Device | Bytes | Compressed | SHA-256 (board = stream = read-back) |
|---|---|---|---|
| `mmcblk0boot0` | 33,030,144 | 1,450 | `c6b2fc3b…dc1fb` |
| `mmcblk0boot1` | 33,030,144 | 1,450 | `81c6dc06…f1de8` |
| `mmcblk0` | 63,652,757,504 | 7,838,727,329 | `bd69c76b…7895e` |

The whole device took 1737 seconds. The partition table (`sgdisk -p`,
`sfdisk -d`) and package versions were saved beside the images.

**What it shows:** a full, verified copy of the stock storage exists before
anything on the board was changed. The three hashes agreeing show the file
on the PC holds exactly the bytes the board read.

**Not shown:** that the image is consistent as a filesystem. The router and
its serial proxy restarted on their own within a second of being stopped,
so only `arduino-app-cli` stayed stopped, and the image was taken from a
running system: as consistent as after a power cut. It has not been restored
to a board.

## 2026-12-11, Phase 0 gate in continuous integration

**Board:** none. **Where:** GitHub Actions, run 48740883744, commit
`2a04928`, Ubuntu 24.04, gcc 13.3.0.

**Result:** all three jobs succeeded.

```
host selftests, Python 3.13: success     12 run, 0 failed
host selftests, Python 3.14: success     12 run, 0 failed
                                         buildpins: every pin agrees with QUICKSTART.md
                                         ledger: 23 row(s), 11 with an unverified cell, 0 problem(s)
Zephyr workspace resolves to the pinned revisions: success
  ok    west list zephyr: zephyr 41d10b59730406bbab4ca9f1fbbe9e96aafb4966
  ok    west list hal_stm32: hal_stm32 c9550199186236d610092f4005f8c9bae2a6bfcf
  ok    west list cmsis: cmsis 512cc7e895e8491696b61f7ba8066b4a182569b8
```

**What it shows:** the 2026-12-10 host results below reproduce on a second
compiler and operating system, and the Zephyr workspace resolves to the
revisions `QUICKSTART.md` names. With `LEDGER.md` seeded, this passes the
Phase 0 gate.

## 2026-12-10, host selftests

**Board:** none. **Machine:** Windows 11, Python 3.14.6, gcc 16.2.0 (MSYS2
UCRT64, via `CC`).

**Command:**

```
python tools/selftests.py
python tools/buildpins.py
python tools/ledgercheck.py
python tools/whoami_vendor_check.py --upstream <whoami-spec checkout at 240a6d6>
```

**Result:**

```
pass  acrocheck.py --selftest
pass  aphorismcheck.py --selftest
pass  buildpins.py --selftest
pass  commentcheck.py --selftest
pass  ledgercheck.py --selftest
pass  linkgaps.py --selftest
pass  test_acq.py
pass  test_linkframe.py
pass  test_shared_c.py
pass  whoami_vendor_check.py --selftest
pass  whoami_vendor_check.py
pass  ledgercheck.py
linkgaps: 7 claim(s) NOT EXERCISED: vq-usb-high-speed, vq-bridge-node,
  vq-mcu-flash-path, vq-pg9-pg14-spi, uq-spi3-clock-ceiling, uq-spidev,
  whoami-tokens
12 run, 0 failed

buildpins: every pin agrees with QUICKSTART.md
ledger: 23 row(s), 11 with an unverified cell, 0 problem(s)
whoami-vendor: ok, 46 file(s) match commit 240a6d6a391872c014f8258f4ed1c5d4e2634877
  and the upstream checkout
```

`test_shared_c.py` on its own:

```
pass  shared selftests
pass  C vectors match tests/linkframe/
pass  whoami corpus, C
pass  whoami emitter, C
pass  whoami corpus, Python
0 of 5 failed
```

**What it shows:**

- The five shared libraries' selftests pass when built for the host with
  `-std=c11 -Wall -Wextra -Werror`.
- The frame and block encodings the host build emits are byte-identical to
  `tests/linkframe/vectors.txt` and `blocks.txt`. Those two files were
  copied from the source repository, where they were captured from a Zephyr
  build of the same C on an emulated Cortex-M3. So moving the section tags
  into `shared/linkframe_port.h` changed no byte on the wire.
- The Python mirrors (`tools/linkframe.py`, `tools/acq.py`) agree with those
  vectors.
- The vendored whoami parser and emitter pass the specification's corpus in
  C and in Python, and every vendored file matches the pinned commit.

**The gates were seen to fire** before this run was taken as a pass:

- A planted wrong expectation in `shared/whoami_app_selftest.c` made
  `test_shared_c.py` print `RESULT fail` and exit 1, naming the case; the
  file was restored byte for byte. The first time, the failing case printed
  as `(not recorded)`, because C left the argument order to the compiler;
  `tests/host/main.c` now runs each selftest before reading its pointer.
- `CC` set to a compiler that does not exist: `test_shared_c.py` exits 1
  with "Nothing was compiled, so nothing was proved".
- The bench's line-ending normalizer rewrote the vendored `crlf.report`
  fixture to LF, and `whoami_vendor_check.py` failed on the drifted hash.
  The cause was outside this repository and was fixed there; the fixture was
  restored from upstream with its 8 carriage returns.

**Not shown:** anything on either board. Continuous integration (CI) is the
2026-12-11 entry above.

# Status

One claim per row. Each row points at the dated entry in
[`docs/MEASURED.md`](docs/MEASURED.md) that proves it; a claim with no entry
does not get a row. Claims believed but not yet exercised are printed by
`tools/linkgaps.py` on every selftest run, not listed here.

## Phase 0: repository (no board)

| Claim | Board | Evidence |
|---|---|---|
| The shared C libraries' selftests pass on the host compiler, with warnings as errors | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The vendored whoami reference matches its pinned upstream commit byte for byte | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The vendored whoami parser and emitter pass the specification's conformance corpus, in C and in Python | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| Every `LEDGER.md` row has a license, a tier and a date | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The versions `QUICKSTART.md` names agree with `west.yml` and the continuous integration (CI) workflow | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The above reproduces in CI on Ubuntu, and the Zephyr workspace resolves to the pinned revisions | none | [2026-12-11, Phase 0 gate](docs/MEASURED.md#2026-12-11-phase-0-gate-in-continuous-integration) |

**Phase 0 gate: passed 2026-12-11.** CI runs the selftests and
`buildpins.py` and both pass, and `LEDGER.md` is seeded.

## Phase 1: baseline the stock stack

| Claim | Board | Evidence |
|---|---|---|
| The whole stock storage is backed up, and the copy matches what the board read, by three SHA-256 hashes per device | Ventuno Q | [2026-12-17, stock storage backup](docs/MEASURED.md#2026-12-17-stock-storage-backup) |
| The microcontroller unit's (MCU's) whole stock flash is backed up, read over Serial Wire Debug (SWD) by the board's own OpenOCD; the part is not read-protected | Ventuno Q | [2026-12-17, MCU flash read back over SWD](docs/MEASURED.md#2026-12-17-mcu-flash-read-back-over-swd) |
| The four reference kernels have per-core central processing unit (CPU) numbers on the stock image | Ventuno Q | [2026-12-17, CPU reference kernels on each core](docs/MEASURED.md#2026-12-17-cpu-reference-kernels-on-each-core) |
| Stock Bridge, through the router and back, takes 0.9 to 4.6 ms per call at the median and carries up to 127 megabytes (MB) per second of notifications | Ventuno Q | [2026-12-17, Bridge loopback on the stock router](docs/MEASURED.md#2026-12-17-bridge-loopback-on-the-stock-router) |
| Stock Bridge calls to the MCU take 2.8 to 4.8 ms at the median from Linux and 2.4 to 5.0 ms from the MCU, for payloads of 1 to 224 bytes; the router refuses payloads above 232 bytes | Ventuno Q | [2026-12-18, stock Bridge calls to the MCU, both directions](docs/MEASURED.md#2026-12-18-stock-bridge-calls-to-the-mcu-both-directions) |
| A burst of notifications from Linux stops the MCU's stock Bridge until the MCU is reset: 5 of 224 bytes, or 300 of 1 byte; bursts from the MCU of 1000 all arrive | Ventuno Q | [2026-12-18, stock Bridge calls to the MCU, both directions](docs/MEASURED.md#2026-12-18-stock-bridge-calls-to-the-mcu-both-directions) |
| After the Bridge runs, the MCU flash reads back identical to the stock backup | Ventuno Q | [2026-12-18, stock Bridge calls to the MCU, both directions](docs/MEASURED.md#2026-12-18-stock-bridge-calls-to-the-mcu-both-directions) |
| The call latency spread on the stock image is deep-idle wake-up | Ventuno Q | [2026-12-18, Bridge link survey and the call latency spread](docs/MEASURED.md#2026-12-18-bridge-link-survey-and-the-call-latency-spread) |
| The MCU is a Universal Serial Bus (USB) high-speed device, and the router talks to it over its USB communications device class, abstract control model (CDC-ACM) port, `/dev/ttyACM0` | Ventuno Q | [2026-12-18, Bridge link survey and the call latency spread](docs/MEASURED.md#2026-12-18-bridge-link-survey-and-the-call-latency-spread) |
| The stock image flashes the MCU from Linux over SWD, sketch at 0x8100000 | Ventuno Q | [2026-12-18, Bridge link survey and the call latency spread](docs/MEASURED.md#2026-12-18-bridge-link-survey-and-the-call-latency-spread) |
| Unsigned user code, built with upstream clang, runs on the compute digital signal processor (DSP) | Ventuno Q | [2026-12-18, the compute DSP runs unsigned user code](docs/MEASURED.md#2026-12-18-the-compute-dsp-runs-unsigned-user-code) |

**Phase 1 gate: passed 2026-12-18.** The stock numbers, the DSP answer and
the CPU kernel numbers are all in `MEASURED.md` with method and command.
Payloads to and from the MCU stop at 232 bytes, where the stock router
refuses them, so that is the top of the Bridge baseline, not 64 KiB.

## Phase 2: Linux owns the MCU flash over SWD

| Claim | Board | Evidence |
|---|---|---|
| Linux writes the MCU only from an image signed with this project's ECDSA P-256 key; a tampered image, another key's image and a bootloader that differs are each refused with nothing written | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| A good image is written, read back independently and health-gated, and kept | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| A signed image that fails its health gate reverts by itself to the image before it, which then answers | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| Linux is not restarted by any of it: the same `boot_id` before and after every run | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| The stock factory sketch is restored from backup, and the whole MCU flash reads back identical to it | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| After a forced Linux reboot with the MCU silent, the resync unit finds it silent, resets it once, and it answers | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| The resync check answers without a reset when the MCU answers, resets once when it is silent, and stops after three | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |
| Line 47 of GPIO chip 2 is the MCU's BOOT0 | Ventuno Q | [2026-12-18, signed MCU flash from Linux](docs/MEASURED.md#2026-12-18-signed-mcu-flash-from-linux-keep-revert-resync-boot0) |

**Phase 2 gate: passed 2026-12-18.** Flash, gate and confirm, two
forced-bad images reverted by themselves, Linux uptime unbroken
throughout, and the stock firmware restored from backup and read back
identical. The boot-time resync unit is installed on the board and brought
a silent MCU back after a forced reboot.

## Phase 3: this project's own MCU firmware

| Claim | Board | Evidence |
|---|---|---|
| This project's own Zephyr image, on its own board definition, runs on the Ventuno Q's MCU in place of Arduino's bootloader | Ventuno Q | [2026-12-18, the MCU's own image](docs/MEASURED.md#2026-12-18-the-mcus-own-image-whoami-over-usb) |
| `whoami` answers 20 of 20 from Linux, each parsed cleanly by the specification's reference parser with the registered token `ventunoq-mcu-whoami` | Ventuno Q | [2026-12-18, the MCU's own image](docs/MEASURED.md#2026-12-18-the-mcus-own-image-whoami-over-usb) |
| The flasher's health gate passes on it, through `whoami` | Ventuno Q | [2026-12-18, the MCU's own image](docs/MEASURED.md#2026-12-18-the-mcus-own-image-whoami-over-usb) |
| A signed own image that fails its health gate reverts by itself to the own image before it, which then answers | Ventuno Q | [2026-12-18, the MCU's own image](docs/MEASURED.md#2026-12-18-the-mcus-own-image-whoami-over-usb) |
| An own image that fails reverts by itself to Arduino's bootloader, read back identical to the flash backup | Ventuno Q | [2026-12-18, the MCU's own image](docs/MEASURED.md#2026-12-18-the-mcus-own-image-whoami-over-usb) |
| Linux can attach to the running own image over SWD without resetting it, and read its state | Ventuno Q | [2026-12-18, the MCU's own image](docs/MEASURED.md#2026-12-18-the-mcus-own-image-whoami-over-usb) |
| The MCU renders a server-side-include template with its own live values; Linux reads it in chunks, 20 of 20 whole and fully rendered, each a new render with a later uptime | Ventuno Q | [2026-12-18, the page verb](docs/MEASURED.md#2026-12-18-the-page-verb-the-mcus-page-served-over-http) |
| A chunk naming an older render is refused, and every other `page` refusal answers as specified | Ventuno Q | [2026-12-18, the page verb](docs/MEASURED.md#2026-12-18-the-page-verb-the-mcus-page-served-over-http) |
| Linux serves the page over HTTP: 200 for a page, 404 for none, 10 concurrent requests all 200 | Ventuno Q | [2026-12-18, the page verb](docs/MEASURED.md#2026-12-18-the-page-verb-the-mcus-page-served-over-http) |

**Phase 3 gate: passed 2026-12-18.** `whoami` 20 of 20, parsed by the
reference parser, and the health gate passes on it. The phase's second
item, the `page` verb, is done on image 0.2.0, which passed the same gate.
The own image is on the board now, with Arduino's router and App Lab
disabled while it is.

## Phase 4: the USB transport

| Claim | Board | Evidence |
|---|---|---|
| The MCU's own image is one high-speed (480 Mbit/s) USB device with three interfaces: CAN, the serial port, and this project's bulk link | Ventuno Q | [2026-12-18, Phase 4](docs/MEASURED.md#2026-12-18-phase-4-the-usb-bulk-link-and-can) |
| Linux reaches the bulk link from user space through usbfs, with no kernel module and without root | Ventuno Q | [2026-12-18, Phase 4](docs/MEASURED.md#2026-12-18-phase-4-the-usb-bulk-link-and-can) |
| Every request and reply frame length the format can produce, 8 to 1024 bytes, crosses the link with zero check errors | Ventuno Q | [2026-12-18, Phase 4](docs/MEASURED.md#2026-12-18-phase-4-the-usb-bulk-link-and-can) |
| Round trips of 1 to 224 bytes take 132 to 249 µs median with deep idle held off, against 1515 to 3376 µs for stock Bridge, and payloads reach 1013 bytes | Ventuno Q | [2026-12-18, Phase 4](docs/MEASURED.md#2026-12-18-phase-4-the-usb-bulk-link-and-can) |
| Numbered streams of 20000 chunks cross both ways with none lost, late or damaged, up to 3.3 MB/s; a stream that drops numbers every drop | Ventuno Q | [2026-12-18, Phase 4](docs/MEASURED.md#2026-12-18-phase-4-the-usb-bulk-link-and-can) |
| `can0` to `can2` appear on Linux through CANnectivity, and carry classic and FD frames through each controller's internal loopback intact | Ventuno Q | [2026-12-18, Phase 4](docs/MEASURED.md#2026-12-18-phase-4-the-usb-bulk-link-and-can) |

**Phase 4 gate: passed 2026-12-18.** Every transfer length both ways with
zero check errors, and latency and throughput measured against Phase 1 by
the same method. Not yet shown: a frame on a real CAN bus
(`vq-can-transceiver` in `tools/linkgaps.py`).

## Phase 5: handshake lines

| Claim | Board | Evidence |
|---|---|---|
| `PG9` to `PG14` reach the Linux processor's GPIO 69, 92, 42, 63, 95 and 96, one to one, and each carries a level both ways | Ventuno Q | [2026-12-18, Phase 5](docs/MEASURED.md#2026-12-18-phase-5-the-handshake-lines) |
| Of the five lines tried as Linux inputs, only 69 and 92 raise an interrupt on Linux | Ventuno Q | [2026-12-18, Phase 5](docs/MEASURED.md#2026-12-18-phase-5-the-handshake-lines) |
| Listening for 60 s with nothing pending costs no interrupt, no link transfer and no MCU main-loop run | Ventuno Q | [2026-12-18, Phase 5](docs/MEASURED.md#2026-12-18-phase-5-the-handshake-lines) |
| Each of 1000 spaced blocks raised exactly one interrupt on Linux and arrived intact | Ventuno Q | [2026-12-18, Phase 5](docs/MEASURED.md#2026-12-18-phase-5-the-handshake-lines) |
| Blocks made while no reader listens raise nothing until wake rises, then one edge | Ventuno Q | [2026-12-18, Phase 5](docs/MEASURED.md#2026-12-18-phase-5-the-handshake-lines) |
| The ready line falls on an MCU reset and rises once when the link is back | Ventuno Q | [2026-12-18, Phase 5](docs/MEASURED.md#2026-12-18-phase-5-the-handshake-lines) |

**Phase 5 gate: passed 2026-12-18.** Idle adds no traffic; one pending
block raises exactly one interrupt. Not yet shown: why GPIO 42, 63 and 96
raise no interrupt.

**Passed again on kernel `6.8.0-1093-qcom`, 2026-12-18.** That kernel's
device tree makes GPIO 69, the ready line, a Sleep button, so the
handshake now reads it through the key driver's input device, and every
check above passed that way. See
[2026-12-18, Phase 5 on kernel 1093](docs/MEASURED.md#2026-12-18-phase-5-on-kernel-1093-the-ready-line-through-the-key-device).

| Claim | Board | Evidence |
|---|---|---|
| On kernel `6.8.0-1093-qcom`, the ready line read through the key driver's input device passes every Phase 5 check | Ventuno Q | [2026-12-18, Phase 5 on kernel 1093](docs/MEASURED.md#2026-12-18-phase-5-on-kernel-1093-the-ready-line-through-the-key-device) |
| With the router disabled, nothing drives BOOT0 after a reboot, and a reset can start STMicroelectronics' bootloader; `mcuflash.py` now drives it low before every reset and at boot | Ventuno Q | [2026-12-18, Phase 5 on kernel 1093](docs/MEASURED.md#2026-12-18-phase-5-on-kernel-1093-the-ready-line-through-the-key-device) |

## Phase 6: acquisition demo

| Claim | Board | Evidence |
|---|---|---|
| The MCU's analog-to-digital converter (ADC), paced by a hardware timer, reaches Linux as `acq` blocks with a measured interval in every block, and the reader checks each block's values against the digital-to-analog converter's (DAC's) triangle on the same pin | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| With Linux as shipped, 120 kHz is lossless: three runs of 30 s, 225027 blocks, nothing missing, refused, overrun or off the triangle | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| With Linux as shipped, loss starts at 140 kHz: 1425 of 29183 blocks dropped in 10 s, the queue full | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| With deep idle held off, 160 kHz held for three runs of 30 s; single bursts of loss were seen once at 160 kHz and once at 400 kHz | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| Above 800 kHz the MCU refuses to start: at 2.4 MHz it stopped answering until reset | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |

**Phase 6 gate: passed 2026-12-18.** Lossless at 120 kHz and loss from
140 kHz with Linux as shipped, both measured. Not yet shown: why every
eighth code reads low, and why the values break at 1.2 MHz.

## Phase 7: optional second transport over PG9 to PG14

| Claim | Board | Evidence |
|---|---|---|
| On the STM32H5F5, `PG9` to `PG14` carry the Serial Peripheral Interface (SPI) SPI1 without its master out, slave in (MOSI) line, and SPI6 without its chip select | Ventuno Q | [2026-12-18, Phase 7](docs/MEASURED.md#2026-12-18-phase-7-no-serial-peripheral-interface-on-pg9-to-pg14) |
| On the QCS8275, GPIO 63, 95 and 96 have no function besides GPIO, and GPIO 42 and 92 belong to two different serial engines, so Linux has no hardware SPI on these lines | Ventuno Q | [2026-12-18, Phase 7](docs/MEASURED.md#2026-12-18-phase-7-no-serial-peripheral-interface-on-pg9-to-pg14) |

**Phase 7: closed 2026-12-18, not possible on this board.** Its condition,
an SPI that both processors allow on these lines, fails on the Qualcomm
side. The lines stay as Phase 5 uses them.

## Phase 8: compute engines on the SoC

| Claim | Board | Evidence |
|---|---|---|
| All four reference kernels give bit-exact results on the compute DSP, as scalar code and with the Hexagon vector extensions (HVX), and on the Adreno 623 graphics processing unit (GPU) through Rusticl, against `dspref` on the CPU | Ventuno Q | [2026-12-18, Phase 8](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine) |
| HVX runs the 64-tap finite impulse response (FIR) filter at 103 to 111 million samples per second, against 21.9 on the fastest CPU core | Ventuno Q | [2026-12-18, Phase 8](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine) |
| At 4096-sample blocks, a GPU launch costs more than the work: 24-bit to float took 258 to 321 us of GPU time per block, against 4 us on the fastest CPU core | Ventuno Q | [2026-12-18, Phase 8](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine) |
| One FastRPC call to the DSP took 143 us at best, and moved between about 150 and 690 us while the DSP's cycle counts stayed within 0.2% | Ventuno Q | [2026-12-18, Phase 8](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine) |
| The closed parts were the DSP firmware and its unsigned process image for the DSP, and the Adreno microcode for the GPU; the CPU needed none | Ventuno Q | [2026-12-18, Phase 8](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine) |

| The Hexagon matrix extensions (HMX) are not measured yet: open compiler support for them exists only on LLVM's unreleased main branch, and the request that powers them up has no open definition found; the one definition found is in Qualcomm's Hexagon software development kit (SDK), which is confidential under Qualcomm's license agreement | none | [2026-12-19, an open route to HMX](docs/MEASURED.md#2026-12-19-an-open-route-to-the-matrix-extensions) |

**Phase 8: closed 2026-12-18 on the CPU, the DSP and the GPU.** The table
of throughput, latency, power and closed parts is measured for those
three. HMX is a follow-up, for the reasons in the row above.

See [`docs/PLAN.md`](docs/PLAN.md) for the order and the gates.

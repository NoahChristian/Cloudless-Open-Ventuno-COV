<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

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
This project's own image has stayed on the board since, with Arduino's
router and App Lab disabled while it is.

**Passed again on kernel `6.8.0-1093-qcom`, 2026-12-19,** on image 0.5.5.

| Claim | Board | Evidence |
|---|---|---|
| On kernel `6.8.0-1093-qcom` and image 0.5.5, `whoami` answers 20 of 20, the page comes back whole 20 of 20 twice, and every HTTP check above passes | Ventuno Q | [2026-12-19, Phases 3, 4 and 6 on kernel 1093](docs/MEASURED.md#2026-12-19-phases-3-4-and-6-again-on-kernel-1093) |

**The stock firmware's board duties, from image 0.6.1, 2026-12-19.** The
image answers as the fan and light controllers Linux expects and passes
the power button on to Linux, as the stock firmware does
([`docs/notes/mcu/board-duties.md`](docs/notes/mcu/board-duties.md)).

| Claim | Board | Evidence |
|---|---|---|
| Linux's `emc2305` driver drives the fan through the MCU: off below the 38 °C trip, 40% at it (the 2422 to 2614 revolutions per minute (RPM) Linux read are not the fan's speed), off again 3 s after the load ends | Ventuno Q | [2026-12-19, MCU image 0.6.1](docs/MEASURED.md#2026-12-19-mcu-image-061-the-fan-the-lights-and-the-power-button) |
| Linux's `leds-pca963x` driver switches each of the 12 light lines, and suffix N of its names is light N, counted from the top | Ventuno Q | [2026-12-19, MCU image 0.6.1](docs/MEASURED.md#2026-12-19-mcu-image-061-the-fan-the-lights-and-the-power-button) |
| The fan setting Linux wrote survives an MCU reset, in backup memory | Ventuno Q | [2026-12-19, MCU image 0.6.1](docs/MEASURED.md#2026-12-19-mcu-image-061-the-fan-the-lights-and-the-power-button) |
| An image whose start fails before USB fails the flasher's health gate and is reverted, here 0.6.0, with Linux's session unbroken | Ventuno Q | [2026-12-19, MCU image 0.6.1](docs/MEASURED.md#2026-12-19-mcu-image-061-the-fan-the-lights-and-the-power-button) |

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

**Passed again on kernel `6.8.0-1093-qcom`, 2026-12-19,** on image 0.5.5,
not 0.3.3.

| Claim | Board | Evidence |
|---|---|---|
| On kernel `6.8.0-1093-qcom`, every frame length crosses with zero check errors, streams of 20000 chunks cross both ways with none lost, late or damaged, up to 3.2 MB/s, and `can0` to `can2` carry 200 of 200 frames each in loopback | Ventuno Q | [2026-12-19, Phases 3, 4 and 6 on kernel 1093](docs/MEASURED.md#2026-12-19-phases-3-4-and-6-again-on-kernel-1093) |
| On kernel `6.8.0-1093-qcom`, round trips of 1 to 224 bytes take 125 to 257 µs median over three runs with deep idle held off | Ventuno Q | [2026-12-19, Phases 3, 4 and 6 on kernel 1093](docs/MEASURED.md#2026-12-19-phases-3-4-and-6-again-on-kernel-1093) |
| Read in C with 32 transfers queued, chunks of 1011 bytes cross from the MCU at 4.79 MB/s; chunks of 507 and 64 bytes at exactly 8000 transfers a second, one per USB microframe | Ventuno Q | [2026-12-19, the link read in C](docs/MEASURED.md#2026-12-19-the-link-read-in-c) |
| On image 0.6.14, with deep idle as the board ships, the middle of 20 runs' median round trips is 222 µs at 1 byte and 228 µs at 224; two and three of the 20 were slow, at 1.6 to 2 ms | Ventuno Q | [2026-12-24, image 0.6.14: round trips](docs/MEASURED.md#2026-12-24-image-0614-round-trips-timed-again-as-the-board-ships) |
| Sent in C, 16 chunks of 1011 bytes to a transfer, data crosses to the MCU at 3.31 to 3.39 MB/s | Ventuno Q | [2026-12-19, the link read in C](docs/MEASURED.md#2026-12-19-the-link-read-in-c) |

**Image 0.6.2, 2026-12-20.** Through 0.6.1 the MCU's link code could drop
received packets; 0.6.2 holds each receive buffer until the frame reader
has used it ([`notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md),
"Receive buffers").

| Claim | Board | Evidence |
|---|---|---|
| On image 0.6.1, with Linux loaded, sends of 16 frames to a transfer lost frames on the MCU, and each loss came from its own receive queue overflowing: the controller had received every packet | Ventuno Q | [2026-12-20, image 0.6.2](docs/MEASURED.md#2026-12-20-image-062-lost-receive-buffers-fixed-direct-memory-access-dma-tried) |
| On image 0.6.2, 28 sends of 20000 frames, batched and not, lose none | Ventuno Q | [2026-12-20, image 0.6.2](docs/MEASURED.md#2026-12-20-image-062-lost-receive-buffers-fixed-direct-memory-access-dma-tried) |
| Sent in C to image 0.6.2 with deep idle held off, data crosses to the MCU at 4.17 MB/s in transfers of 16 chunks of 1011 bytes, and at 4.04 to 4.09 MB/s one chunk to a transfer | Ventuno Q | [2026-12-20, image 0.6.2](docs/MEASURED.md#2026-12-20-image-062-lost-receive-buffers-fixed-direct-memory-access-dma-tried) |
| The MCU's USB controller has a direct memory access (DMA) engine of its own, but an image that turns it on under Zephyr v4.5.0's driver unchanged does not enumerate | Ventuno Q | [2026-12-20, image 0.6.2](docs/MEASURED.md#2026-12-20-image-062-lost-receive-buffers-fixed-direct-memory-access-dma-tried) |

**Processor load, 2026-12-20.** Measured on both processors while the link
carried data; image 0.6.3 was built against what it found, 0.6.4 is
the 0.6.3 that runs, and 0.6.5 deepens the link's buffers on both sides.

| Claim | Board | Evidence |
|---|---|---|
| Streaming 4.8 MB/s from the MCU, or running the converter at 550 or 600 kHz, leaves image 0.6.2 no idle time; at 550 kHz about half of it is the C library's byte-at-a-time `memset` and `memcpy`, and 16% the frame check's table | Ventuno Q | [2026-12-20, processor load](docs/MEASURED.md#2026-12-20-processor-load-from-link-transfers) |
| Reading those streams costs Linux at most half of one of its eight cores, 60 to 100 µs of processor time for each USB transfer | Ventuno Q | [2026-12-20, processor load](docs/MEASURED.md#2026-12-20-processor-load-from-link-transfers) |
| Moving bytes to and from the USB controller's first in, first out (FIFO) buffers, the work its DMA engine would take, is 2.4 to 4.0% of the MCU's time | Ventuno Q | [2026-12-20, processor load](docs/MEASURED.md#2026-12-20-processor-load-from-link-transfers) |
| Image 0.6.3 computes the frame check in the MCU's cyclic redundancy check (CRC) unit with the table as fallback, links the word-wide `memcpy` and `memset`, and clears only a block's header | none | [2026-12-20, processor load](docs/MEASURED.md#2026-12-20-processor-load-from-link-transfers) |
| Image 0.6.3 restarted at every start on the board: built for speed, it joined two byte writes to the backup memory into one unaligned halfword write, which faults in that memory's address range; the flasher put 0.6.2 back each time | Ventuno Q | [2026-12-20, image 0.6.3 restarting](docs/MEASURED.md#2026-12-20-image-063-restarting-at-every-start) |
| Image 0.6.4, 0.6.3 with the backup memory mapped as normal memory, runs on the board, and computes the frame check in the CRC unit | Ventuno Q | [2026-12-20, image 0.6.4](docs/MEASURED.md#2026-12-20-image-064-on-the-board-and-the-load-it-carries) |
| On image 0.6.4 the MCU streams 8.09 MB/s half idle, held to one USB transfer a microframe; takes 5.6 to 5.8 MB/s in batches of 16; and converts losslessly at every rate up to its 800 kHz limit, 70.5% busy there | Ventuno Q | [2026-12-20, image 0.6.4](docs/MEASURED.md#2026-12-20-image-064-on-the-board-and-the-load-it-carries) |
| At 8000 transfers a second, the reader on Linux takes 54 to 63% of one core, 67 to 79 µs a transfer | Ventuno Q | [2026-12-20, image 0.6.4](docs/MEASURED.md#2026-12-20-image-064-on-the-board-and-the-load-it-carries) |
| On image 0.6.5, with frames packed into transfers of up to 4096 bytes, the MCU streams 16.17 MB/s, twice 0.6.4, costing Linux under a third of the processor time per byte; the MCU is 85% busy doing it | Ventuno Q | [2026-12-20, image 0.6.5](docs/MEASURED.md#2026-12-20-image-065-deeper-buffers-on-the-link) |
| With receive buffers of eight packets, image 0.6.5 takes 9.9 MB/s in batches of 64 and 6.3 to 7.4 in batches of 16, at half the MCU time per byte; it loses nothing, whether or not a send ends on a packet boundary | Ventuno Q | [2026-12-20, image 0.6.5](docs/MEASURED.md#2026-12-20-image-065-deeper-buffers-on-the-link) |
| The zero-length packet that such a send now needs costs Linux's senders a second synchronous call, so sends of whole packets one or four chunks at a time are slower than on 0.6.4 | Ventuno Q | [2026-12-20, image 0.6.5](docs/MEASURED.md#2026-12-20-image-065-deeper-buffers-on-the-link) |

**Image 0.6.9, 2026-12-20.** Built with four patches to Zephyr's USB
driver: the controller's own DMA, four IN transfers in flight, and a
transmit FIFO of three packets for the link
([`notes/mcu/usb_dma.md`](docs/notes/mcu/usb_dma.md),
[`notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md)).

| Claim | Board | Evidence |
|---|---|---|
| Image 0.6.9 enumerates with the USB controller's DMA on, Linux's CAN driver binds all three channels, and each carries 200 of 200 frames in loopback | Ventuno Q | [2026-12-20, image 0.6.9](docs/MEASURED.md#2026-12-20-image-069-the-usb-controllers-own-direct-memory-access-and-four-sends-in-flight) |
| On 0.6.9 the MCU streams 21.05 to 21.09 MB/s in 12 of 12 runs, where 0.6.7 streamed 14.25 to 14.61; the MCU is then fully busy, and the USB driver's share of it is 3.4%, where it was 15.7% | Ventuno Q | [2026-12-20, image 0.6.9](docs/MEASURED.md#2026-12-20-image-069-the-usb-controllers-own-direct-memory-access-and-four-sends-in-flight) |
| `cov` 0.2.4 asks for the zero-length packet in the same request as the data, and was faster than 0.2.3 in every send that needs it, by 5 to 96% | Ventuno Q | [2026-12-20, `cov` 0.2.4](docs/MEASURED.md#2026-12-20-cov-024-the-zero-length-packet-in-the-same-request) |

**Image 0.6.12, 2026-12-21: transfer size swept both ways.** Each
transfer's cost split into a fixed part and a part a byte
([`notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md), "Setup and
transfer").

| Claim | Board | Evidence |
|---|---|---|
| From the MCU, building test frames sets the stream's rate: 1.64 µs a frame plus 41.9 ns a data byte, 85 to 90% of the MCU's time at transfers of 2048 bytes or more, a ceiling of 23 MB/s | Ventuno Q | [2026-12-21, image 0.6.12](docs/MEASURED.md#2026-12-21-image-0612-transfer-size-swept-both-ways-each-transfers-cost-split) |
| With one transfer in flight, a transfer that ends on a whole packet takes a full 125 µs microframe up to 2048 bytes, and one of 260 bytes that ends short takes 61 µs; a second in flight hides that cost | Ventuno Q | [2026-12-21, image 0.6.12](docs/MEASURED.md#2026-12-21-image-0612-transfer-size-swept-both-ways-each-transfers-cost-split) |
| The USB controller's DMA burst, single words to 16, changes neither cost by more than 1.5% | Ventuno Q | [2026-12-21, image 0.6.12](docs/MEASURED.md#2026-12-21-image-0612-transfer-size-swept-both-ways-each-transfers-cost-split) |
| To the MCU, Linux's deep idle makes a write's fixed cost 600 to 670 µs and varies runs up to three times; held off, it is 88 to 110 µs, and the MCU's 4096-byte receive buffers take 70.6 µs a kibibyte against 105 for 512-byte ones, up to 14.24 MB/s | Ventuno Q | [2026-12-21, image 0.6.12](docs/MEASURED.md#2026-12-21-image-0612-transfer-size-swept-both-ways-each-transfers-cost-split) |

**Image 0.6.13, 2026-12-21: test frames built in place, filled and
checked a word at a time.** Linux's reader pinned to core 2, a Cortex-A78C
([`notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md), "Setup and
transfer").

| Claim | Board | Evidence |
|---|---|---|
| The MCU builds each test chunk in the transfer it is sent in, with no copy, and fills and checks test data with one `UADD8` a word; its selftest of both passes at start | Ventuno Q | [2026-12-21, image 0.6.13](docs/MEASURED.md#2026-12-21-image-0613-test-frames-built-in-place-filled-and-checked-a-word-at-a-time) |
| Building a test frame costs 1.36 µs plus 14.7 ns a data byte, 16.3 µs for 1011 bytes against 44.0 on 0.6.12 | Ventuno Q | [2026-12-21, image 0.6.13](docs/MEASURED.md#2026-12-21-image-0613-test-frames-built-in-place-filled-and-checked-a-word-at-a-time) |
| From the MCU, 37.45 MB/s with 249-byte chunks and 35.65 MB/s with 1011-byte chunks, 4096-byte transfers, four in flight; one in flight, every transfer of 1024 to 4096 bytes takes one 125 µs microframe | Ventuno Q | [2026-12-21, image 0.6.13](docs/MEASURED.md#2026-12-21-image-0613-test-frames-built-in-place-filled-and-checked-a-word-at-a-time) |
| To the MCU, 16.25 MB/s as shipped and 21.24 MB/s with deep idle held off, 64 chunks of 1011 bytes to a write into 4096-byte buffers; held off, a write costs 113 µs fixed and 45.9 µs a kibibyte | Ventuno Q | [2026-12-21, image 0.6.13](docs/MEASURED.md#2026-12-21-image-0613-test-frames-built-in-place-filled-and-checked-a-word-at-a-time) |

Not yet written: the MCU's own time in the sink's frame reader. Not yet
measured: what the deeper transmit FIFO gives apart from DMA; what spreads
the time to build one frame of a given size.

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

**Lines moved, image 0.6.1, 2026-12-19.** `PG9` follows the power button
again, as on the stock firmware, so ready moved to `PG14` (GPIO 96), which
Linux reads by level, and wake to `PG12` (GPIO 63); attention stays on
GPIO 92. Every check above passed again.

| Claim | Board | Evidence |
|---|---|---|
| With ready on GPIO 96 read by level and wake on `PG12`, `ready`, `idle`, `blocks`, `burst` and `wakegate` all pass | Ventuno Q | [2026-12-19, MCU image 0.6.1](docs/MEASURED.md#2026-12-19-mcu-image-061-the-fan-the-lights-and-the-power-button) |
| The power button reaches Linux as the Sleep key through `PG9` and GPIO 69, and not through the power-management chip's power key; an MCU reset no longer presses it | Ventuno Q | [2026-12-19, MCU image 0.6.1](docs/MEASURED.md#2026-12-19-mcu-image-061-the-fan-the-lights-and-the-power-button) |

## Phase 6: acquisition demo

| Claim | Board | Evidence |
|---|---|---|
| The MCU's analog-to-digital converter (ADC), paced by a hardware timer, reaches Linux as `acq` blocks with a measured interval in every block, and the reader checks each block's values against the digital-to-analog converter's (DAC's) triangle on the same pin | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| With Linux as shipped on kernel `6.8.0-1078-qcom`, 120 kHz is lossless: three runs of 30 s, 225027 blocks, nothing missing, refused, overrun or off the triangle | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| With Linux as shipped on kernel `6.8.0-1078-qcom`, loss starts at 140 kHz: 1425 of 29183 blocks dropped in 10 s, the queue full | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| On kernel `6.8.0-1078-qcom`, with deep idle held off, 160 kHz held for three runs of 30 s; single bursts of loss were seen once at 160 kHz and once at 400 kHz | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |
| Above 800 kHz the MCU refuses to start: at 2.4 MHz it stopped answering until reset | Ventuno Q | [2026-12-18, Phase 6](docs/MEASURED.md#2026-12-18-phase-6-the-converter-through-the-acq-seam) |

**Phase 6 gate: passed 2026-12-18,** on kernel `6.8.0-1078-qcom`.
Lossless at 120 kHz and loss from 140 kHz with Linux as shipped, both
measured. Not yet shown: why every eighth code reads low, and why the
values break at 1.2 MHz.

**Re-checked on kernel `6.8.0-1093-qcom`, 2026-12-19: with Linux as
shipped, loss now starts at 120 kHz.** It comes from where Linux runs the
reader: at 120 kHz it keeps up on a Cortex-A78C core and falls behind on a
Cortex-A55 core in most runs. Whether 1078 put it on the Cortex-A55 cores
less often was not traced, because 1078 no longer starts its drivers.

| Claim | Board | Evidence |
|---|---|---|
| On kernel `6.8.0-1093-qcom` with Linux as shipped, 110 kHz was lossless in three runs of 30 s, the queue peaking at 27 to 51 of 64; in the next boot, one run of three lost 47 blocks | Ventuno Q | [2026-12-19, Phases 3, 4 and 6 on kernel 1093](docs/MEASURED.md#2026-12-19-phases-3-4-and-6-again-on-kernel-1093); [2026-12-19, why the converter loses blocks](docs/MEASURED.md#2026-12-19-why-the-converter-loses-blocks-at-120-khz-on-kernel-1093) |
| On kernel `6.8.0-1093-qcom` with Linux as shipped, 120 kHz loses blocks: 90 to 825 of about 75000 in each of six runs of 30 s, the queue full | Ventuno Q | [2026-12-19, Phases 3, 4 and 6 on kernel 1093](docs/MEASURED.md#2026-12-19-phases-3-4-and-6-again-on-kernel-1093) |
| On kernel `6.8.0-1093-qcom` with deep idle held off, 160 kHz is lossless for three runs of 30 s | Ventuno Q | [2026-12-19, Phases 3, 4 and 6 on kernel 1093](docs/MEASURED.md#2026-12-19-phases-3-4-and-6-again-on-kernel-1093) |
| At 120 kHz on kernel `6.8.0-1093-qcom`, the 7 of 14 watched unpinned runs that lost blocks had the reader on the Cortex-A55 cores for 80 to 99% of the time, the 7 lossless ones for 0 to about 45%; in no run did it wait more than 4.5 ms for a CPU | Ventuno Q | [2026-12-19, why the converter loses blocks](docs/MEASURED.md#2026-12-19-why-the-converter-loses-blocks-at-120-khz-on-kernel-1093) |
| Pinned to a Cortex-A55 core with `taskset -c 5`, the reader lost blocks at 120 kHz in 3 of 4 runs of 30 s, and the fourth peaked at 55 of the queue's 64 blocks | Ventuno Q | [2026-12-19, why the converter loses blocks](docs/MEASURED.md#2026-12-19-why-the-converter-loses-blocks-at-120-khz-on-kernel-1093) |
| Pinned to CPU 2 with `taskset -c 2`, the reader is lossless at 120 kHz in 6 of 6 runs of 30 s, and in 10 s runs up to 300 kHz | Ventuno Q | [2026-12-19, why the converter loses blocks](docs/MEASURED.md#2026-12-19-why-the-converter-loses-blocks-at-120-khz-on-kernel-1093) |

**Read in C, 2026-12-19: lossless to 550 kHz with Linux as shipped.**
`host/covlink` keeps 32 transfers queued and leaves the per-sample check to
a later pass over its recording. The loss at 120 kHz was the Python
reader's; with the C reader, loss starts at 600 kHz, where the MCU drops
blocks with its queue full while every block it sends arrives.

| Claim | Board | Evidence |
|---|---|---|
| Read by `covlink`, 120 kHz is lossless in 11 of 11 unpinned runs and 6 of 6 pinned to a Cortex-A55 core, the queue never holding more than one block | Ventuno Q | [2026-12-19, the link read in C](docs/MEASURED.md#2026-12-19-the-link-read-in-c) |
| Read by `covlink`, 200 to 550 kHz is lossless in every run, unpinned or on a Cortex-A55 core, the queue peaking at 44 of 64 | Ventuno Q | [2026-12-19, the link read in C](docs/MEASURED.md#2026-12-19-the-link-read-in-c) |
| At 600 kHz the MCU drops 2742 to 2746 blocks in 5 s whichever core reads, and every block it sends arrives | Ventuno Q | [2026-12-19, the link read in C](docs/MEASURED.md#2026-12-19-the-link-read-in-c) |
| `acqstream.py check` on 20 recorded runs agrees with every `covlink` verdict and dropped count, and finds no block off the triangle | Ventuno Q | [2026-12-19, the link read in C](docs/MEASURED.md#2026-12-19-the-link-read-in-c) |

**Image 0.6.6, 2026-12-20: lossless to 2 MHz, on one channel or two.** The
converter's 12-bit codes travel as 16-bit samples, written by the DMA
callback straight into the frames that carry them, four blocks of up to
330 sets to a USB transfer; a second channel reads A1 at the same instants
as A0.

| Claim | Board | Evidence |
|---|---|---|
| Read by `covlink`, image 0.6.6 is lossless at 400 kHz, 800 kHz, 1.2, 1.6 and 2 MHz with one channel and with two: no block missing, dropped, refused or flagged, no overrun | Ventuno Q | [2026-12-20, image 0.6.6](docs/MEASURED.md#2026-12-20-image-066-16-bit-samples-written-straight-into-frames-and-a-second-channel) |
| At 2 MHz every sample sat on its triangle: 4000920 on one channel and 8003556 on two, checked in Python through `cov.blocks` | Ventuno Q | [2026-12-20, image 0.6.6](docs/MEASURED.md#2026-12-20-image-066-16-bit-samples-written-straight-into-frames-and-a-second-channel) |
| At 800 kHz on one channel the MCU is 12.3% busy, where 0.6.5 was 71.2%, and the reader on Linux takes 1.46 s of processor time in 10 s, where it took 6.34, with 580 USB interrupts a second, where there were 6507 | Ventuno Q | [2026-12-20, image 0.6.6](docs/MEASURED.md#2026-12-20-image-066-16-bit-samples-written-straight-into-frames-and-a-second-channel) |
| Two channels at 2 MHz, four million samples a second, leave the MCU idle 48.4% of the time and cost Linux 0.45 cores | Ventuno Q | [2026-12-20, image 0.6.6](docs/MEASURED.md#2026-12-20-image-066-16-bit-samples-written-straight-into-frames-and-a-second-channel) |
| `cov` 0.2.2 and its `covlink` read the blocks of images before 0.6.6 as before, at up to 550 kHz | Ventuno Q | [2026-12-20, image 0.6.6](docs/MEASURED.md#2026-12-20-image-066-16-bit-samples-written-straight-into-frames-and-a-second-channel) |

**Images 0.6.7 to 0.6.9, 2026-12-20: two channels lossless to 3.158 MHz.**
Shorter sampling above 2.4 MHz; above 3.158 MHz on one channel, both
converters read A0 in turn. The second does not do what it was written to
([`notes/mcu/acq_run.md`](docs/notes/mcu/acq_run.md), "Two converters on
one pin").

| Claim | Board | Evidence |
|---|---|---|
| Image 0.6.9 is lossless at 2, 2.4, 3 and 3.158 MHz with two channels, and to 3.158 MHz with one, and refuses 3.2 MHz on two | Ventuno Q | [2026-12-20, image 0.6.9](docs/MEASURED.md#2026-12-20-image-069-the-usb-controllers-own-direct-memory-access-and-four-sends-in-flight) |
| With two channels at 3.158 MHz, 6.3 million samples a second, the MCU is 65.1% busy | Ventuno Q | [2026-12-20, image 0.6.9](docs/MEASURED.md#2026-12-20-image-069-the-usb-controllers-own-direct-memory-access-and-four-sends-in-flight) |
| On 0.6.7, putting the general-purpose direct memory access (GPDMA) controller's interrupt one priority below USB's took two channels at 2.4 MHz from 13,042 blocks of 60,621 dropped to none | Ventuno Q | [2026-12-20, images 0.6.7 and 0.6.8](docs/MEASURED.md#2026-12-20-images-067-and-068-both-converters-on-one-pin-and-the-dma-interrupt-below-usbs) |
| One channel asked for any rate from 3.33 to 6 MHz runs at 6.32 MHz: up to 4.62 MHz most or all blocks are refused, and at 5.45 and 6 MHz every block passes, labeled with the rate asked | Ventuno Q | [2026-12-20, images 0.6.7 and 0.6.8](docs/MEASURED.md#2026-12-20-images-067-and-068-both-converters-on-one-pin-and-the-dma-interrupt-below-usbs) |

Not yet shown on these images: whether any sample is right above 2 MHz,
which these runs did not check. Image 0.6.10 shows it in part, below.

**Image 0.6.10, 2026-12-21: one channel at the rate asked, to 7.869 MHz.**
Taking turns, the converters run from the second phase-locked loop (PLL2),
set for each run's rate ([`notes/mcu/acq_run.md`](docs/notes/mcu/acq_run.md),
"The converters' clock").

| Claim | Board | Evidence |
|---|---|---|
| One channel is lossless at 3.2, 4, 5, 6.25, 7, 7.8 and 7.869 MHz, with no block refused on its interval, each run's block count giving its reply's rate to within 0.03%; 8 MHz is refused | Ventuno Q | [2026-12-21, image 0.6.10](docs/MEASURED.md#2026-12-21-image-0610-the-converters-clocked-by-the-second-phase-locked-loop-while-they-take-turns) |
| The modes the timer paces are unchanged: lossless at 1, 2 and 3.158 MHz on one and two channels, 3.2 MHz on two refused | Ventuno Q | [2026-12-21, image 0.6.10](docs/MEASURED.md#2026-12-21-image-0610-the-converters-clocked-by-the-second-phase-locked-loop-while-they-take-turns) |
| The samples follow the triangle at the rate the reply gives; single samples that break the values check are the DAC's step glitch, caught when the step falls near the end of the sampling window, and 0.6.10 moved the step by leaving the DAC on PLL2's clock after a run that took turns | Ventuno Q | [2026-12-21, image 0.6.10](docs/MEASURED.md#2026-12-21-image-0610-the-converters-clocked-by-the-second-phase-locked-loop-while-they-take-turns) |

**Image 0.6.11, 2026-12-21: the values right on every paced run.** The
digital-to-analog converter (DAC) steps on TIM7, a fixed lag after the
converters' trigger, so its step's glitch falls after the sample.

| Claim | Board | Evidence |
|---|---|---|
| Every paced run passes the values check, at 100 kHz to 3.158 MHz on one channel and 1 to 3.158 MHz on two, from a fresh start and after a run that takes turns; to 2.424 MHz the samples sit 1.2 to 1.3 codes root mean square from the triangle's line, the largest 6.6 | Ventuno Q | [2026-12-21, image 0.6.11](docs/MEASURED.md#2026-12-21-image-0611-the-digital-to-analog-converter-stepped-by-its-own-timer-after-the-sample) |
| Taking turns, 0.6.11 is lossless as 0.6.10 was, and its samples still catch the DAC's step: 336 to 940 blocks in about 1,500 to 2,000 fail the values check | Ventuno Q | [2026-12-21, image 0.6.11](docs/MEASURED.md#2026-12-21-image-0611-the-digital-to-analog-converter-stepped-by-its-own-timer-after-the-sample) |

Not yet shown: a test signal for the converters taking turns that no
sample catches mid-step; the source resistance the DAC presents; a fast
channel, on D41, D44 or D46.

**Image 0.6.16, 2026-12-28: the board duties as new MIT code.** The fan, the
lights, the power button and the signs of starting
([`docs/notes/mcu/board-duties.md`](docs/notes/mcu/board-duties.md)).

| Claim | Board | Evidence |
|---|---|---|
| The fan follows Linux's setting, and Linux turns it on and off with the load in 6 of 6 rounds | Ventuno Q | [2026-12-28, image 0.6.16, fan](docs/MEASURED.md#2026-12-28-image-0616-first-stage-the-fans-speed-and-cooling) |
| The fan's speed is counted from its pulses, and Linux reads 982 and not 0 for a slower turning fan | Ventuno Q | [2026-12-28, release v0.6.16](docs/MEASURED.md#2026-12-28-release-v0616-built-flashed-and-checked) |
| Every color of the four lights works, mixes and fades with no flicker seen, and dimming costs the converter no block at 1 MHz | Ventuno Q | [2026-12-28, image 0.6.16, lights and button](docs/MEASURED.md#2026-12-28-image-0616-first-stage-the-lights-and-the-power-button) |
| One light is dim from power-on until Linux takes over the lights | Ventuno Q | [2026-12-28, release v0.6.16](docs/MEASURED.md#2026-12-28-release-v0616-built-flashed-and-checked) |
| If Linux never sets the fan, it stays off for 5 minutes after power-on and then runs at 20% | Ventuno Q | [2026-12-29, the fan without its driver](docs/MEASURED.md#2026-12-29-utc-release-v0616-the-fan-without-linuxs-fan-driver) |
| `cov board` reads the fan's counted speed and drive and each light's levels from the microcontroller | Ventuno Q | [2026-12-28, release v0.6.16](docs/MEASURED.md#2026-12-28-release-v0616-built-flashed-and-checked) |
| The power button held for 10 s restarts the board, with the lights counting it down, and shorter presses do not | Ventuno Q | [2026-12-29, the restart](docs/MEASURED.md#2026-12-29-utc-image-0616-that-can-cut-the-power-the-restart) |

Not yet shown on the board: the red blink when the
processor has not started; that the button does nothing in the first 120 s; the
group's dimming and blinking.

**Image 0.6.15, 2026-12-27, is 0.6.14's code** under a new version number,
with a license comment added to its status page. The 0.6.14 rows below hold
for it, and the checks repeated on it are in
[`docs/MEASURED.md`](docs/MEASURED.md#2026-12-27-release-v0615-built-flashed-and-checked).

**Image 0.6.14, 2026-12-21: the test signal its own call, a collect on the
pins asked for, and the `gpio` verb.** The triangle on A0 and A1 starts and
stops by its own request, a collect names the pins it samples and leaves
the triangle alone, and the header pins are read and driven
([`docs/PROTOCOL.md`](docs/PROTOCOL.md), "Acquisition verb" and "GPIO
verb").

| Claim | Board | Evidence |
|---|---|---|
| A triangle started on its own request is checked on a collect of its pin at the same rate, three times it, or twice it after a run in 0.6.13's form: lossless, every sample on the triangle | Ventuno Q | [2026-12-21, image 0.6.14](docs/MEASURED.md#2026-12-21-image-0614-the-test-signal-its-own-call-a-collect-on-the-pins-asked-for-and-the-gpio-verb) |
| A collect is lossless on A3 at 3.158 MHz, D41 at 7.869 MHz, D6 at 1 MHz, and A0 with D2 at 3.158 MHz, with nothing on the pins; A3 at 3.2 MHz and A2 with A3 are refused, each with its reason | Ventuno Q | [2026-12-21, image 0.6.14](docs/MEASURED.md#2026-12-21-image-0614-the-test-signal-its-own-call-a-collect-on-the-pins-asked-for-and-the-gpio-verb) |
| A collect refuses a pin the `gpio` verb holds, and the `gpio` verb, asked over the serial port during a live collect, refuses its pin and leaves it as it was; the collect stays lossless | Ventuno Q | [2026-12-21, image 0.6.14](docs/MEASURED.md#2026-12-21-image-0614-the-test-signal-its-own-call-a-collect-on-the-pins-asked-for-and-the-gpio-verb) |
| The `gpio` verb lists 57 header pins and refuses pins off its list, and reads of a released pin, each with its reason | Ventuno Q | [2026-12-21, image 0.6.14](docs/MEASURED.md#2026-12-21-image-0614-the-test-signal-its-own-call-a-collect-on-the-pins-asked-for-and-the-gpio-verb) |
| A request in 0.6.13's form, whoami and the attention line behave as on 0.6.13; listening idle, the MCU's main loop wakes only for the closing status request, twice since images after 0.6.1 | Ventuno Q | [2026-12-21, image 0.6.14](docs/MEASURED.md#2026-12-21-image-0614-the-test-signal-its-own-call-a-collect-on-the-pins-asked-for-and-the-gpio-verb) |

| With the triangle stopped, A0 and A1 are undriven: each reads the voltage its resistors set, and returns to it after the triangle runs; the converters' full scale is about 3.3 V | Ventuno Q | [2026-12-21, A0 and A1 undriven](docs/MEASURED.md#2026-12-21-image-0614-a0-and-a1-undriven-with-the-test-signal-stopped) |
| `cov acqstream run`, the Python reader, drops blocks on a pin whose triangle it checks, at 100 kHz and above; `cov blocks run` reads the same runs lossless | Ventuno Q | [2026-12-21, A0 and A1 undriven](docs/MEASURED.md#2026-12-21-image-0614-a0-and-a1-undriven-with-the-test-signal-stopped) |
| The `gpio` verb drives D7 and reads it on D8 through a jumper, and the other way round, and each pull moves an undriven pin | Ventuno Q | [2026-12-21, D7 and D8](docs/MEASURED.md#2026-12-21-image-0614-d7-and-d8-through-the-gpio-verb) |
| A collect on A3 carries a signal from outside: a 1 megahertz (MHz) sine recovered at 999997.8 Hz, and streamed lossless at 3 and 3.158 MHz through `covlink` | Ventuno Q | [2026-12-21, a 1 MHz sine on A3](docs/MEASURED.md#2026-12-21-image-0614-a-1-mhz-sine-on-a3) |
| At 3.158 MHz every block arrives and every sample passes the values check in the same run: one channel through `cov blocks run`, 47857 blocks; two channels through a `covlink` recording checked afterwards, 79758 blocks. `cov blocks run` on two channels lost 27862 blocks in its Python checker, past `covlink`'s queue, with the link itself lossless | Ventuno Q | [2026-12-21, every sample checked at 3.158 MHz](docs/MEASURED.md#2026-12-21-image-0614-every-sample-checked-at-3158-mhz-one-channel-and-two) |

These are proof points, not a per-pin survey. The other pins rest on the
pin map, whose ports agree with Arduino's full pinout
([`docs/PROVENANCE.md`](docs/PROVENANCE.md), "Acquisition facts"): the
other 55 `gpio` pins have not been driven, and the other collect pins have
streamed lossless blocks only with nothing on them. D6 also goes through
ADC3's input-0 switch, which no known signal has crossed, and neither
channel of a collected pair has carried one.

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
| The calls from Linux to the DSP are generated by QAIC, Qualcomm's open interface compiler, built here from source; against the hand-written encoding they replaced, every result is identical and the call times overlap | Ventuno Q | [2026-12-19, QAIC](docs/MEASURED.md#2026-12-19-qaic-replaces-the-hand-written-call-encoding) |
| The Hexagon matrix extensions (HMX) are not measured yet: open compiler support for them exists only on LLVM's unreleased main branch, and the request that powers them up has no open definition found; the one definition found is in Qualcomm's Hexagon software development kit (SDK), which is confidential under Qualcomm's license agreement | none | [2026-12-19, an open route to HMX](docs/MEASURED.md#2026-12-19-an-open-route-to-the-matrix-extensions) |

**Phase 8: closed 2026-12-18 on the CPU, the DSP and the GPU.** The table
of throughput, latency, power and closed parts is measured for those
three. HMX is a follow-up, for the reasons in the HMX rows above; Qualcomm
has been asked for the missing definitions, see
[2026-12-19, asking Qualcomm for the two headers](docs/MEASURED.md#2026-12-19-asking-qualcomm-for-the-two-headers).

## Python, and the neural processing unit (NPU)

| Claim | Board | Evidence |
|---|---|---|
| The transport client, `whoami`, the `acq` block reader and the `page` proxy are one Python package, `cov`, installed on the board with `pip` from a wheel built on the bench computer, with no network, no container and no App Lab; each passed its board check from the installed copy | Ventuno Q | [2026-12-20, the `cov` package installed with pip](docs/MEASURED.md#2026-12-20-the-cov-package-installed-with-pip) |
| The wheel carries `covlink`, the link reader in C, linked against the board's own C library; it read the converter at 550 kHz with no block lost in three runs of three, as the static build did alongside it | Ventuno Q | [2026-12-20, the `cov` package installed with pip](docs/MEASURED.md#2026-12-20-the-cov-package-installed-with-pip) |
| `cov.blocks` hands Python the converter's blocks as `covlink` reads them in C: every sample checked and no block lost from 10 kHz to 550 kHz, with a median delay from C to Python of 0.30 to 0.71 ms | Ventuno Q | [2026-12-20, the converter's blocks in Python, read in C](docs/MEASURED.md#2026-12-20-the-converters-blocks-in-python-read-in-c) |
| A consumer slower than the converter falls behind into `covlink`'s queue and catches up with nothing lost; past the queue it loses only its own blocks, counted, while the link stays lossless and the MCU drops none | Ventuno Q | [2026-12-20, the converter's blocks in Python, read in C](docs/MEASURED.md#2026-12-20-the-converters-blocks-in-python-read-in-c) |
| The NPU runs a network built at run time through the C API of Qualcomm AI Engine Direct (QNN), as the ordinary user with no container: synthetic fully connected and 3x3 convolution networks in 16-bit floating point at 335 to 589 billion floating-point operations a second (GFLOP/s), 3.5x to 18x QNN's own CPU backend, with outputs agreeing to about 0.1%; a batch-1 network of 0.0005 GFLOP was slower on the NPU | Ventuno Q | [2026-12-21, the NPU on synthetic networks](docs/MEASURED.md#2026-12-21-the-npu-on-synthetic-networks) |
| With a performance vote through the HTP backend's documented interface, the NPU runs the same networks 4.7 to 5.8 times faster than with none: up to 3580.6 GFLOP/s, 34x to 103x QNN's CPU backend, with outputs identical in their difference from the CPU | Ventuno Q | [2026-12-21, the NPU with a performance vote](docs/MEASURED.md#2026-12-21-the-npu-with-a-performance-vote) |
| In 8-bit integers with the `max` vote, the NPU runs the same networks 3.3 to 5.3 times faster than in 16-bit, up to 18251 billion operations a second, within 2.5 to 3.2% of the CPU's 32-bit outputs with fixed, uncalibrated ranges | Ventuno Q | [2026-12-21, the NPU in 8-bit integers](docs/MEASURED.md#2026-12-21-the-npu-in-8-bit-integers-its-power-and-eight-minutes-at-full-clock) |
| Held busy, the NPU adds 1.8 W to the board's input power with no vote, 8.3 W in 16-bit at `max` and 10.2 W in 8-bit at `max`: 27.4, 18.0 and 4.4 mJ an inference on one network | Ventuno Q | [2026-12-21, the NPU in 8-bit integers](docs/MEASURED.md#2026-12-21-the-npu-in-8-bit-integers-its-power-and-eight-minutes-at-full-clock) |
| Eight minutes in 8-bit at `max`, with the fan at 40%, held its rate to within 0.31%, with the NPU's own sensors at 44.9 to 46.8 C | Ventuno Q | [2026-12-21, the NPU in 8-bit integers](docs/MEASURED.md#2026-12-21-the-npu-in-8-bit-integers-its-power-and-eight-minutes-at-full-clock) |
| A language model, Qwen3.5-0.8B with 4-bit weights, runs on the NPU through llama.cpp's own Hexagon backend in Arduino's runner image, with no QNN: it reads a 512-token prompt at 391 tokens a second against 161 on 4 CPU threads, and writes at 12.0 tokens a second against 32.7 | Ventuno Q | [2026-12-21, a language model through llama.cpp](docs/MEASURED.md#2026-12-21-a-language-model-on-the-npu-and-the-cpu-through-llamacpp) |
| At 4 billion parameters the NPU reads a prompt 3.9 times faster than 4 CPU threads, 115.8 against 29.5 tokens a second, and writes 1.5 times slower, 5.2 against 7.9; a 9-billion-parameter model ran on the CPU at 14.7 and 4.5 | Ventuno Q | [2026-12-21, larger language models](docs/MEASURED.md#2026-12-21-larger-language-models-through-llamacpp-4b-and-9b-and-what-each-answered) |
| At 9 billion parameters, split over two NPU sessions, the NPU reads a prompt at 85.9 tokens a second and writes at 3.2, against 14.7 and 4.5 on 4 CPU threads; it loaded on eight tries of eight after a restart, and on one of seven before it | Ventuno Q | [2026-12-24, the 9B after a restart](docs/MEASURED.md#2026-12-24-the-9b-on-the-npu-after-a-restart-eight-loads-of-eight) |
| A 35-billion-parameter language model, Qwen4-35B-A3B with 4-bit weights, runs on the DSP's vector unit and 4 CPU cores with a DSP library built by upstream clang and nothing from Qualcomm's SDK; it writes 11.3 to 15.4 tokens a second against 2.2 to 2.7 for the same engine on the CPU, from an added M.2 drive | Ventuno Q | [2026-12-24, a 35-billion-parameter model](docs/MEASURED.md#2026-12-24-a-35-billion-parameter-model-on-the-dsps-vector-unit-with-open-tools) |
| The same model reads a 2,632-token document at 36 tokens a second on the DSP and 4 CPU cores against 9.6 on the CPU, at 0.55 J a token against 1.68 J, and writes at 1.7 to 1.8 J a token against 7.5 J, whole board; one short run of five wrote at half speed, unexplained | Ventuno Q | [2026-12-24, a long prompt, and its power](docs/MEASURED.md#2026-12-24-the-35-billion-parameter-model-on-a-long-prompt-and-its-power) |
| Through Qualcomm's GenieX v0.14.0 the NPU reads a 512-token prompt with the same 4-billion-parameter file at 1517 to 1520 tokens a second and writes at 14.1 to 14.3, against 115.8 and 5.2 through Arduino's image; a mixture-of-experts model, Granite 4.0 H Tiny, reads at 737 to 738 and writes at 21.9 to 22.1, against 34.4 and 19.7 on 4 CPU threads | Ventuno Q | [2026-12-25, GenieX on the NPU](docs/MEASURED.md#2026-12-25-geniex-on-the-npu-the-same-4b-file-and-a-mixture-of-experts-model) |

**Python, and the NPU: in progress.** Done: the package, the block
reader, and the NPU on synthetic networks through Qualcomm's closed
runtime, which each user installs: 16-bit and 8-bit, with and without a
performance vote, its power, and eight minutes at full clock. Language
models of 0.8, 4 and 9 billion parameters run on the NPU through llama.cpp,
an open runtime, from Arduino's image; two models run through Qualcomm's
GenieX, faster than on the CPU; and one of 35 billion runs on the DSP's
vector unit with open tools only. Not yet: llama.cpp's NPU backend
built here, and a model through Qualcomm's closed runtime. The camera-fed
end-to-end measurement the plan names needs a camera this bench does not
have.

See [`docs/PLAN.md`](docs/PLAN.md) for the order and the gates.

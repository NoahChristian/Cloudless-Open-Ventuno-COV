<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Architecture

Two processors on the Ventuno Q: a Qualcomm QCS8275 system on chip (SoC)
running Linux, and an STMicroelectronics STM32H5F5 microcontroller unit
(MCU). This project makes the MCU's firmware, the links between the two,
and the Linux side of those links fully open. This file is the map: every
wire between the processors, how Arduino's stock software moves data over
them, how this project does, and what the change measured. Every number
below names its entry in [`MEASURED.md`](MEASURED.md).

## Every connection between the two processors

```mermaid
flowchart LR
    subgraph linux["QCS8275, Linux"]
        l_can["gs_usb driver: can0 to can2"]
        l_tty["/dev/ttyACM0"]
        l_fs["usbfs, from user space"]
        l_fan["emc2305 driver: the fan"]
        l_led["pca963x driver: the lights"]
        l96["GPIO 96"]
        l63["GPIO 63"]
        l92["GPIO 92"]
        l69["GPIO 69, the Sleep key"]
        l95["GPIO 95"]
        l42["GPIO 42"]
        l_swd["GPIO 70, 71: OpenOCD"]
        l78["GPIO 78"]
        l47["GPIO 47"]
    end
    subgraph mcu["STM32H5F5, MCU"]
        m_can["CANnectivity: FDCAN1 to FDCAN3"]
        m_tty["whoami, page, health check"]
        m_link["linkframe, verbs, acq"]
        m_fan["fan registers: PG15 drive, PA7 tach"]
        m_led["light registers: the four lights"]
        m14["PG14"]
        m12["PG12"]
        m10["PG10"]
        m9["PG9, following the button on PK13"]
        m13["PG13"]
        m11["PG11"]
        m_swd["PA13, PA14"]
        m_rst["NRST"]
        m_boot["BOOT0"]
    end
    l_can <-->|"USB interface 0: CAN"| m_can
    l_tty <-->|"USB interfaces 1, 2: CDC-ACM"| m_tty
    l_fs <-->|"USB interface 3: the bulk link"| m_link
    l_fan <-->|"I2C, address 0x2f"| m_fan
    l_led <-->|"I2C, address 0x22"| m_led
    l96 <-->|"ready"| m14
    l63 -->|"wake"| m12
    l92 <-->|"attention"| m10
    l69 <-->|"power button"| m9
    l95 -->|"stock SPI RDY"| m13
    l42 ---|"not used"| m11
    l_swd <-->|"SWD data and clock"| m_swd
    l78 -->|"reset"| m_rst
    l47 -->|"BOOT0"| m_boot
    %% Mermaid has no arrow that points only back at where it starts, and
    %% drawing these from the MCU side breaks the two columns. So the lines
    %% to Linux are drawn with two heads and lose the MCU one here: links 5,
    %% 7 and 8, counted from 0 in the order written above.
    linkStyle 5,7,8 marker-end:none
```

In the diagram: Universal Serial Bus (USB); Controller Area Network (CAN);
the USB communications device class, abstract control model (CDC-ACM),
which presents a serial port; the inter-integrated circuit (I2C) bus;
general-purpose input/output (GPIO) lines; and Serial Wire Debug (SWD).
The three USB interfaces share one USB 2.0 high-speed link, 480 Mbit/s, on
Linux's USB bus 3. The I2C is Linux's bus 13, the controller, and the
MCU's I2C1 on `PB8` and `PB9`. The six lines between `GPIO 42` and `PG14`
run at 1.8 V, each one way. Arduino's files name `PG13` a ready line for a
Serial Peripheral Interface (SPI): "Internal SPI RDY". How each connection
was found, and the pairing of the six lines measured, is in
[`notes/mcu/handshake.md`](notes/mcu/handshake.md), "Every connection
between the two processors".

| Connection | What it carries | Used by |
|---|---|---|
| USB, interface 0 | CAN frames for three controllers, through Linux's `gs_usb` driver | the stock image and this one alike |
| USB, interfaces 1 and 2 | a serial port, `/dev/ttyACM0` | stock: every Bridge message; here: `whoami`, `page` and the flasher's health check |
| USB, interface 3 | this project's link: requests and replies, streams both ways, the converter's blocks | this project only |
| I2C | the fan and light controllers Linux's drivers expect, served by the MCU as register files | the stock firmware; this project since image 0.6.1 |
| ready, wake, attention | that the link is up, that a reader on Linux listens, that a block waits | this project only |
| power button, `PG13` | the button as Linux's Sleep key; a line the stock router raises once it has started | both, as on the stock firmware |
| SWD, reset, `BOOT0` | writing and reading the MCU's flash, reading its registers while it runs, choosing where it starts | both: the stock image flashes sketches this way too |

There is no Serial Peripheral Interface (SPI) Linux can drive between them:
no serial engine on the Linux side reaches these six lines in a combination
that forms one, which is why Phase 7 closed
([`MEASURED.md`](MEASURED.md), "2026-12-18, Phase 7: no Serial Peripheral
Interface on PG9 to PG14").

## How Arduino's stock software moves data

```mermaid
flowchart TB
    subgraph linux["Linux"]
        app["App Lab app, in a container"]
        router["arduino-router"]
    end
    subgraph mcu["MCU"]
        bridge["Arduino_RouterBridge, on the Arduino Zephyr core"]
        sketch["the sketch: Bridge.call, Bridge.provide, notify"]
    end
    app <-->|"MessagePack-RPC over a Unix socket"| router
    router <-->|"MessagePack-RPC as a byte stream on /dev/ttyACM0: CDC-ACM, USB interfaces 1 and 2"| bridge
    bridge <--> sketch
```

- **Every message is a remote procedure call (RPC) message in
  MessagePack**: a call, its reply or a notification, encoded by one side
  and decoded by the other.
- **Every message passes through a second process.** A program on Linux
  talks to `arduino-router` over its socket,
  `/var/run/arduino-router.sock`; the router writes the serial port, which
  is the kernel's terminal layer over CDC-ACM. The router is started with
  `--serial-baudrate 115200`, which changes nothing: a CDC-ACM port has no
  baud rate on the wire.
- **A message stops at 232 bytes of payload.** The Bridge library tells the
  router its buffer is 256 bytes, and the router refuses anything larger.
- **Notifications from Linux can stop the MCU.** A burst of 5 of 224 bytes,
  or 300 of 1 byte, left the MCU's Bridge answering nothing until it was
  reset. So data to the MCU goes as calls, waiting for each reply.
- **Deep idle on the Linux cores sets most of a call's time.** Between the
  messages of one call the cores fall into idle states that take 1.25 to
  1.76 ms to leave; holding deep idle off cut a 16-byte loopback call's
  median from 1571 to 351 µs ([`MEASURED.md`](MEASURED.md), "2026-12-18,
  Bridge link survey and the call latency spread").

## How this project moves data

```mermaid
flowchart TB
    subgraph linux["Linux"]
        prog["a program: the Python package cov, or C"]
        reader["covlink in C, or usblink in Python"]
        g63["GPIO 63"]
        g92["GPIO 92"]
    end
    subgraph mcu["MCU"]
        usb["usb_link.c, on Zephyr's USB device stack"]
        frame["linkframe: header, verb, sequence, CRC-16"]
        verbs["verbs: whoami, page, stream, sink, acq"]
        adc["PA4, PA5: ADC1 and ADC2 paced by TIM6, results moved by GPDMA1"]
        hs["handshake.c"]
    end
    prog <--> reader
    reader <-->|"usbfs, 32 transfers of 4096 bytes queued; interface 3, bulk, 512-byte packets, up to four frames a transfer"| usb
    usb <--> frame
    frame <--> verbs
    adc -->|"the DMA callback writes 16-bit samples into frames"| frame
    g63 --->|"wake: a reader is listening"| hs
    g92 <---->|"attention: a block waits, one edge"| hs
    %% Two heads, the MCU one hidden: link 6, as in the first diagram.
    linkStyle 6 marker-end:none
```

- **No second process and no kernel module.** The program opens interface
  3 itself through usbfs, the kernel's interface for USB from user space,
  so a request is one system call out and one back. The rule in
  `board/udev/` lets the `arduino` user open it without root.
- **Frames, not RPC messages.** A fixed header (length, verb, sequence
  number), up to 1013 bytes of payload, and a 16-bit cyclic redundancy
  check (CRC) the MCU computes in its CRC unit. One request gets one reply;
  a stream is numbered, so a lost frame shows as a gap. The same C,
  `shared/linkframe`, is built for both sides.
- **The bus kept busy.** The C reader keeps 32 transfers of 4096 bytes
  queued in the kernel, so the host controller always has a buffer to fill,
  and the MCU packs up to four frames into each transfer. At one frame a
  transfer the stream had stopped at one transfer per 125 µs USB
  microframe.
- **Edges, not polling.** When a block waits and a reader has raised wake,
  the MCU raises attention once. Linux sleeps in one system call until
  then, and waiting costs it no measurable processor time.
- **The converters write into frames.** A timer paces the analog-to-digital
  converters (ADCs), direct memory access (DMA) moves each result into
  memory, and the DMA callback writes the samples, 16 bits each, straight
  into link frames; the main thread only sends them.
- **The serial port stays where the stock image had it.** Interfaces 0 to
  2 keep their numbers, and the port keeps the name `/dev/ttyACM0`. The
  router is disabled while this project's image runs, because it opens
  that port; Bridge is not served. Putting the stock firmware back is one
  flash of the backup ([`notes/mcu/flash.md`](notes/mcu/flash.md)).

## What it measured, as of 2026-12-21

The same board for both. The stock Bridge numbers are from 2026-12-17 and
18, before the board's package updates; this project's link was measured
by the same method on the same dates, and again since.

| Measure | Stock Bridge | This project | Factor | Entries |
|---|---|---|---|---|
| Round trip, 1-byte payload, median, deep idle held off | 1515.2 µs | 131.8 µs | 11.5 times faster | "2026-12-18, stock Bridge calls to the MCU, both directions"; "2026-12-18, Phase 4: the USB bulk link and CAN" |
| Round trip, 224-byte payload, the same | 3376.2 µs | 248.7 µs | 13.6 times faster | the same two |
| Largest payload in one message | 232 bytes | 1013 bytes | 4.4 times larger | the same two |
| Sustained, MCU to Linux | 0.94 megabytes (MB) a second: notifications of 224 bytes | 35.65 MB/s: frames of 1011 bytes, image 0.6.13, the reader on a Cortex-A78C core | 38 times | "2026-12-18, stock Bridge calls to the MCU, both directions"; "2026-12-21, image 0.6.13: test frames built in place, filled and checked a word at a time" |
| Sustained, Linux to MCU | 0.062 MB/s: 279 calls a second of 224 bytes, since bursts of notifications stop the MCU | 21.24 MB/s: 64 frames of 1011 bytes to a write, image 0.6.13, deep idle held off; 16.25 MB/s as the board ships | about 340 times | "2026-12-18, stock Bridge calls to the MCU, both directions"; "2026-12-21, image 0.6.13: test frames built in place, filled and checked a word at a time" |
| Analog input streamed to Linux, lossless | no stock path | 3.158 MHz, on one channel or two, image 0.6.9 | | "2026-12-20, image 0.6.9: the USB controller's own direct memory access, and four sends in flight" |
| The same, every sample's value checked in the same run | no stock path | 3.158 MHz, on one channel or two, image 0.6.14; two channels through a recording checked afterwards | | "2026-12-21, image 0.6.14: every sample checked at 3.158 MHz, one channel and two"; image 0.6.11 first made the values right, "2026-12-21, image 0.6.11: the digital-to-analog converter stepped by its own timer, after the sample" |
| Analog input streamed to Linux, lossless, values not yet shown right | no stock path | 7.869 MHz, on one channel, the converters taking turns, image 0.6.10 | | "2026-12-21, image 0.6.10: the converters clocked by the second phase-locked loop while they take turns" |

The Linux-to-MCU figure for Bridge is derived: 279 calls a second, the
measured rate at 224 bytes with deep idle held off, times 224 bytes. With
deep idle as the board ships, Bridge's one run gave medians of 2757.6 µs at
1 byte and 4479.7 at 224; the middle of this project's 20 runs on image
0.6.14 is 221.9 and 227.8 µs, 12.4 and 19.7 times faster. Two of the 20
runs at 1 byte and three at 224 were slow, with medians of 1.6 to 2 ms
("2026-12-24, image 0.6.14: round trips timed again as the board ships").

Above 3.158 MHz the two converters take turns on one channel. Every block
arrives, but on image 0.6.11, 940 of 2,060 blocks checked at 7.869 MHz
failed the values check, because the digital-to-analog converter's test
signal steps inside the samples. A test signal that no sample catches
mid-step is still to come.

**Where this project's own speed came from**, the stream of 1011-byte
frames to Linux:

| Date       | Image        | What changed                                                                                | MB/s  |
| ---------- | ------------ | ------------------------------------------------------------------------------------------- | ----- |
| 2026-12-18 | 0.3.3        | Python reader, one transfer at a time; deep idle held off                                   | 3.33  |
| 2026-12-19 | 0.5.5        | C reader, 32 transfers queued; the MCU now fully busy                                       | 4.79  |
| 2026-12-20 | 0.6.3, 0.6.4 | frame check in the CRC unit, word-wide copies; the MCU half idle, one transfer a microframe | 8.09  |
| 2026-12-20 | 0.6.5        | four frames to a 4096-byte transfer                                                         | 16.17 |
| 2026-12-20 | 0.6.9        | the USB controller's own DMA, four transfers in flight; the MCU now fully busy              | 21.09 |
| 2026-12-21 | 0.6.13       | frames built in place, no copies; test data a word at a time; the reader on a Cortex-A78C   | 35.65 |

**And of the converter**, the highest rate with every block received:

| Date | Image | What changed | Lossless to |
|---|---|---|---|
| 2026-12-18 | 0.5.5 | Python reader, Linux as shipped | 120 kHz |
| 2026-12-19 | 0.5.5 | C reader, 32 transfers queued | 550 kHz |
| 2026-12-20 | 0.6.4 | the link's frame check and copies made cheap | 800 kHz, that image's converter limit |
| 2026-12-20 | 0.6.6 | 16-bit samples written into frames by the DMA callback, four blocks to a transfer, a second channel | 2 MHz, on one channel or two |
| 2026-12-20 | 0.6.8 | shorter sampling above 2.4 MHz; the converter's DMA interrupt one priority below USB's | 3.158 MHz on one channel, 2.4 MHz on two |
| 2026-12-20 | 0.6.9 | the USB controller's own DMA, four transfers in flight | 3.158 MHz, on one channel or two, the converters' limit at their 60 MHz clock |
| 2026-12-21 | 0.6.10 | on one channel, the two converters taking turns, clocked by the second phase-locked loop | 7.869 MHz on one channel; values not yet shown right |
| 2026-12-21 | 0.6.11 | the test signal stepped by its own timer, after the sample | unchanged; every sample's value checked to 3.158 MHz |

## Design points

Each carried from a prior bring-up where it was paid for:

- **One framing layer, independent of the byte pipe.** Everything above it
  is portable C, tested once on the host.
- **The MCU has its own reset line.** A Linux reboot does not reset it, so
  link state can survive one side restarting. A boot-time unit reads
  identity first and resets only if the MCU is silent.
- **A gate marks an image good**, nothing else: the image answers
  `whoami` with the build that was flashed, and the length gate passes.
- **Wait on edges, never poll.** Handshake lines raise interrupts.

## Where things live

| Path | What |
|---|---|
| `shared/` | Portable C, standard library only, built for the MCU and the host |
| `vendor/` | Third-party code, unmodified, pinned by hash |
| `mcu/` | The MCU firmware |
| `boards/` | The MCU's Zephyr board definition |
| `host/` | The C reader, `covlink`, and its USB layer for Linux |
| `python/` | The Python package `cov` and the script that builds its wheel |
| `board/` | Files installed on the board's Linux: udev rules, systemd units, logind settings |
| `keys/` | The public key the flasher checks MCU images against |
| `tools/` | Host tools and selftests |
| `tests/` | The host build of the shared libraries' selftests |
| `bench/` | Programs cross-built for a board's Linux side and its compute digital signal processor (DSP), to produce the numbers in `docs/MEASURED.md` |
| `docs/` | The evidence: measurements, provenance, licensing, plan |

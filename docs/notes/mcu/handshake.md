<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The handshake lines

How the microcontroller unit (MCU) and the Linux processor tell each other
that something changed without either one asking over and over. The code is
`mcu/src/handshake.c` on the MCU and `python/cov/handshake.py` on Linux; the
measurements are in [`docs/MEASURED.md`](../../MEASURED.md), "2026-12-18,
Phase 5".

## Every connection between the two processors

What is known about how the STM32H5F5 and the QCS8275 are wired together,
and how it is known:

| Connection | MCU side | Linux side (`gpiochip2` unless named) | How it is known |
|---|---|---|---|
| Universal Serial Bus (USB) 2.0, high speed | the MCU's USB port, as a device | a host port, USB bus 3 | measured: enumerates at 480 Mbit/s; carries CAN, the serial port and the bulk link ([`usb_link.md`](usb_link.md)) |
| Serial wire debug (SWD) | `PA13` data, `PA14` clock | GPIO 70 and 71 | the board's own OpenOCD configuration, `/opt/openocd/openocd_gpiod.cfg`; every flash and register read in this project uses it |
| Reset | `NRST` | GPIO 78 | the same configuration; `tools/mcuflash.py` pulses it |
| `BOOT0` | `BOOT0` | GPIO 47 | measured in Phase 2: high starts ST's own USB bootloader |
| Six lines at 1.8 V through 0 ohm links | `PG9` to `PG14` | GPIO 69, 92, 42, 63, 95, 96 | measured, below |
| An inter-integrated circuit (I2C) bus | I2C1, `PB8` and `PB9` | `cci1_i2c1_gpio`, bus 13, lines 567 and 568 | measured: Linux reads and writes the fan and light controllers' register files that the image serves on I2C1 ([`board-duties.md`](board-duties.md); [`MEASURED.md`](../../MEASURED.md), "MCU image 0.6.1") |

## The six lines

The schematic names the nets `PG9_1V8` to `PG14_1V8`, each through a
0 ohm resistor (R365, R366, R408 to R411) on PDF page 11, and names the
Linux processor's pins `MD_GPIO_42` and so on, but its extracted text does
not say which pin meets which GPIO. So it was measured, with the MCU running and
nothing flashed:

1. Every Linux line made an input by reading it.
2. Over SWD, each `PG` pin driven high, then low, by writing the port's
   registers; Linux read all six each time.
3. Then the reverse: Linux drove each line in turn with the `PG` pins as
   inputs, and SWD read the port's input register.

Both directions gave the same one-to-one pairing:

| MCU | Linux GPIO | Linux sees an edge interrupt | Used here as |
|---|---|---|---|
| `PG9` | 69 | yes | the power button, as on the stock firmware |
| `PG10` | 92 | yes | attention |
| `PG11` | 42 | no | |
| `PG12` | 63 | not tried: it is a Linux output here | wake |
| `PG13` | 95 | not tried | an MCU input, as on the stock firmware, not read |
| `PG14` | 96 | no | ready, read by level |

**Only two of the five lines the MCU can drive toward Linux interrupt
Linux.** With edge detection requested on 42, 63, 69, 92 and 96 and each
`PG` pin pulsed over SWD, 69 and 92 counted one interrupt per edge in
`/proc/interrupts`, and 42, 63 and 96 counted none, although Linux read
every one of them change level. The pin controller's interrupts do work on
this board: other `msmgpio` rows count. Why those three do not was not
found; the kernel's pin controller source is GPL and was not read. The first
image put ready on 63 and attention on 96, by position, and Linux never
woke: that is how this was found.

Arduino's own files say two of these lines have other jobs on the stock
firmware: `PG13` is "Internal SPI RDY, connected to GPIO_MD_95", which its
bootloader waits on at start, and `PG9` "Should follow vertical button".
Since image 0.6.1 this project's image does both as the stock firmware
does ([`board-duties.md`](board-duties.md)), so the handshake keeps off them: ready
is on `PG14`, which Linux reads by level, and wake is on `PG12`, because
the power button on `PK13` holds the MCU's interrupt line for pin 13.

## Three lines, each one way

| Line | Pins | Direction | High means |
|---|---|---|---|
| ready | `PG14`, GPIO 96 | MCU to Linux | the host has configured the device and the bulk link is up |
| wake | `PG12`, GPIO 63 | Linux to MCU | a reader on Linux is listening |
| attention | `PG10`, GPIO 92 | MCU to Linux | a block is waiting and wake is high |

Each is driven by one side and only read by the other, so there is nothing
to arbitrate. Linux asks for attention's **rising edge only**: a block that
finds the queue empty raises the line once and costs Linux one interrupt;
the falling edge carries nothing Linux needs, because the reply to `take`
already says how many blocks remain.

## Waiting on an edge

On Linux, `cov handshake` requests the lines through the GPIO character
device's version 2 interface and blocks in `select()` on the request's file
descriptor, which becomes readable when the kernel queues an edge event.
Between edges the process is asleep in the kernel: over a 60 second idle run
it used no measurable processor time and was switched in once.

Ready is the exception. GPIO 96 raises no interrupt on Linux, so the tool
reads its level every 1 ms, and only while it waits for the link to come
up, as `cov handshake ready` does after a reset. The line changes when the
link comes up or goes down, never per block, so nothing waits on it while
blocks flow.

On the MCU, wake is an interrupt on both edges that wakes the main thread.
The main thread also used to wake every 50 ms to time out a half-received
frame. It now waits with no timeout whenever neither frame parser holds any
bytes, because a timeout then has nothing to discard; so with nothing
happening, it does not run at all.

## Blocks

`pend` makes numbered test blocks on a timer, into a queue of 32. A block
made while the queue is full is numbered and dropped, so the reader sees a
gap rather than a silent loss (the same rule as
[`docs/notes/shared/linkstream.md`](../shared/linkstream.md), stream 2).

`take` sends the queued blocks as chunk frames and replies with how many it
sent and how many remain. **It lowers attention before the reply leaves**
when nothing remains, so a block made a moment later raises a fresh edge
that the kernel queues, whether or not the reader is waiting yet. Lowering
it after the reply would leave a window where the line stays high across a
new block and the reader, told nothing remains, waits for an edge that
never comes.

The reader's loop is therefore: wait for a rising edge, call `take` until it
says nothing remains, wait again.

Verbs and replies are in [`docs/PROTOCOL.md`](../../PROTOCOL.md).

## The power button and GPIO 69

On kernel `6.8.0-1093-qcom` and later, the board's device tree gives GPIO 69
to the kernel's key driver as a Sleep button (key code 142) that can wake
the board. That is the line the stock firmware drives from the power
button, and since image 0.6.1 this project's image does the same. Linux
holds the line, and requesting it through the GPIO character device fails
with `EBUSY`.

The key driver still watches the line by its interrupt, and reports every
change on its input device, `gpio-keys`: a press when the line goes high, a
release when it goes low. So `cov handshake levels` reads the button there
when it cannot request the line, and prints which path it used as
`button_via`. Reading the device needs group `input`, which the board's
login user is in.

Until image 0.6.1, ready was on GPIO 69, and on kernel 1093 Linux read it
through this key device. Each MCU reset then pressed the Sleep key, and
`systemd-logind` suspends on it by default, with nothing on the board to
wake it. Since 0.6.1 ready is on GPIO 96, and an MCU reset presses nothing.

**The board must still not act on the key,** because the button presses
it. The board's file
`/etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf`, from
`board/logind/`, makes logind ignore the key, and the sleep targets are
masked; both are in [`QUICKSTART.md`](../../../QUICKSTART.md). A press
still asks logind to suspend, through a program other than logind's own
key handling, and the masked target refuses it
([`MEASURED.md`](../../MEASURED.md), "MCU image 0.6.1").

Not chosen: editing the device tree the board boots, which every kernel
install rewrites through hooks this project does not read, and unloading
the key driver, which would also remove the board's other key, "Home Key"
on GPIO 79, the board's user button, wired to the Linux processor.

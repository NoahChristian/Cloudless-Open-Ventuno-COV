# The handshake lines

How the microcontroller unit (MCU) and the Linux processor tell each other
that something changed without either one asking over and over. The code is
`mcu/src/handshake.c` on the MCU and `tools/handshake.py` on Linux; the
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
| An inter-integrated circuit (I2C) bus | not traced | not traced | **not established**: the schematic's page of 1.8 V crossings also lists a net `I2C1_1V8`; nothing has been traced or tried |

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
| `PG9` | 69 | yes | ready |
| `PG10` | 92 | yes | attention |
| `PG11` | 42 | no | |
| `PG12` | 63 | no | |
| `PG13` | 95 | not tried: it is a Linux output here | wake |
| `PG14` | 96 | no | |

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
Neither is on the chip while this project's image is.

## Three lines, each one way

| Line | Direction | High means |
|---|---|---|
| ready | MCU to Linux | the host has configured the device and the bulk link is up |
| wake | Linux to MCU | a reader on Linux is listening |
| attention | MCU to Linux | a block is waiting and wake is high |

Each is driven by one side and only read by the other, so there is nothing
to arbitrate. Linux asks for attention's **rising edge only**: a block that
finds the queue empty raises the line once and costs Linux one interrupt;
the falling edge carries nothing Linux needs, because the reply to `take`
already says how many blocks remain.

## Waiting on an edge

On Linux, `tools/handshake.py` requests the lines through the GPIO character
device's version 2 interface and blocks in `select()` on the request's file
descriptor, which becomes readable when the kernel queues an edge event.
Between edges the process is asleep in the kernel: over a 60 second idle run
it used no measurable processor time and was switched in once.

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

## Ready through the key device

On kernel `6.8.0-1093-qcom` and later, the board's device tree gives GPIO 69,
the ready line, to the kernel's key driver as a Sleep button (key code 142)
that can wake the board. Linux then holds the line, and requesting it
through the GPIO character device fails with `EBUSY`.

The key driver still watches the line by its interrupt, and reports every
change on its input device, `gpio-keys`: a press when the line goes high, a
release when it goes low. So `handshake.py` reads the ready line there when
it cannot request it: a press is a rising edge, a release a falling one, and
the key-state ioctl gives the level. Nothing else changes, and on a kernel
without the key it requests the line as before. The tool prints which path
it used as `ready_via`. Reading the device needs group `input`, which the
board's login user is in.

This needs two things to be safe:

- **The board must not act on the key.** Each MCU reset now reads as a
  Sleep key press, and `systemd-logind` suspends on it by default. The
  board's file `/etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf`,
  from `board/logind/`, makes it ignore the key, and the sleep targets are
  masked. Both are in [`QUICKSTART.md`](../../../QUICKSTART.md).
- **The ready line is slow.** It changes when the link comes up or goes
  down, never per block, so the key driver's own handling of short pulses
  does not matter to it. The attention line, which is per block, stays on
  GPIO 92 through the GPIO character device.

Not chosen: editing the device tree the board boots, which every kernel
install rewrites through hooks this project does not read, and unloading
the key driver, which would also remove the board's other key, "Home Key"
on GPIO 79.

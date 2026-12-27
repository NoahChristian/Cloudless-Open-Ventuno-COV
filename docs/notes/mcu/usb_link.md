<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Three interfaces to the Linux processor

Phase 4 in [`../../PLAN.md`](../../PLAN.md). The microcontroller unit
(MCU) presents one Universal Serial Bus (USB) device to the Linux processor, at
high speed (480 Mbit/s), with three interfaces. Code:
`mcu/src/usb_link.c`, `mcu/src/main.c`, `python/cov/usblink.py`,
`tools/canloop.py`, `board/udev/60-cov-mcu.rules`. Endpoints are named
from the host's side: IN carries data to Linux, OUT carries it to the MCU.

## Interfaces

| Number | Class | What | Endpoints |
|---|---|---|---|
| 0 | vendor (0xFF), subclass 0, protocol 0 | Controller Area Network (CAN): CANnectivity's `gs_usb` class, the protocol Linux's `gs_usb` driver speaks | bulk IN, two bulk OUT |
| 1, 2 | USB communications device class, abstract control model (CDC-ACM) | the serial port: `whoami`, `page` and the flasher's health check | interrupt IN; bulk IN and OUT |
| 3 | vendor (0xFF), subclass 0xC0, protocol 0x01 | this project's link: `linkframe` frames over bulk, read from user space | bulk IN, bulk OUT |

Endpoints are 512 bytes, the high-speed bulk maximum. Linux finds the link
by subclass and protocol, never by number, because interface 0 is vendor
class too.

## Order

**The CAN interface must be interface 0.** Linux 6.8's `gs_usb` driver
asked for the device configuration addressed to the CAN interface's own
number and then asked for each channel's bit timing addressed to interface
0. With the serial port at interface 0, Zephyr's stack routed that request
to the serial port, which refused it, and no CAN device appeared. The same
request sent from user space to interface 3, where CAN then was, was
answered for all three channels; sent to 0 or 2 it was refused
(2026-12-18, [`../../MEASURED.md`](../../MEASURED.md)). This was found by
experiment; the driver's source is GPL and was not read.

So `main.c` registers the classes by name in a fixed order, `gs_usb_0`,
`cdc_acm_0`, `cov_link`, instead of all at once, because the order of
registration is the order of the interface numbers.

## Transfers

**OUT, Linux to MCU.** Four receive buffers of 4096 bytes, eight
high-speed packets, stay queued with the controller. One completes when it
fills or when a packet shorter than 512 bytes ends Linux's write, so Linux
ends a write whose length is a multiple of 512 with a zero-length packet
(`docs/notes/host/covlink.md`, "Ending a send"). Completed buffers go to
the main thread, which feeds the frame reader and queues them again; a
reader that falls behind makes the controller answer NAK (not acknowledged)
and Linux wait. Until image 0.6.2 that last part did not hold, and until
0.6.5 a buffer was one packet: see "Receive buffers" and "Receive buffers
of eight packets".

**IN, MCU to Linux.** A transfer carries one frame, or several from the
stream and the converter, up to 4096 bytes: see "Several frames to a
transfer". One whose length is a multiple of 512 is followed by a
zero-length packet, so Linux's read completes at its end instead of
waiting for more.

## Receive buffers

**Before 0.6.2, a fast writer lost packets on the MCU.** The count that
limited queued receive buffers, `out_queued`, fell as each buffer completed,
on the USB stack's thread, and the main thread's top-up queued another
whenever it was below four. When Linux already had data waiting, a buffer
completed as soon as it was queued: the stack's thread took it, the count
fell, and the same top-up queued one more. One top-up could hand the
controller a buffer for every packet that arrived while it ran, while
nothing emptied `rx_q`, the five-slot queue to the main thread, until the
top-up returned. A buffer that completed with `rx_q` full was dropped and
counted as "Receive queue full" on the status page.

Measured on 0.6.1 (`docs/MEASURED.md`, "2026-12-20, image 0.6.2: lost
receive buffers fixed, direct memory access (DMA) tried"):
`covlink sink --count 20000 --size 507 --batch 16`
refused 928 frames for their check field, and "Receive queue full" rose by
928 in the same run. "Transfers in" rose by 21252, every packet Linux sent,
so the controller delivered them all and the link dropped them. With one
frame per transfer neither counter moved.

**Since 0.6.2 the count is `out_held`**: it rises when a buffer is queued
and falls only when `usb_link_poll()` has fed it to the frame reader, or
when the stack hands it back with an error. At most four buffers are
queued or waiting, and `rx_q` holds five, so none is dropped there; a
reader that falls behind leaves the controller with no buffer, it answers
NAK, and Linux waits. In 28 `sink` runs on 0.6.2, batched and not, no
frame was lost, and with deep idle held off sends reached 4.17 megabytes
(MB) per second.
Whether four buffers cost anything in unbatched sends with Linux as
shipped is open: see the same entry's "Not shown". More buffers are a
`#define` (`OUT_BUFS`) and the buffer pool's size in `mcu/prj.conf`.

## Receive buffers of eight packets

Through 0.6.4 a buffer was one packet, so the controller completed a
transfer every 512 bytes, and each went through the driver's thread, this
class's callback, `rx_q` and the main thread before the buffer was queued
again: a send of 16 frames of 1024 bytes was 32 of them. On 0.6.4 sends
reached 1.99 MB/s one frame at a time and 6.88 MB/s 64 frames at a time.
From 0.6.5 a buffer is 4096 bytes (`OUT_BUF_BYTES`). Zephyr's driver hands
the whole buffer to the hardware abstraction layer in one receive call, and
it completes once, full or at the short packet that ends Linux's write.
The buffer pool in `mcu/prj.conf` went from 16 to 32 KiB to hold four of
them beside one 4096-byte send. Both images' figures are in
`docs/MEASURED.md`, "2026-12-20, image 0.6.5: deeper buffers on the link".

## Several frames to a transfer

On 0.6.4, a stream of 1024-byte frames, one to a transfer, ran at exactly
8000 transfers a second, one per 125-microsecond USB microframe, 8.09 MB/s,
with 32 receive requests waiting on Linux and the MCU half idle. So from
0.6.5 the `stream` verb packs frames into transfers of up to 4096 bytes,
four of the largest, as the converter already packs its blocks
(`mcu/src/acq_run.c`, `STAGE_BYTES`). A chunk is counted as sent when it
is staged; if its transfer cannot be sent, every chunk in it moves to
dropped, so the two counts still add up to the chunks numbered. Without the
wait flag a busy link drops a whole transfer at a time.

## Several transfers in flight

From image 0.6.9 the link keeps four IN transfers queued with the driver
(`IN_INFLIGHT` in `mcu/src/usb_link.c`). Up to 0.6.8 it kept one, because
of a race in how Zephyr v4.5.0's STM32 driver (`drivers/usb/udc/udc_stm32.c`)
ends a transfer whose length is a whole number of packets. This
repository's patch 0001 (`zephyr/patches/zephyr/`) closes it.

The race, as the driver's code reads:

1. A transfer completes. `handle_msg_data_in()`, on the driver's thread,
   marks the endpoint not busy and looks at the buffer at the head of the
   endpoint's queue, the one that has just been sent.
2. If that buffer carries the zero-length-packet flag, the function clears
   the flag, starts a zero-length packet, and returns. The endpoint is
   still marked not busy, and the finished buffer is still at the head.
3. `udc_stm32_ep_enqueue()` starts any newly queued buffer at once when
   its endpoint is not busy. A buffer queued while the zero-length packet
   is out is therefore started on an endpoint that is still sending.
4. When the zero-length packet completes, step 1 runs again, removes the
   finished buffer, finds the new one at the head, and, the endpoint being
   marked not busy, starts it a second time.

The driver's thread holds the device's lock for all of step 1, and every
enqueue takes the same lock, so step 3 cannot happen in the middle of step
1; the window is the zero-length packet, from step 2 to step 4. Records up
to 0.6.8 put the window between marking the endpoint not busy and removing
the buffer, inside step 1, which the lock rules out. What the hardware
abstraction layer does with a transfer started on top of another was not
traced.

What was measured, on 2026-12-18: with eight in flight, streams of
1024-byte frames, which need the zero-length packet, stopped for good
partway, the first eight transfers queued and never completed; it happened
in two of eleven such runs and never with smaller frames. With one in
flight, the next buffer is queued only after the stack hands the last one
back, which is after step 4 has removed it. Five rounds of 20000 such frames
then passed with none lost.

The patch marks the endpoint busy again in step 2, once the zero-length
packet has started, so step 3 only queues the new buffer and step 4 starts
it once. Zephyr's main branch as of 2026-12-16 has the same step 2.

The sends come from the link's own pool of four 4 KiB buffers
(`link_in_pool`), as the serial port's and CANnectivity's do. The
controller's shared pool, which Zephyr caps at 32 KiB, holds the four
receive buffers and control transfers, and would have had no room left for
those with four sends beside them. With more sends out, each completion is
one more message from the controller's interrupt to the driver's thread,
so that queue is 16 deep (`CONFIG_UDC_STM32_MAX_QMESSAGES`, 8 by default).

A stream that cannot get a send slot within a second ends there and says
so, instead of waiting out every remaining chunk.

## A deeper transmit buffer

The USB core sends IN data from a transmit first in, first out
(FIFO) buffer for each endpoint, in 3808 bytes of FIFO memory it shares with the
receive FIFO. Zephyr v4.5.0's driver, in `udc_stm32_ep_mem_config()`, makes
each IN endpoint's FIFO one packet long, or two for packets of 256 bytes or
less. Read from the running image 0.6.8 over Serial Wire Debug (SWD), in
32-bit words:

| FIFO | Words | Bytes |
|---|---|---|
| receive, every OUT endpoint | 170 | 680 |
| IN 0x80, control | 16 | 64 |
| IN 0x81, CAN | 128 | 512 |
| IN 0x82, serial port notifications | 8 | 32 |
| IN 0x83, serial port data | 128 | 512 |
| IN 0x84, this link | 128 | 512 |
| in use | 578 | 2312 |

With room for one 512-byte packet, the core has nothing more to send once
that packet has gone, until the driver has written the next one into the
FIFO by programmed I/O; an IN request from the host that arrives first is
answered NAK. With room for three, the driver can write packets ahead of
the core. Patch 0002 adds two Kconfig options,
`CONFIG_UDC_STM32_OTG_TXFIFO_DEEP_EP` and `_DEEP_SIZE`, and the image sets
endpoint 0x84 to 1536 bytes (384 words), which puts the FIFOs in use at 834
of the 952 words. Read back over SWD on 0.6.9, its FIFO is 384 words. 0.6.9
also turned on the controller's DMA and four sends in flight, and its
stream rose from 14.3 to 14.6 MB/s on 0.6.7 to 21.1 MB/s; what the deeper
FIFO alone gave was not measured apart.

The endpoint's address comes from the order `mcu/src/main.c` registers the
classes in, so a change there that moves the link off 0x84 leaves the deep
FIFO on another endpoint, or on none.

## Setup and transfer

What a transfer costs whatever it carries, and what each byte it carries
costs, measured by sweeping the bytes a transfer carries with everything
else held. Image 0.6.12 lets a host set, for one `stream`, the bytes a
transfer carries, the transfers in flight, and the USB controller's DMA
burst on the Advanced High-performance Bus (AHB); and, for the `sink`
verbs, the size of the MCU's receive buffers (`docs/PROTOCOL.md`). The
stream's reply adds the MCU's time building frames and its time in
`usb_link_send()`. `cov linksweep` runs the grid through `covlink` and fits
each group's time a transfer, by Linux's clock, as a straight line against
its bytes: the intercept is the fixed cost, the slope the cost a byte. The
runs are in [`docs/MEASURED.md`](../../MEASURED.md), "2026-12-21, image
0.6.12: transfer size swept both ways, each transfer's cost split".

**From the MCU, the frame builder sets the rate.** Building a test frame
costs the MCU 1.64 µs plus 41.9 ns a data byte, about ten processor cycles
a byte, fit over 120 runs: 44 µs for a 1011-byte chunk, a ceiling of 23 MB/s
however the link behaves. The ten cycles are an average from the clock,
not counted instructions. Per chunk the builder fills the data one byte at
a time, a loop of four instructions a byte in the image's disassembly;
copies it twice, word by word; and feeds the frame check's unit a word at
a time. How the ten divide among those was not measured. The 1.64 µs a
frame includes the two timing reads around each step.

With transfers of 2048 bytes or more and two or more in flight, the MCU
spends 85 to 90% of a stream building and 7 to 10% in sends, and the
stream runs at 18 to 20.5 MB/s. So the straight line fitted there, 39 µs
fixed and 39 µs a kibibyte (KiB), is mostly the builder's own cost, and
the link's own rate a byte is not separated by these runs. A stream that
sends frames built once would separate it.

**Image 0.6.13 takes the copies and the byte loops out.** The chunk's
header and data are written straight into the transfer and framed there
(`linkf_encode_in_place()`), so no byte is copied, and the data is filled
16 bytes a pass, each 32-bit word one `UADD8`, which adds four bytes at
once without carries between them. The sink's data is checked the same
way. Building a frame then costs 1.36 µs plus 14.7 ns a data byte, about
3.5 cycles a byte, 16.3 µs for 1011 bytes against 44.0, and the MCU's time
at 1011-byte chunks, 4096-byte transfers and four in flight is 48%
building and 50% in sends: the link, not the builder, now sets that rate,
35.65 MB/s. With 249-byte chunks the builder is 73% again, at 37.45 MB/s,
so a stream of frames built once is still what would give the link's rate
on its own. The selftest at start covers `UADD8` because the selftests on
Linux build the portable path: `UADD8` is an Armv8-M and 32-bit Arm
instruction, and the Linux side is 64-bit. These runs pinned Linux's
reader to core 2, a Cortex-A78C; the 0.6.12 runs were not pinned, so only
the MCU's own times compare across the two
([`docs/MEASURED.md`](../../MEASURED.md), "2026-12-21, image 0.6.13: test
frames built in place, filled and checked a word at a time").

**One transfer in flight.** Each transfer then waits for the one before it,
so its fixed cost shows whole:

| Bytes a transfer | Ends | µs a transfer |
|---|---|---|
| 260 | short | 61 |
| 450 | short | 63 |
| 780 | short | 100 |
| 975 | short | 112 |
| 1820 | short | 125 |
| 512, 1024, 2048 | on a whole packet, then a zero-length packet | 125 |

A transfer that ends on a whole packet took a full 125-microsecond USB
microframe, whatever its length up to 2048 bytes; one that ends short took
61 µs at 260 bytes. With two in flight the times fell to those with four,
within 1% in every row but the two of 512-byte transfers, so a second
transfer in flight hides the fixed cost behind the one before it.

**The DMA burst does not matter here.** Single words, unspecified length,
and bursts of 4, 8 and 16 words gave the same fit within 1.5%, at one and
at four in flight. **Neither does Linux's deep idle** for a stream: with it
held off, every time a transfer moved by 1% or less.

**To the MCU, Linux's deep idle sets the fixed cost.** As shipped, a write
cost 599 to 669 µs fixed, and the fits were loose: R squared 0.87 to 0.94,
the residuals 400 µs root mean square. Two runs of the same setting
differed by up to three times, which is the spread `covlink sink` had shown
since Phase 4. With deep idle held off:

| Receive buffer | Fixed | A KiB | Rate approached | R squared |
|---|---|---|---|---|
| 512 bytes | 110 µs | 105 µs | 9.75 MB/s | 0.998 |
| 4096 bytes | 88 µs | 70.6 µs | 14.5 MB/s | 0.994 |

A write of one 64-byte chunk took 125 to 134 µs, a microframe. The
receive buffer's size moves the cost a byte, not the fixed cost: 512-byte
buffers complete 1.75 more times a KiB than 4096-byte ones and cost 34 µs
more a KiB, about 20 µs a buffer. How the MCU's 70.6 µs a KiB divides
between the controller and the frame reader is not measured: the sink has
no timing of its own on the MCU.

On 0.6.13, checking the sink's data a word at a time, with deep idle held
off: 113 µs fixed and 45.9 µs a KiB into 4096-byte buffers, 21.24 MB/s at
64 chunks of 1011 bytes to a write; 112 µs and 71.8 µs a KiB into 512-byte
ones. As shipped, the fixed cost was 779 to 821 µs.

## Linux drivers

The board's kernel is 6.8. Its `gs_usb` driver learned CANnectivity's own
USB identity in 6.15, and this image uses pid.codes' test identity
1209:0001 anyway, so `board/udev/60-cov-mcu.rules` adds a dynamic
identifier (ID), `1209 0001 ff`, each time the device arrives. A dynamic ID
matches by interface class alone, so `gs_usb` also probes the link
interface; that probe's first vendor request is refused and it logs
`Couldn't send data format (err=-32)` and lets the interface go, which
leaves it free for `cov.usblink` to claim. The rule also makes the device
node group `plugdev`, so the board's user reaches the link without root.

## CAN

Three CAN controllers with flexible data rate (FD), `fdcan1` to `fdcan3`,
on the pins Arduino's own devicetree gives them, appear on Linux as
`can0` to `can2`. `fdcan1` is wired, per Arduino's devicetree, to the
board's one transceiver, whose standby pin is `PI11`; which controller the
schematic routes to that transceiver is an open claim in
`tools/linkgaps.py`. `tools/canloop.py` checks each channel in the
controller's internal loopback, which proves the USB interface and the
three controllers and nothing past their pins.

## Board setup

```
sudo install -m 0644 board/udev/60-cov-mcu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG plugdev arduino
```

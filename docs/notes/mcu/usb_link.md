# Three interfaces to the Linux processor

Phase 4 in [`../../PLAN.md`](../../PLAN.md). The microcontroller unit
(MCU) presents one Universal Serial Bus (USB) device to the Linux processor, at
high speed (480 Mbit/s), with three interfaces. Code:
`mcu/src/usb_link.c`, `mcu/src/main.c`, `tools/usblink.py`,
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

**OUT, Linux to MCU.** Four receive buffers, each one packet (512 bytes)
long, stay queued with the controller. A packet fills a buffer and so
completes a transfer, which means Linux never has to end a write whose
length is a multiple of 512 with a zero-length packet. Filled buffers go
to the main thread, which feeds the frame reader and queues them again; a
reader that falls behind makes the controller answer NAK (not acknowledged)
and Linux wait, so bytes are never dropped.

**IN, MCU to Linux.** Each frame is one transfer. A frame whose length is
a multiple of 512 is followed by a zero-length packet, so Linux's read
completes at the frame's end instead of waiting for more.

## One transfer in flight

The link keeps one IN transfer in flight, not eight, because of how Zephyr
v4.5.0's STM32 driver (`drivers/usb/udc/udc_stm32.c`) finishes one:

1. `handle_msg_data_in()`, on the driver's thread, marks the endpoint not
   busy, then removes the finished buffer from the head of its queue.
2. `udc_stm32_ep_enqueue()` starts a newly queued buffer at once whenever
   the endpoint is not busy.
3. A buffer queued between those two steps is therefore started while the
   finished one is still at the head. If the finished one carries the
   zero-length-packet flag, step 1 continues by starting a zero-length send
   on the endpoint that is now sending the new buffer.

What the hardware abstraction layer does with that second send was not
traced. What was measured: with eight in flight, streams of 1024-byte
frames, which need the zero-length packet, stopped for good partway, the
first eight transfers queued and never completed; it happened in two of
eleven such runs and never with smaller frames. With one in flight, the
next buffer is queued only after the stack has handed the last one back,
which happens after step 1 has removed it. Five rounds of 20000 such frames
then passed with none lost.

A stream that cannot get a send slot within a second now ends there and
says so, instead of waiting out every remaining chunk.

## Linux drivers

The board's kernel is 6.8. Its `gs_usb` driver learned CANnectivity's own
USB identity in 6.15, and this image uses pid.codes' test identity
1209:0001 anyway, so `board/udev/60-cov-mcu.rules` adds a dynamic
identifier (ID), `1209 0001 ff`, each time the device arrives. A dynamic ID
matches by interface class alone, so `gs_usb` also probes the link
interface; that probe's first vendor request is refused and it logs
`Couldn't send data format (err=-32)` and lets the interface go, which
leaves it free for `usblink.py` to claim. The rule also makes the device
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

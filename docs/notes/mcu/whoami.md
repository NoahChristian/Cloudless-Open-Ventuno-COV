<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The own image: `whoami` over USB

`mcu/src/main.c`. Phase 3's first image: one verb, served over one USB
serial port, and nothing else.

## The port

The MCU presents a USB communications device class, abstract control
model (CDC-ACM) port to the Linux processor, as Arduino's image does, but
with pid.codes' test identity, 1209:0001, which that registry sets aside
for devices that are not distributed. `cov mcuwhoami` finds the port
by that identity in `/sys`, so it never opens Arduino's Bridge port by
mistake.

**The Arduino router must be stopped while this image runs.** It opens
`/dev/ttyACM0` by name, and this image's port takes that name. See
`docs/notes/mcu/flash.md`, "Own images".

## The request path

Each request is one linkframe frame (`shared/linkframe.h`), type 0x83,
carrying the verb and a sequence number. `shared/linkverb.c` answers with
type 0x04: the same verb and sequence, a status byte, then the report.
`shared/whoami_app.c` fills in the report; the vendored whoami core formats
it.

**Receive in the callback, parse in a thread.** Zephyr's CDC-ACM driver
runs the serial callback from its work queue. The callback only moves
bytes: received bytes into a ring for the main thread, and queued reply
bytes out of a second ring into the driver. Parsing, the verb and the reply
all run in the main thread. A 50 ms gap with no bytes ends a partial frame.

**`ring_buf_get()` is never given NULL.** In this Zephyr, a NULL
destination discards bytes only when `CONFIG_RING_BUFFER` is set, a symbol
the build marks deprecated. Without it the bytes are copied to address 0.
The first build did that, and faulted on its first reply; how it was found
is in `docs/MEASURED.md`.

## The report

`appid` carries the registered token `ventunoq-mcu-whoami` and the
version from `mcu/VERSION`. `core clock` is the device tree's 240 MHz.
`restart` is read once at start from the chip's reset flags, then cleared,
so the next restart reports its own cause. `link` names the port.

## Debug over SWD without a reset

`CONFIG_STM32_ENABLE_DEBUG_SLEEP_STOP` keeps the debug port alive while the
image waits for interrupts, so Linux can attach with OpenOCD, halt, read
state and resume, without resetting the image it is looking at.

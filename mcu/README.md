<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Microcontroller firmware

The Ventuno Q microcontroller's own image: one Zephyr application for the
STM32H5F5, on the board definition in `boards/cov/ventunoq_mcu/` (upstream
Zephyr has none for this board). Phases 3 and 4 in `docs/PLAN.md`.

It is one USB device to the Linux processor with three interfaces: CAN
through CANnectivity, a serial port, and this project's bulk link
(`src/usb_link.c`). The serial port and the bulk link answer the same
verbs: `whoami`, whose report carries the registered appid token
`ventunoq-mcu-whoami`; `page`, which renders a template in `pages/` with
the image's own values for `cov pageproxy` to serve over HTTP; and
the test verbs `echo`, `stream` and `sinkstat`. On the bulk link it also
answers `pend`, `take` and `hsstat`, behind three handshake lines
(`src/handshake.c`), and `acq`, which streams the analog-to-digital
converter on A0 (`src/acq_run.c`). It also does the stock firmware's board
duties for Linux (`src/sysutil.c`): the fan and light controllers Linux
expects on its inter-integrated circuit (I2C) bus, and the power button.

- How it is built, signed and flashed: `QUICKSTART.md`, "The
  microcontroller's own image".
- How the image works: `docs/notes/mcu/whoami.md`; its pages,
  `docs/notes/mcu/page.md`; its USB interfaces,
  `docs/notes/mcu/usb_link.md`; the USB controller's own direct memory
  access (DMA) engine, off and why, `docs/notes/mcu/usb_dma.md`; the frame
  check in the cyclic redundancy check (CRC) unit,
  `docs/notes/shared/linkframe.md`; its handshake lines,
  `docs/notes/mcu/handshake.md`; its acquisition,
  `docs/notes/mcu/acq_run.md`; its board duties,
  `docs/notes/mcu/sysutil.md`.
- The board definition and where each value came from:
  `docs/notes/mcu/board.md`.

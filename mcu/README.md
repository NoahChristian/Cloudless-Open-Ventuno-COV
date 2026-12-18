# Microcontroller firmware

The Ventuno Q microcontroller's own image: one Zephyr application for the
STM32H5F5, on the board definition in `boards/cov/ventunoq_mcu/` (upstream
Zephyr has none for this board). Phases 3 and 4 in `docs/PLAN.md`.

It is one USB device to the Linux processor with three interfaces: CAN
through CANnectivity, a serial port, and this project's bulk link
(`src/usb_link.c`). The serial port and the bulk link answer the same
verbs: `whoami`, whose report carries the registered appid token
`ventunoq-mcu-whoami`; `page`, which renders a template in `pages/` with
the image's own values for `tools/pageproxy.py` to serve over HTTP; and
the test verbs `echo`, `stream` and `sinkstat`.

- How it is built, signed and flashed: `QUICKSTART.md`, "The
  microcontroller's own image".
- How the image works: `docs/notes/mcu/whoami.md`; its pages,
  `docs/notes/mcu/page.md`; its USB interfaces,
  `docs/notes/mcu/usb_link.md`.
- The board definition and where each value came from:
  `docs/notes/mcu/board.md`.

# Microcontroller firmware

The Ventuno Q microcontroller's own image: one Zephyr application for the
STM32H5F5, on the board definition in `boards/cov/ventunoq_mcu/` (upstream
Zephyr has none for this board). Phase 3 in `docs/PLAN.md`.

It answers two verbs over a USB serial port to the Linux processor:
`whoami`, whose report carries the registered appid token
`ventunoq-mcu-whoami`, and `page`, which renders a template in `pages/`
with the image's own values for `tools/pageproxy.py` to serve over HTTP.

- How it is built, signed and flashed: `QUICKSTART.md`, "The
  microcontroller's own image".
- How the image works: `docs/notes/mcu/whoami.md`; its pages,
  `docs/notes/mcu/page.md`.
- The board definition and where each value came from:
  `docs/notes/mcu/board.md`.

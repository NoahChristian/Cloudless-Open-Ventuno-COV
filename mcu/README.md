# Microcontroller firmware

The Ventuno Q microcontroller's own image: one Zephyr application for the
STM32H5F5, on the board definition in `boards/cov/ventunoq_mcu/` (upstream
Zephyr has none for this board). Phase 3 in `docs/PLAN.md`.

It answers `whoami` over a USB serial port to the Linux processor and
nothing else yet. The report carries the registered appid token
`ventunoq-mcu-whoami`.

- How it is built, signed and flashed: `QUICKSTART.md`, "The
  microcontroller's own image".
- How the image works: `docs/notes/mcu/whoami.md`.
- The board definition and where each value came from:
  `docs/notes/mcu/board.md`.

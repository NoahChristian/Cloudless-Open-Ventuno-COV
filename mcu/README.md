# Microcontroller firmware

Empty until Phase 3 (see `docs/PLAN.md`). The first image here answers
`whoami` over its transport and nothing else.

One Zephyr application, built for two boards:

- UNO Q: the upstream `arduino_uno_q` board.
- Ventuno Q: a board definition this project writes under `boards/`, since
  upstream Zephyr has none yet.

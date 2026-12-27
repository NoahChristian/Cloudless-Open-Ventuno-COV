<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Bridge to the microcontroller: how the stock numbers were taken

The 2026-12-18 entry in [`MEASURED.md`](../../MEASURED.md) times stock
Bridge calls that reach the microcontroller unit (MCU) of the Ventuno Q.
This note says how the MCU side was built, written and put back, so the
run can be repeated.

## Building the sketch with the board's own core

`bench/bridge_echo/bridge_echo.ino` is built with exactly the Arduino core
the board ships, `arduino:zephyr` `0.56.3-0.head.monza-1.0.1.62+fcf3e1ab`,
and exactly the Bridge libraries the board ships. Both come off the board:

- The core's package index is
  `/home/arduino/.arduino15/package_zephyr_staging_index.json`. It lists the
  core's archive and its tools, `arm-zephyr-eabi` 0.16.8 among them, for
  Windows as well as Linux. Pointing `arduino-cli` at a copy of that file
  installs the same core on a personal computer (PC).
- The libraries are in `/home/arduino/.arduino15/internal/`, one folder per
  library and version: `Arduino_RouterBridge` 0.4.3, `Arduino_RPClite`
  0.3.0, `MsgPack` 0.4.2, `DebugLog` 0.8.4, `ArxContainer` 0.7.0 and
  `ArxTypeTraits` 0.3.2 are the ones the sketch pulls in. They were copied
  to the build's user library folder unchanged.

```
arduino-cli --config-file <config> core install "arduino:zephyr@0.56.3-0.head.monza-1.0.1.62+fcf3e1ab"
arduino-cli --config-file <config> compile -b arduino:zephyr:ventunoq --build-path <build> bench/bridge_echo
```

The upload image is `<build>/bridge_echo.ino.elf-zsk.bin`, the extension
the core's upload recipe names.

**On Windows, keep the data folder's path short.** The core's headers sit
deep enough that a data folder in a long temporary path pushes
`m-profile/cmsis_gcc_m.h` past the 260-character path limit, and the build
fails with that header "not found" while it is on disk. A data folder of
about 25 characters built cleanly.

The core's bootloader image matched the one the board ships, by SHA-256,
which is what lets the next step leave the bootloader alone.

## Writing only the sketch region

`bench/bridge_echo/sketchflash.cfg` runs on the board with the stock
OpenOCD and adapter file, the way the stock upload does. It first checks
the chip's bootloader against the shipped image and stops, writing
nothing, if they differ; then it writes the sketch image at 0x08100000,
verifies it, and restarts the MCU.

```
/opt/openocd/bin/openocd -f /opt/openocd/openocd_gpiod.cfg \
    -c "set bootloader <core>/firmwares/zephyr-arduino_ventuno_q_stm32h5f5xx.elf; set sketch sketch.bin" \
    -f sketchflash.cfg
```

OpenOCD prints `Translation from khz to adapter speed not implemented`
during the final reset. The general-purpose input/output (GPIO) adapter
has no clock to set; the reset still happens, and the router reopens
`/dev/ttyACM0` a few seconds later.

## The integer encoding the MCU accepts

The sketch's `cov_mcu_run(uint32_t, uint32_t, uint32_t)` refused every
call whose arguments included a value from 0 to 127, with
`Wrong type parameter in position: N` naming exactly those arguments.
MessagePack sends such values in its one-byte form (positive fixint).
The same calls with every argument sent as MessagePack uint 32 were
accepted, and the router passed that encoding through unchanged.
`tools/bridgebench.py` therefore sends those three arguments with its
`U32` type. Why the library refuses the short form was not established;
its unsigned-integer check, read in `MsgPack` 0.4.2, appears to accept it.

The Linux-to-MCU echo takes a binary argument and returned every payload
intact; the refusal was seen only with integer parameters.

## Putting the factory sketch back

The factory sketch is bytes 0x100000 to 0x116000 of the 2026-12-17 flash
backup (`bank0.bin`), 90,112 bytes; everything above it in that bank is
erased. It is written back with the same `sketchflash.cfg`, and then
`tools/mcuread.py` reads the whole flash again. On 2026-12-18 that read
gave the same SHA-256 for the bank as the original backup, so the MCU was
returned byte for byte to how it shipped.

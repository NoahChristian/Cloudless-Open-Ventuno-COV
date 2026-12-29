<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on the board duties

## What is where

| Path | What |
|---|---|
| `include/board_duties.h` | the public header: a call to start, a call for the state |
| `src/core/` | the portable part, with no Zephyr header |
| `src/board_duties.c`, `src/hw_*.c` | the Zephyr part |
| the board's devicetree, `../dts/bindings/board-duties.yaml` | the pins and timers |
| `tests/run.sh` | runs the selftest, then breaks the code in 68 ways and requires a failure each time |

The microcontroller unit (MCU) needs these from the rest of the firmware:

- Call `board_duties_start()` first in `main()`. Until then the fan is held off and the
  lights are dark, also after a reset of the MCU alone.
- Leave general purpose direct memory access controller 2 (GPDMA2), and timers 3, 14 and
  16, alone. The build stops if GPDMA2 is enabled in the devicetree.
- Interrupt line 13 must stay with `PK13`.
- Set `CONFIG_BOARD_DUTIES_KEEP_POWER=n` for an image that restarts the board.

## Unclear or wrong in `docs/notes/mcu/board-duties-spec.md`

| Where | What | What was done |
|---|---|---|
| Cutting the power | The page given for the pull-up, 218, is about the reset pin. The figure for `PK11` is in table 58, and is the same: 30, 40 and 50 kΩ | the value stands |
| Fan register 0xEF | Table 6-1 gives 0xF8 at power-on; the register's own description has all bits 0 | 0xF8, as the specification names the table |
| Fan register 0xFC | Table 6-1 gives 0x00; by its description a chip at address 0x2f would read 0x08 | 0x00, for the same reason |
| Light registers 0x00, 0x01 | Whether bits 7 to 5 of mode 1 follow the last control byte is not said; bits 7 and 6 of mode 2 are read only in the data sheet | mode 1 always reads 100 there; mode 2 reads 00 there |
| Light registers 0x18 to 0x1B | Bit 0 is read only in the data sheet; the specification says to return what is written | returned as written |
| Control bytes with 001, 010, 011 on top | Reserved in the data sheet, not in the specification | the number stays, as with 000 |
| Brightness 255 | The chip lights 99.6% of the time | fully on: see below |
| The button within 20 ms | A button that bounces for longer than about 15 ms cannot be both followed and debounced | debouncing wins |
| Sign of life, the first write | Setting only the register number, as before a read, is not said to be a write or not; nor is a byte for registers 0x1C to 0x1F, which do not exist | neither ends it; only a byte stored in a register does |
| Sign of life, a reset that finds no good saved copy | "Use the power-on values" would show the light; "a reset alone neither starts it again" would not | it stays dark, as Linux may be running |

## Choices

- **Dimming.** Timer 3 runs at 250 cycles of 255 steps a second. Its four compare channels
  each make one GPDMA2 channel copy one word to one port's bit set and reset register. A
  word names only the lights' pins. With 255 steps, brightness 255 is fully on, so a
  light at 255 needs no timer. The steps stay linear.
- **Group dimming** multiplies: brightness × group / 256, rounded. At the power-on group
  value of 255, a line at 255 therefore shows 254, and the timer runs.
- **A blink** starts lit when it is turned on or its period changes. It is timed by the kernel.
- **`PK11`** goes high only through its pull-up: at most 3.3 V / 30 kΩ = 0.11 mA. The time
  constant is 30 to 50 ms, so the power goes within about a quarter of a second.
- **The fan's pin** is set low before the kernel starts. The timer runs before it gets the
  pin, so the pin is never left floating between.
- **Linux's writes** are gathered for 3 ms, then shown and saved. A reset within those 3 ms
  loses them, and if they were the first to the lights, the sign of life shows again.
- **The saved copy** is two slots written in turn, each with a sequence number and a 32-bit
  checksum, from byte 1024 of the backup memory. When the power came on both are cleared.
- **The sign of life** runs the dimming timer and GPDMA2 from the start until Linux first
  writes, and for good if Linux never does. If dimming did not start, 25 of 255 is shown as
  dark, so there is no sign of life. In the dark half of the button's and the supply's blinks,
  light 0 is dark and not dim white. The state names it in `lights_shown_by`.
- **What is saved for it** is that Linux has *not* yet written. A copy saved by an earlier
  image has a 0 there, so flashing over one does not show the light while Linux is running.
- **The fan's speed** is measured every 0.5 s, from last pulse to last pulse. Half a second
  without a pulse is a stopped fan. The edges setting in register 0x32 has no effect.
- **A slow fan** whose count would be over 8000 shows 8000, 0xFA00; `fan_rpm` in the state
  has the true speed. Two cases still read 0xFFF8 while the fan turns: below 60 revolutions
  a minute, where pulses are more than 0.5 s apart, and for up to about a second after the
  MCU starts or the fan starts to turn, until there is a first measurement.
- **The quiet speed** is 51 of 255, which is 20%.
- **In the build that keeps the power,** the lights stay red after 10 s until the button is
  let go. Each press is recorded once; the state holds the count and the last one.
- **A part that does not start** sets a bit in `faults`, and the others run without it.
- **Dimming interrupts** are taken only if a GPDMA2 channel reports an error, so the count
  should stay 0. After an error the channels are set up again within 0.5 s.

## Interrupt length and processor load

Worked out from the machine code, not measured. At 240 MHz, 5 µs is 1200 cycles.

- **Dimming, steady:** no interrupts and no processor time. GPDMA2 copies
  255 × 250 × 4 = 255,000 words a second, a read and a write each, which is about 0.2% of
  the bus cycles.
- **Dimming, changing:** a change rewrites only the steps between the old level and the new.
  The worst case, all 12 lines from 0 to 255, is 12 × 255 steps at about 10 cycles: about
  130 µs, in a thread. The fastest blink, 48 changes a second, then costs about 0.6%.
  Linux changing all levels fully more than about 75 times a second would pass 1%.
- **The longest interrupt** is the first byte of a write from Linux: about 400 instructions
  through the bus driver, this code and the kernel's timer queue. At 2 cycles each that is
  about 3.3 µs. This is the figure with the least margin, so measure it first.
- **The other interrupts** are shorter: a fan pulse is about 30 instructions, and the button
  goes through the same kernel calls as above without the bus driver.
- **Locked out:** this code locks interrupts for 13 instructions to read the pulse count, and
  for about 10 to cut the power. The kernel's own locks come on top.

GPDMA2's channels have the lowest priority there is, but that ranks them only among
themselves. Between GPDMA1 and GPDMA2 the bus decides. The load above is why this should
not matter; watch for it when the converter streams.

## Not tested

Nothing has run on the board or on ST's kit. The selftest covers the portable part; the
Zephyr part is only known to compile, with the option for the power on and off. The machine
code was read to see that the default image never takes `PK11` high. To check on the board:

1. `PG15` and `PK11` in start-up and in a reset, with an oscilloscope.
2. The gate of Q7A when the power is cut, and that the board comes back.
3. Dimming: GPDMA2 going around its table by itself. It is set up as Zephyr's driver does it
   for a repeating transfer, but ST's reference manual was not available.
4. Both bus addresses, single and block reads, and the bus when `VDDIO2` appears after the MCU
   has started. Adding the second address stops the bus for a moment, at start only.
5. `VDDIO2RDY` with the supply missing.
6. The backup memory after a reset, after a flash, and after the power was off.
7. The fan: 26 kHz, two pulses a revolution, and that the fallback starts the fan at 20%.
8. Interrupt lengths, the processor load, and flicker while the converter streams.

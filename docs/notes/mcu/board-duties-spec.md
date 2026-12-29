<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Board duties: a specification for a new implementation

The microcontroller unit (MCU) does three jobs for the board's Linux side: it
answers as a fan controller and a light controller, and it handles the power
button. This says what the jobs are, so that they can be written again without
reference to any existing implementation.

## Rules for whoever writes the code

- Work from this file, the documents in "Sources", and Zephyr v4.5.0's own
  documentation, headers and samples.
- Do not open Arduino's firmware or core source, any existing implementation of
  these duties in this repository or its history, or the Linux drivers for the
  two chips, which are under the GNU General Public License (GPL).
- Choose your own names, structure and order of work. Nothing here prescribes
  them. Where the order matters, the requirement says so and why.
- If something needed is missing, ask. Do not look it up in those places.

This file was written by someone who has read Arduino's source. So every fact
below has a source that is not that code, with one exception, marked where it
stands. It says what the board must do and
nothing about how any existing firmware does it.

## Sources

| Mark | Source |
|---|---|
| S | Arduino's published schematic, ABX00181 V1.0, by sheet of the Portable Document Format (PDF) file |
| F | Microchip's EMC2301/2/3/5 data sheet, DS20006532A |
| L | NXP's PCA9635 data sheet, revision 7.1, 27 July 2021 |
| H | ST's STM32H5F5 header files in `hal_stm32`, as Zephyr pins it |
| M | ST's data sheet for the STM32H5F5, DS14972 Rev 1 |
| O | Seen on the board by its owner |
| B | Read on the board from Linux, kernel `6.8.0-1096-qcom`: the device tree and `/sys` |
| Z | Zephyr v4.5.0 |
| D | A decision made for this project |

## Pins

| Pin | Net | Use | Source |
|---|---|---|---|
| `PB8`, `PB9` | `I2C1_1V8` clock and data | inter-integrated circuit (I2C) bus 1; the MCU is the target, Linux the controller | S 12 |
| `PG15` | `FAN_PWM`, timer 16 channel 1 | the fan's pulse-width modulation (PWM) input, through a buffer that does not invert | S 11, 66 |
| `PA7` | `FAN_TACH`, timer 14 channel 1 | the fan's speed signal, pulled up on the board | S 11, 66 |
| `PK13` | `VERTICAL`, the power button | pressing it connects the pin to ground; no pull-up is fitted on the board, so the MCU supplies one | S 1, 65 |
| `PG9` | `MD_GPIO_69` | tells Linux the button is pressed | S 1, 11 |
| `PK11` | the gate of Q7A | high turns the board's 3.3 V supply off | S 1, 50 |
| `PK10` | `FORCE_BOOT_3V3` | **never drive it**: high forces the processor into its Universal Serial Bus (USB) boot mode | S 1 |

The lights are common-anode to 3.3 V, so a line is lit when it is **low**
(S 16):

| Light | Red | Green | Blue |
|---|---|---|---|
| 0 | `PG3` | `PG6` | `PK2` |
| 1 | `PG4` | `PD10` | `PK1` |
| 2 | `PD11` | `PG5` | `PK0` |
| 3 | `PG2` | `PG8` | `PC6` |

## The two controllers

Linux expects a `microchip,emc2305` at 0x2f and an `nxp,pca9635` at 0x22 (B).
**Neither chip is on the board:** the fan and the lights are wired to the MCU
(S 14, 66), which answers in their place.
When two things want the lights, the power button comes first, then the
processor-supply signal, then Linux, and last the sign of life while the board
starts. Linux's writes are kept meanwhile, and show when the others are done.

Each is a set of one-byte registers. A write gives a register number and then
bytes; a read continues from the number last given.

- Linux's writes are kept and read back unchanged, except in registers that are
  read only or that the chip does not have.
- A write takes effect within 10 ms (D).
- The two answer independently: a fault in one job does not stop the other (D).

### The fan controller, 0x2f

| Register | Meaning | Value at power-on | Source |
|---|---|---|---|
| 0x30 | fan 1 drive, 0 to 255 for 0 to 100% | 0, off | F |
| 0x32 | fan 1 configuration | 0x2B: range multiplier 2, five edges | F |
| 0x38 | fan 1 minimum drive | 0x66 | F |
| 0x3E, 0x3F | fan 1 speed, high and low byte; read only | 0xFF, 0xF8 | F |
| 0x40, 0x50, 0x60, 0x70 | drives of fans 2 to 5, which do not exist | 0 | F |
| 0x48, 0x58, 0x68, 0x78 | their minimum drives | 0x66 | F |
| 0x4E, 0x5E, 0x6E, 0x7E and the byte after each | their speeds; read only, never change | 0xFF, 0xF8 | F |
| 0xFD | product; read only | 0x34 | F |
| 0xFE | manufacturer; read only | 0x5D | F |
| others | | the data sheet's default, table 6-1 | F |

**Registers the chip does not have** read 0x00, and writes to them are ignored
(F, section 6.1). Status registers 0x24 to 0x27 read 0. The lock register and
the ones for closed-loop control, polarity, output type and frequency are kept
and returned, and do nothing (D).

**Drive.** The duty cycle on `PG15` is register 0x30 over 255, at 26 kHz, the
chip's default (F).

**When the MCU does not drive `PG15`,** a 10 kΩ resistor pulls the fan's input to
full speed (S 66). That includes a reset and the time before this code runs. So
drive it low as early in start-up as Zephyr allows.

**Speed.** The registers hold a 13-bit count. For a fan turning
at a given number of revolutions per minute (RPM):

$$\text{count} = \frac{3932160 \times m}{\text{RPM}}$$

where $m$ is the range multiplier in register 0x32, 2 at power-on (F, equation
4-3). The high byte is the count divided by 32; the low byte is the remaining five
bits, shifted left by 3. A stopped
fan reads 0xFFF8. **A fan that turns, but so slowly that the count would be over
8000, reads as 8000,** which is 0xFA00, so that Linux does not take it for
stopped (D). With range multiplier 2 that is 983 RPM. Linux showed 0 for turning
fans meant to read as 8190, and showed the right speed at a count of 8091 (O). The state the rest of the
firmware reads has the true speed.
Take the fan as giving two pulses a revolution, and keep that number in one
place, because it is not confirmed. Update it at least
once a second (D). The two bytes must come from the same measurement.

### The light controller, 0x22

All of this is from the chip's data sheet (L) unless marked. The board uses
lines 0 to 11 of its 16.

**The first byte of a write is not only a register number.** Its low five bits
are the register. Its top three bits say how the number moves on after each
byte (table 4): 000, it stays; 100, through all registers, 0x1B back to 0x00;
101, brightness only, 0x11 back to 0x02; 110, group registers only, 0x13 back
to 0x12; 111, 0x02 to 0x13. Registers 0x1C to 0x1F do not exist: ignore
writes to them and return 0.

| Register | Meaning | Value at power-on |
|---|---|---|
| 0x00 | mode 1. Bits 7 to 5 are read only; bit 4 is sleep: while it is 1 no light can be lit | 0x91 |
| 0x01 | mode 2. Bit 5: 0, the group dims; 1, the group blinks. Bits 0 to 4 set how the chip's own outputs are wired: keep and return them, with no effect (D) | 0x05 |
| 0x02 to 0x11 | brightness of each line, 0 to 255 in linear steps | 0 |
| 0x12 | group brightness, or the part of each blink that is lit, out of 256 | 0xFF |
| 0x13 | group blink period: (value + 1) / 24 s, from 41 ms to 10.7 s | 0 |
| 0x14 to 0x17 | two bits a line, four lines a register, lowest line in the lowest bits | 0 |
| 0x18 to 0x1B | the chip's other addresses. Keep and return what is written; do not answer at them, nor at the software-reset address 0x03 (D) | 0xE2, 0xE4, 0xE8, 0xE0 |

The two bits: 0, off; 1, fully on; 2, that line's brightness; 3, that line's
brightness and the group's dimming or blinking.

Line numbers go red, green, blue for light 0, then light 1, and so on (B).

**Dimming (D).** The microcontroller switches the pins itself; the chip's
frequencies need not be copied.

- All 256 steps on all 12 lines at once, so every color can be mixed. The
  steps are linear, as the chip's are; matching how bright the three colors
  look is left to whoever sets them.
- Repeated at least 200 times a second, with no flicker to the eye, including
  while the converter streams or the link is busy.
- **Nothing is spent when nothing is dimmed:** with every line off or fully on,
  no timer runs and no interrupt is taken for the lights.
- Change only the bits of these 12 lines; other pins of the same ports are in use.
- GPDMA2 and every timer but 6 and 7 are free. If GPDMA2 is used, give it the
  lowest priority: GPDMA1 carries the converter's data (D).
- It must not cost the firmware's main job, which is streaming converter data.
  With all 12 lines dimmed to different levels: no interrupt longer than 5 µs,
  and no more than 1% of the processor in all, at 240 MHz (D). Say in the notes
  how both were worked out. They are measured on the board later.

**A sign of life while the board starts (D).** The fan is off and Linux takes
about a minute, so without it the board looks dead.

- From power-on until Linux first writes to the light controller, light 0 shows a
  steady dim white: red, green and blue each at 25 of 255. The others stay off.
- That first write, to any register, ends it for good until the next power-on.
  From then on the lights show what Linux set.
- The button's countdown and the red blink for a missing 1.8 V supply come before
  it. It returns when they end, if Linux has still not written.
- Setting only the register number does not end it, nor does a write to a
  register that does not exist. A reset of the MCU alone that finds no good stored
  copy leaves it dark.
- It does not change what the registers read. A reset of the MCU alone neither
  starts it again nor ends it early.

## Settings that survive a reset

- Fan drive, all light registers, and whether Linux has written the fan's drive
  and the light controller since power-on, survive a reset of the MCU. So flashing new firmware changes
  the fan and the lights only while the MCU is stopped (D).
- All of the fan controller's writable registers are kept the same way, not only
  the drive (D).
- At power-on, or when the stored copy fails its check, use the power-on values
  above. The check is a checksum over the stored bytes, in a layout of this
  project's own (D). A good checksum does not prove the power stayed on, so look
  at the reset flags as well.
- **The reset flags** (B): power coming on reads as brown-out and reset pin
  together; a reset by Linux, or a flash, reads as reset pin alone. So brown-out means the power came on, and
  any other cause without it means it did not. Nothing runs
  before this firmware. Its `main()` reads the flags and then clears them, so
  read them in start-up, before `main()`, and do not clear them.
- Whether the 5-minute fallback below is running survives a reset too (D).
- Store them in the backup memory, 4096 bytes at 0x40036400 (Z). **Keep out of
  its first 1024 bytes:** other firmware for this board uses them. This is the
  exception: it is known from reading that firmware.
- On this processor that address range faults on an access not aligned to its
  size, unless the memory protection unit (MPU) maps it as normal memory (Z).

## The power button

**Which one it is.** The board has two buttons. This is the one in the plane of
the board, near the UNO shield marking. The other, marked `USER`, goes straight
to Linux and has nothing to do with the MCU. The names elsewhere mislead: the
schematic calls the power button `VERTICAL`, and Linux gives the name
`vertical-button` to `USER`. Found by pressing each once and reading Linux's key
events: the first gave the sleep key, the second the home key (O, B).


- While `PK13` is low, `PG9` is high; otherwise low. Linux sees `PG9` as a
  key that is active high (B). Follow a change within 20 ms, and ignore
  bounces shorter than 5 ms (D).
- **Held for 10 s, the board restarts** (D). The lights count it down:

  | Time held | Lights |
  |---|---|
  | 0 to 9 s | light 0 blinks yellow, red and green together, once a second, lit first; the others stay as Linux set them |
  | 9 to 10 s | all four steady red |
  | 10 s, still held | the board restarts |

  Letting go at any time before 10 s cancels it and puts the lights back as
  Linux set them. A short press therefore shows one brief yellow flash.
- These lights show even when the light controller is asleep, and at full
  brightness.
- **Only a press that began after the button was seen released counts.** A button
  that is already down when the MCU starts, or is stuck, never restarts the
  board.
- To restart, take `PK11` high and keep it so. See "Cutting the power".
- Interrupt line 13 is shared by every pin numbered 13, and `PK13` needs it.
  The handshake uses `PG10`, `PG12` and `PG14`; do not touch them.

## Cutting the power

**The circuit** (S 1). `PK11` charges the gate of Q7A through a Schottky diode.
The gate has 1 µF and 5.6 MΩ to ground, and Q7A turns the 3.3 V supply off, and
the MCU with it. So:

- **A high level cannot be taken back.** The diode stops the pin from
  discharging the gate. That takes the 5.6 MΩ: about 6 s from 3 V to 1 V.
- **A pulse is enough.** Nothing at start-up, in a reset, or while pins are being
  set up may take `PK11` high for even a moment.
- Keep the charging current below 10 mA (D). The pin's own pull-up is suitable:
  30 to 50 kΩ, 40 kΩ typical (M). A pin may source 20 mA at most (M).

**No restart in the first 120 s (D).** For 120 s after the MCU starts, `PK11`
stays low whatever happens, and the button's lights do not count down. This
leaves time to reach a faulty board through Linux and put it right. The button
still reaches Linux. A press that began in that time never counts, however long
it is held.

## When the fan runs

- **Off from power-on until Linux sets it** (D), apart from the moment before
  `PG15` is driven. The processor stays cool while it starts, and the fan is a
  distraction.
- After that the fan does what Linux asks, 0 included. Linux turns it off below
  35 °C and on from 38 °C (B).
- After a reset of the MCU alone, it goes back to what Linux last set.
- **If Linux never takes over:** when the processor's supply has been present for
  5 minutes and Linux has not written the drive since power-on, run the fan at
  the quiet speed below (D). Linux may be up without its fan driver.
- During that fallback, register 0x30 still reads what Linux would expect, 0. The
  true drive is in the state the rest of the firmware reads (D).
- If the supply goes away before Linux has written, the 5 minutes begin again when
  it returns (D).
- A 0 that Linux wrote is obeyed for as long as it stands. The MCU cannot tell a
  cool processor from a stopped Linux; the processor protects itself.
- The fan's 5 V comes on only when the processor asks for it (S 1, 50), so with
  the processor down no drive turns the fan.
- **The quiet speed** is 20% (D). At 20% the fan started from rest ten times in
  ten, and held the processor at 39 °C with all cores busy in a room at 21 °C (B).

## When the processor does not start

**What was seen (O).** Powered at 24 V the board always starts. With only a USB
data cable at 5 V, and no USB Power Delivery, two
lights blink red and the board turns itself off and on again.

**Why it can be noticed.** The processor's module makes a 1.8 V supply, and the
MCU's lines to Linux run from it, at the MCU's `VDDIO2` pin (S 12). With the
MCU running and that supply missing, the module has not come up.

**How to notice it.** The MCU has its own monitor for `VDDIO2`, with a threshold
near 0.9 V: the flag `VDDIO2RDY` in the power controller's register `PWR_VMSR`
(H). Read `PWR_VMSR`
itself: in the version of ST's library pinned here,
`LL_PWR_IsActiveFlag_VDDIO2()` reads a different register, `PWR_VMCR` (H).

**What to do (D).**

- Give the supply 2 s to appear after the MCU starts. If it does, carry on as
  normal, with nothing shown for it.
- If it does not, blink light 0 red once a second until it does.
- Once it has been seen, show nothing if it goes away again: Linux may have been
  shut down on purpose.
- **Do not restart the board for this.** A limit on restarts needs a count that
  outlasts the loss of power, and whether anything on this board does is not
  known. Without it, a weak supply would restart the board forever.

## A build that cannot cut the power

A build option, on by default, makes the image record that it would have taken
`PK11` high, with the reason and the time, and leaves the pin low. The record is
readable from Linux. With the option off, it takes the pin high.

## What the rest of the firmware can read

One struct, filled by a call, is enough: the rest of the firmware passes it to
Linux. It holds the state of all of the above, the record of restarts not carried
out, and two counts for testing: pulses seen from the
fan, and interrupts taken for dimming. Both only ever count up.

## What to deliver

1. The register and button logic in portable C with no Zephyr calls, and a
   selftest for it that runs on a computer.
2. The Zephyr part that connects it to the pins, and its devicetree nodes.
3. A note on anything here that proved wrong or unclear.

All of it under the MIT License, in the style the prompt gives.

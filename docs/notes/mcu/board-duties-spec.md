<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Board duties: a specification for a new implementation

**Draft for review. No code is written from it until it is approved.**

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
below has a source that is not that code. It says what the board must do and
nothing about how any existing firmware does it.

## Sources

| Mark | Source |
|---|---|
| S | Arduino's published schematic, ABX00181 V1.0, by sheet of the Portable Document Format (PDF) file |
| F | Microchip's EMC2301/2/3/5 data sheet, DS20006532A |
| L | NXP's PCA9635 data sheet, revision 7.1, 27 July 2021 |
| H | ST's STM32H5F5 header files in `hal_stm32`, as Zephyr pins it |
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
Each is a set of one-byte registers. A write gives a register number and then
bytes; a read continues from the number last given.

- Linux's writes are kept and read back unchanged, except in the read-only
  registers named below.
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

**Drive.** The duty cycle on `PG15` is register 0x30 over 255. The frequency is
26 kHz: the chip's default (F), and the 26 microseconds in Linux's device tree
(B).

**Speed.** The registers hold a 13-bit count. For a fan turning
at a given number of revolutions per minute (RPM):

$$\text{COUNT} = \frac{3932160 \times m}{\text{RPM}}$$

where $m$ is the range multiplier in register 0x32, 2 at power-on (F, equation
4-3). The high byte is COUNT divided by 32; the low byte is the remaining five
bits, shifted left by 3. A stopped fan, or a count over 8191, reads 0xFFF8.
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
to 0x12; 111, 0x02 to 0x13. Registers 0x1C to 0x1F do not exist and are not
acknowledged.

| Register | Meaning | Value at power-on |
|---|---|---|
| 0x00 | mode 1. Bits 7 to 5 are read only; bit 4 is sleep: while it is 1 no light can be lit | 0x91 |
| 0x01 | mode 2. Bit 5: 0, the group dims; 1, the group blinks | 0x05 |
| 0x02 to 0x11 | brightness of each line, 0 to 255 in linear steps | 0 |
| 0x12 | group brightness, or the part of each blink that is lit, out of 256 | 0xFF |
| 0x13 | group blink period: (value + 1) / 24 s, from 41 ms to 10.7 s | 0 |
| 0x14 to 0x17 | two bits a line, four lines a register, lowest line in the lowest bits | 0 |
| 0x18 to 0x1B | the chip's other addresses. Keep and return what is written; do not answer at them (D) | 0xE2, 0xE4, 0xE8, 0xE0 |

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
- It must not cost the project's main job. With all 12 lines at brightness 128,
  every converter rate in `docs/MEASURED.md` stays lossless, and the noise on
  an analog input with a steady voltage is no more than 1 part in 10 higher
  than with the lights off. If both cannot be had, say so; do not trade one
  quietly.

## Settings that survive a reset

- Fan drive and all light registers survive a reset of the MCU, so flashing new
  firmware does not change the fan or the lights (D).
- At power-on, or when the stored copy fails its check, use the power-on values
  above. The check is a checksum over the stored bytes, in a layout of this
  project's own (D).
- Store them in the backup memory, 4096 bytes at 0x40036400 (Z). **Keep out of
  its first 1024 bytes,** which other firmware for this board may use (D).
- On this processor that address range faults on an access not aligned to its
  size, unless the memory protection unit (MPU) maps it as normal memory (Z).

## The power button

**Which one it is.** The board has two buttons. This is the one in the plane of
the board, near the UNO shield marking. The other, marked USER, goes straight
to Linux and has nothing to do with the MCU. The names elsewhere mislead: the
schematic calls the power button `VERTICAL`, and Linux gives the name
`vertical-button` to USER. Found by pressing each once and reading Linux's key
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
- To restart, take `PK11` high and keep it so. The supply turns off, the MCU
  with it, and 1 µF and 5.6 MΩ on the gate hold it off for a time after the MCU
  has lost power (S 1). The capacitor connects to the pin through 0 Ω. How the
  pin is taken high is yours to choose, within the current it may supply.
- `PK11` is low at all other times, **from the first moment the image runs**.
- Interrupt line 13 is shared by every pin numbered 13, and `PK13` needs it.
  The handshake uses `PG10`, `PG12` and `PG14`; do not touch them.

## When the fan runs

- **Off from power-on until Linux sets it** (D). The processor stays cool while
  it starts, and the fan is a distraction.
- After that the fan does what Linux asks, 0 included. Linux turns it off below
  35 °C and on from 38 °C (B).
- After a reset of the MCU alone, it goes back to what Linux last set.
- **If Linux never takes over:** when the processor's supply has been present for
  5 minutes and nothing has written to the fan controller, run the fan at the
  quiet speed below (D). Linux may be up without its fan driver.
- **The quiet speed** is the lowest of 10, 20 and 40% at which the fan always
  starts from rest and the cooling test holds the processor below 70 °C under
  full load (D). Until that is measured, take it as 40%.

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
  normal, with nothing shown.
- If it does not, blink light 0 red once a second, and restart the board with
  `PK11`, as the power button does, after 10 s more.
- **At most three restarts.** A weak supply is not mended by restarting. After
  the third, stay on and keep blinking.
- If the supply appears at any time, stop blinking and carry on as normal.
- Once the supply has been seen, its loss never restarts the board: Linux may
  have been shut down on purpose.
- The count of restarts has to outlast the loss of power. If it cannot, do not
  restart at all: blink and wait. Backup memory may not outlast it: the MCU's
  battery input comes from a connector, and usually no battery is fitted (S 28).

## A build that cannot cut the power

A build option, on by default, makes the image record that it would have taken
`PK11` high, with the reason and the time, and leaves the pin low. The record is
readable from Linux. With the option off, it takes the pin high.

## What to deliver

1. The register and button logic in portable C with no Zephyr calls, and a
   selftest for it that runs on a computer.
2. The Zephyr part that connects it to the pins, and its devicetree nodes.
3. A note on anything here that proved wrong or unclear.

All of it under the MIT License, in the style of the rest of `mcu/`.

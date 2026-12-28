<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The board duties: `mcu/src/sysutil.c`

Besides running sketches, the stock microcontroller unit (MCU) firmware
does four jobs for the board. It answers as the fan controller and the
light controller that Linux's device tree expects, it passes the power
button on to Linux, and it reboots the board when the button is held. This
project's image does all four the same way, from MCU image 0.6.1. The code
was written for this project after reading Arduino's loader, follows it
closely, and is under Apache-2.0; the source file and what differs are in [`docs/PROVENANCE.md`](../../PROVENANCE.md), "Code copied
in". The measurements are in
[`docs/MEASURED.md`](../../MEASURED.md), "MCU image 0.6.1".

## What Linux sees

Neither chip named below is on the board. Linux's devicetree expects them, and
the MCU answers in their place.

| On Linux | On the MCU | What it does |
|---|---|---|
| an `emc2305` fan controller at 0x2f on inter-integrated circuit (I2C) bus 13: `/sys/class/hwmon`, and cooling device `emc2305_fan` | a 256-byte register file on I2C1, `PB8` clock and `PB9` data | register 0x30 sets the fan's pulse width on `PG15`, timer 16 channel 1: a 2550 µs period, high for the register's value times 10 µs. The tach on `PA7`, timer 14 channel 1, is captured continuously, and every 2 s its period in timer counts goes to registers 0x3E (high byte) and 0x3F |
| an `nxp,pca9635` light controller at 0x22 on the same bus: 12 entries in `/sys/class/leds` | a second register file on I2C1 | registers 0x14 to 0x16 hold two bits for each light line, the four lights' red, green and blue; any value but 0 turns the line on, with no dimming |
| general-purpose input/output (GPIO) 69, a Sleep key on kernel `6.8.0-1093-qcom` | `PG9`, following the button on `PK13`, inverted | pressing the button raises the line |
| nothing | `PK11` | released high after the button is held 10 s, which reboots the board |

Under this project's earlier images nothing answered at either address,
and Linux had no driver attached to either, so it had no fan and no
lights. With 0.6.1 answering, both drivers attach.

## The register files

Each is Zephyr's I2C target that behaves as an electrically erasable
programmable read-only memory (EEPROM), `zephyr,i2c-target-eeprom`: Linux
writes a register number, then reads or writes from there. When a write
ends, the driver calls back from the I2C interrupt; the image then copies
the file and applies it from the system work queue, never from the
interrupt.

The fan file starts with the stock values: drive 0x66, 40%, for fan 1 and
0 for the other four; minimum drive 0x66; tach 0xFFF8; product 0x34 and
vendor 0x5D, which make it read as an EMC2305. The light file starts all
off.

Linux's fan driver writes 0 to the drive when it attaches, so the fan
stops. From then on, the processor's thermal zone sets it: off below 38 °C,
at least 40% from 38 °C up, and off again below 35 °C.

## Backup memory

Both files live in the MCU's backup memory, at 0x40036400, in the stock
firmware's layout: the loader's own word, which this image does not touch,
the magic number 0x67F44F76, the fan file, then the light file. So an MCU
reset, such as a flash or `tools/mcuflash.py resync`, keeps what Linux set,
and the stock firmware and this image each find the other's values. At
power-on, or when the magic number is missing, both files go back to the
stock values.

## Mapped as normal memory

The backup memory sits in the processor's peripheral address range,
0x40000000 to 0x5FFFFFFF, which the Cortex-M33's default memory map treats
as Device memory. An access to Device memory that is not aligned to its own
size faults, however the processor is configured. C does not know that:
`backup` is an ordinary object to the compiler, and the speed-optimized
`memcpy` and `memset` assume ordinary memory too.

Image 0.6.3, the first built with speed optimization, joined the two byte
writes of the fan controller's product and vendor numbers into one halfword
write at an odd address, 0x40036505. That faulted in `sysutil_init`, before
`main()`, at every start: the fatal error handler restarted the MCU, and the
next start faulted at the same write, about every 3 ms. Image 0.6.2, built
for size, wrote the two bytes separately, so the same source ran.

So the board definition gives `&backup_sram` the property
`zephyr,memory-attr = <( DT_MEM_ARM(ATTR_MPU_RAM_NOCACHE) )>`. At start,
Zephyr's memory protection unit (MPU) driver turns it into a region over the
backup memory's 4096 bytes: normal memory, not cached, read and written from
privileged code only, never executed. Any access C makes to it is then
valid, whatever the compiler and the library choose. The capture that found
the fault is in
`docs/MEASURED.md`, "2026-12-20, image 0.6.3 restarting at every start".

## The power button

`PK13` is an input pulled up, low while the button is pressed. Both edges
interrupt, and each sets `PG9` to the opposite level. Held for 10 s, the
red of light 3 turns on, and if the button is still down, `PK11` becomes an
input pulled up, which reboots the board; the image stops there.

**The button takes the MCU's interrupt line 13.** The STM32 has one external
interrupt line per pin number, shared by every port, and Zephyr gives each
line to the first port that asks. So no other pin 13 can interrupt while
this image runs. Image 0.6.0 also put the handshake's wake line on `PG13`,
failed to start its handshake, and never started its Universal Serial Bus
(USB) device; the flasher reverted it. Wake is on `PG12` since 0.6.1
([`handshake.md`](handshake.md)).

## At start

In the stock order, stopping at the first device that is not ready, as the
stock firmware does:

1. The 1.8 V fault check: `PD6` low for 300 ms blinks the red of lights 0
   and 1 three times and releases `PK11` for 1 s.
2. `PG13`, which the stock firmware names "Linux ready", an input pulled
   down; this image does not read it. `PK10`, an input; the stock firmware
   names it for the Qualcomm emergency download mode.
3. The button, its interrupt, `PG9` low and `PK11` low.
4. Backup memory, the stock values if needed, then the fan's pulse width,
   the fan file, the light file and the lights, and the tach capture.

## Where it differs from the stock firmware

- **The tach writes touch only registers 0x3E and 0x3F.** The stock
  firmware reads the file's first 64 bytes and writes them all back, so a
  write from Linux to one of those bytes that lands between the read and
  the write-back is overwritten in the file. The registers Linux reads are
  the same.
- **`PG13` is not read.** The stock bootloader waits on it at start; this
  image has no bootloader stage.

<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The board duties: `mcu/duties/`

Besides its link to Linux, the microcontroller unit (MCU) does jobs the board
needs: it answers as the fan controller and the light controller that Linux
expects, passes the power button on to Linux, restarts the board when the button
is held, and shows whether the processor has started.

From image 0.6.16 this is new code under the MIT License. What it must do is in
[`board-duties-spec.md`](board-duties-spec.md), how it was tested in
[`board-duties-plan.md`](board-duties-plan.md), and the writer's notes in
[`mcu/duties/NOTES.md`](../../../mcu/duties/NOTES.md). Images 0.6.1 to 0.6.15 used
other code, which followed Arduino's; see [`docs/PROVENANCE.md`](../../PROVENANCE.md).

## What it does

Neither chip that Linux expects is on the board. The MCU answers in their place.

| Job | What happens |
|---|---|
| Fan | off from power-on until Linux sets it; then what Linux asks, at 26 kHz. If the processor is up for 5 minutes and Linux has set nothing, 20% |
| Fan speed | counted from the fan's pulses, two a revolution assumed; not yet checked with a tachometer. Linux reads 983 revolutions per minute (RPM) for any slower turning fan, because it takes a slower reading for a stopped one. The status page has the speed from the pulses |
| Lights | four, each red, green and blue, 256 levels a color, with the group's dimming and blinking |
| Starting | light 0 is dim white from power-on until Linux first writes to the lights |
| Power button, the one lying flat near the UNO marking | passed on to Linux as a key. Held: light 0 blinks yellow for 9 s, all four are red for 1 s, and at 10 s the board restarts. Letting go before that cancels it. It cannot restart the board in the first 120 s |
| Processor not started | light 0 blinks red while the processor's 1.8 V supply is missing, from 2 s after the start until it first appears |
| A reset of the MCU alone, such as a flash | the fan and the lights go back to what Linux last set |

**A restart by the button cuts the power.** Linux is not shut down first.

`CONFIG_BOARD_DUTIES_KEEP_POWER=y` builds an image that only records a restart.

## From Linux

- **What is really happening:** `cov board` prints the fan's speed from its pulses, and its drive
  and each light's red, green and blue, straight from the MCU. `--watch` repeats
  it. It changes nothing.
- **Fan:** `/sys/class/hwmon`, and the cooling device `emc2305_fan`. Linux turns it
  on at 38 °C and off below 35 °C.
- **Lights:** 12 entries named `pca963x` in `/sys/class/leds`.
- **State:** the status page, `cov pageproxy`, under "Board duties".

## Mapped as normal memory

The backup memory sits in the processor's peripheral address range,
0x40000000 to 0x5FFFFFFF, which the Cortex-M33's default memory map treats
as Device memory. An access to Device memory that is not aligned to its own
size faults, however the processor is configured. C does not know that:
`backup` is an ordinary object to the compiler, and the speed-optimized
`memcpy` and `memset` assume ordinary memory too.

Image 0.6.3, the first built with speed optimization, joined the two byte
writes of the fan controller's product and vendor numbers into one halfword
write at an odd address, 0x40036505. That faulted in that image's start-up, before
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

## Tests to run on the board

Copy the one you want to the board. Each puts back what it changes; for
`nofandriver.sh` that is its `undo`.

| Script | What it checks | Password |
|---|---|---|
| `tools/fancooltest.py` | cooling at each fan speed, and Linux turning the fan on and off with the load (`cycles`) | yes, except `cycles` |
| `tools/slowfan.sh` | the fan's speed at 40, 20 and 10%, as Linux reads it and from the pulses | yes |
| `tools/lightbutton.py` | the lights' colors and fading, and short presses of the button, asking the person watching | no |
| `tools/nofandriver.sh` | one start without Linux's fan driver, to see the fan start by itself at 20% after 5 minutes. It shuts the board down | yes |

<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Board duties: test and release plan

**Not to be given to whoever writes the code:** it describes the firmware
being replaced. What the code must do is in
[`board-duties-spec.md`](board-duties-spec.md). The marks (S, F, L, H, O, B, D)
are the ones defined there.

## Tests on the board

| Test | Needs someone there |
|---|---|
| Both Linux drivers attach; register defaults read back | no |
| The speed Linux reports agrees with the pulses the microcontroller unit (MCU) counted | no |
| The cooling test below | no, but someone has to note the room's temperature and the sound |
| Fan and light settings survive an MCU reset and a flash | no |
| Linux has the fan at 0; reset the MCU, then flash it: the fan stops again by itself, and the measured speed is 0, not only Linux's setting | **yes**, to hear it |
| Linux sets the fan to 0 for 10 minutes: it stays stopped | no |
| Each of the 12 light lines, one at a time | **yes**, or a camera: Linux cannot see them |
| Each line faded from 0 to 255 and back; white, orange and purple mixed; a group fade and a group blink | **yes**: smooth, and no flicker |
| Converter rates and analog noise with all lines dimmed, against all off | no |
| A short press reaches Linux as one key press | **yes** |
| Held 5 s and released: one light blinking yellow, no restart, lights restored | **yes** |
| Held 9.5 s and released: yellow, then all red, no restart, lights restored | **yes** |
| Held 10 s: the board restarts and comes back by itself | **yes** |
| Power removed and returned: power-on values, fan off until Linux sets it | **yes** |
| Universal Serial Bus (USB) data cable at 5 V only: light 0 blinks red, and the board does not restart | **yes** |
| Then 24 V: starts normally | **yes** |
| Button held from before power-on: no restart, ever | **yes** |
| Button held for 10 s within the first 120 s: no countdown, no restart | **yes** |
| Longest interrupt, and the processor's share, with all lines dimmed | no |
| Linux shut down with the MCU still powered: no restart | **yes** |
| The full release checks in `docs/MEASURED.md` still pass | no |

**Passed on the first stage of image 0.6.16, 2026-12-28:** both drivers attach;
the reported speed agrees with the pulses at 40% and above; the cooling steps;
each light line; the white fade and mixed colors; the short press, the 5 s hold
and the release while red; the 10 s hold, noted and not carried out; and the
converter's rate with all lines dimmed. The figures are in `docs/MEASURED.md`.

**Changed in the full image:** the count sent for a slow turning fan, which Linux
showed as 0.

## Before the first image is signed

The board takes only a signed image, so most of the tests above come after
signing. These come before it:

| Needed first | State on 2026-12-28 |
|---|---|
| The "before" results on image 0.6.15: speed, cooling, and Linux in charge | done |
| Why Linux left the fan on: the board, or the test | the test's hand-back; Linux and image 0.6.15 agree in normal use |
| `fancooltest.py cycles` run once on image 0.6.15, so both images get the same test | done: 6 of 6 rounds |
| The new code's own tests, and every deliberate fault in it caught | done |
| The image built twice from one commit, both the same, with no warnings | done for the firmware of `f6f8ccc`, unchanged up to `ae4f84e`: 119192 bytes, SHA-256 `60ee91422b8853b20ba19707546cbf46b9f6537412621d5eea5c5c2b35174c93`, with `SOURCE_DATE_EPOCH=1798448507` |
| The built image cannot raise `PK11`, shown from its machine code | done for that same image: only the start-up code that holds `PK11` low names it. A control build that can cut the power showed the extra code |
| A way back: the flasher keeps image 0.6.15, to be written again if this one is silent | in place since image 0.6.15 was flashed the same way |
| The owner's yes to signing, and a separate one to flashing | done: the first stage was signed and flashed on 2026-12-28 |

**The full image, before it is signed, 2026-12-28.** Built twice from commit
`28e49a7`, both the same, with no warnings: 119248 bytes, SHA-256
`ce2d606288fec0244fe29aee5c4ed619ab4350400e6e362be0ab163601aab62a`, with
`SOURCE_DATE_EPOCH=1798504394`. In its machine code two functions name the port
of `PK11` directly: the start-up code, which holds the pin low, and the one that
carries out a restart. The port's address is also in two tables, one for the
lights on pins 0 to 2 and one for the button on pin 13. The logic refuses a
restart in the first 120 s in two places. Signed and flashed on 2026-12-28; the 10 s restart works.

**Decided by the owner, 2026-12-28:** no more tests by hand for the button in the
first 120 s or held from before power-on; the code's own tests cover them.

**The same with a dim light while the board starts.** Built twice from
commit `cc9788d`, both the same, with no warnings: 119360 bytes, SHA-256
`90fdaf92cbd88b0ffbaad52527c7e8341f4533a0bfcd377a69b8d8d38957dd43`, with
`SOURCE_DATE_EPOCH=1798508494`. The port of `PK11` is named in the same four
places as before. Signed and flashed on 2026-12-28; Linux reads 982 for a slow
turning fan.

**The release image, with the `board` verb added.** Built twice from commit
`fa0fb54`, both the same: 119560 bytes, SHA-256
`99197ab7287c3a0aa05dfc145c5c4d73d8d2773649bcb1d709d383cb27d45312`, with
`SOURCE_DATE_EPOCH=1798509666`, and `PK11`'s port named in the same four places.
Signed and flashed on 2026-12-28.

## The first flash, in two stages

A fault that holds `PK11` high would turn the board off at every start, before
Linux could be reached to undo it. So the image goes on in two stages, which
need no extra parts:

1. **An image that cannot cut the power.** Everything is built in, but where it
   would take `PK11` high it only notes that it would have. Run every test here
   that does not end in a restart, and read the note after the ones that do.
2. **The full image,** once the note appears exactly when it should and at no
   other time. Someone is at the board for this flash.

**What protects stage 2.** It is a different build, and the first in which the
code that raises `PK11` runs. The specification keeps `PK11` low for the first
120 s after every start, and Linux answered on the network about 30 s after
power-on on 2026-12-27. So a board that wrongly turns itself off can still be
reached, and the last good image written, in the time between. That does not
cover a fault that raises `PK11` in the start-up itself. Only the rescue below
does, and it is untested.

## Rescue, if the board will not stay on

**This may be tried later. Nothing else in this plan waits for it.** Until it has
been tried, it is untested, and the two stages above are the protection.

With `BOOT0` high at power-on the MCU runs ST's own loader, which cannot be
erased, and not this image. `PK11` is then left alone, Linux can start, and the
last good image can be written over the network.

- **Where:** the `JANALOG` header, pin 1 to pin 2, which are neighbors. Pin 1 is
  `BOOT0` at 3.3 V, though it is labeled `NC`; pin 2 is `IOREF`, 3.3 V (S 26).
- **With what:** a 1 kΩ resistor and never a bare wire, because Linux can drive
  the same line low. Check pin 1 with the board's own marking first: the pins
  further along carry 5 V and the supply voltage.
- **Turn off `cov-mcu-resync` first.** At every start of Linux it drives `BOOT0`
  low and resets a silent MCU, which would start the bad image again. Do this
  before stage 2, and turn it on again after.

**Its test, on image 0.6.15:** turn that service off; power off; fit the
resistor; power on. It passes if Linux starts and lists the USB device
`0483:df11`, and if `mcuflash.py` can then write 0.6.15 with the resistor
removed. Turn the service on again.

## Cooling test: before and after

Run the same way on image 0.6.15 and on the new image. It asks two things:
does the fan turn as fast as it is told, and does that cool the processor?

**Held constant:** the room, with its temperature written down at the start
and end; the board's position; all eight cores at one fixed clock under one
unchanging load. Board power, read from its INA232 monitor, shows whether the
load stayed the same.

**Fan drive, in this order:** 100, 80, 60, 40, 20, 40 again, 10 and 0%. The
second 40% comes before the two steps most likely to end the run. The report gives the difference
between the two, which shows how far the room or the load moved.

**At each step,** wait until the hottest processor sensor changes by less than
0.5 °C in 2 minutes, or 10 minutes at most, then record for 1 minute, once a
second: every processor temperature, board power, the drive, and the speed
Linux reports. Someone in the room notes whether the sound follows the steps,
and at which it stops being a distraction.

**Starting from rest:** at 10, 20 and 40%, stop the fan for 10 s and start it
again, ten times each. Someone watches and answers whether it turned. The
speed Linux reads cannot settle it: on image 0.6.15 it is not a true speed, and
on the new image a turning fan below 960 revolutions per minute (RPM) reads as stopped in Linux.

**First, a two-minute check** that Linux can be put back in charge: after the
test's own control ends, the fan's drive has to match the step Linux says it
is at. If it does not, the results with Linux in charge would mean nothing.

**Stop at 90 °C** on any processor sensor: remove the load, set the fan to
100%, and record that drive as not enough. Linux begins to slow the processor
at 126 °C (B), so this leaves a wide margin.

**Report,** for each drive: the speed; the temperature; and the rise above the
room divided by board power, in °C per watt, which allows for a different room
on the two days.

**With Linux in charge,** on each image, and before the steps above:
`fancooltest.py cycles`. It heats the processor until the fan starts, lets it
cool, six times, and writes no setting. It passes if the fan goes on and off in
every round, if the drive is what Linux asks for, and if the measured speed
falls to 0 when the drive is 0. Linux turns the fan on at 38 °C and off below
35 °C (B). The fan is not needed at idle, and nothing here should make it run
more than Linux asks. It comes first because, after the steps, Linux can leave
the fan on until the processor has next passed 38 °C.

**Results on image 0.6.15:** `docs/MEASURED.md`, 2026-12-28.

Setting the drive by hand needs root on the board and Linux's own control of
this one fan paused. Restore that control at the end, and if the test stops
for any reason. Pause it with the sensor's `user_space` policy and never by
switching the sensor off: above 38 °C the alarm of a sensor that is off repeats
about 19,000 times a second and takes one core (measured on image 0.6.15).

**By ear, on image 0.6.15:** the owner finds the fan quiet, and noticeable above
60%. Listen again on the new image, which drives the fan at another frequency.

## For the release notes, in this order

1. **The fan control follows the chip's data sheet.** Up to image 0.6.15 the speed registers
   held a raw timer period instead of the count the EMC2305's data sheet
   defines, and the fan's input was driven at about 392 Hz instead of 26 kHz.
   At one steady setting, Linux read speeds from 0 to 2,628 RPM, and the owner
   had noticed the fan's speed seeming wrong. Say "corrected" only of
   the format of the reading and the frequency, and only once the
   cooling test below passes, and give the readings before and after.
2. **The four color lights can be dimmed and mixed** from Linux. Up to image
   0.6.15 each color was only on or off.
3. **The license of this code changes** from Apache-2.0 to MIT, because it is a
   new implementation written from this file.

## Open

- **Whether Linux will use a quiet speed.** It was seen to go from off to 40%.
  If 10 or 20% proves enough, find out what sets that step: a setting in Linux
  is the first choice, and changing what the MCU does with the number is the
  second.
- **Whether backup memory outlasts a restart through `PK11`.** Restarting a
  board whose processor has not started, three times at most, depends on it; the
  first version only blinks. The MCU's battery input comes from the module's
  coin-cell line and pin 59 of `JMISC` (S 28), so without a battery the count is
  probably lost. Write the code so that it blinks and waits when it cannot tell;
  measure it when there is a chance.
- **Why 5 V is not enough:** whether the module is starved, or the board's power
  controller keeps it off. It does not change what the MCU should do.
- **The true speed.** The pulse count and the speed both rest on two pulses a
  revolution, so they would agree and both be wrong. One reading with an
  optical tachometer, or a slow-motion film, settles it.
- **The fan's pulses per revolution.** The fan is a Forcecon
  `DFS5K22J15A68C`, read off the part by the owner. Its data sheet was searched
  for on 2026-12-28 and not found. Two pulses is what the common four-wire
  fan specification and the EMC2305 data sheet's defaults assume.
- **26 kHz with this fan and buffer.** The common four-wire fan
  specification allows 21 to 28 kHz. On image 0.6.16 this fan turns at 40%; the
  other drives are still to be tried. If the speed does
  not follow the drive, the frequency has to come down.

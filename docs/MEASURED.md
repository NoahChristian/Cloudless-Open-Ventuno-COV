<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Measured

Dated entries, newest first. Each says what was run, on what, with which
command, and what came back. `STATUS.md` rows point here; a claim with no
entry here is not a claim this project makes.

Every entry names its board, or `none` for host-only work.

The Phase 1 entries below cover the stock storage, the microcontroller unit
(MCU), the central processing unit (CPU) cores, the compute digital signal
processor (DSP) and the Bridge link over Universal Serial Bus (USB). They
were taken on one Ventuno Q over Android Debug
Bridge (adb), with times from the bench personal computer (PC): the board's
own clock reads 2026-06-05, so times in its logs are wrong. Before the
backup, the expired default password of the login user `arduino` was
changed on the board's first-login prompt; nothing else was changed before
it.

## 2027-01-01 UTC, the M.2 drive with Arduino's new heatsink: its heat under long transfers

**Asked:** how warm the added M.2 drive gets during long transfers with
Arduino's new heatsink for it, and whether the heat slows it down.

**Read at full speed without a pause, the drive levels off at about 83 C and
does not slow down.** It reports 90 C as its warning limit. The read moved
3,113 GB in 583 s at an average of 5,336 MB/s.

**Board:** Ventuno Q, kernel `6.8.0-1096-qcom`, running from the drive, a
2-terabyte Sandisk Optimus 7100M with firmware `7622M0RL`, ext4. The owner
confirmed which heatsink was fitted. No board setting was changed, and the
fan was left to the board: it follows the processor's temperature, not the
drive's.

**Method.** `fio` 3.36 on one 32 GiB file, one run of each test, with the
temperatures and the kernel's disk counters read about once a second:

```sh
fio --name=read --filename=test.bin --rw=read --bs=1M --iodepth=8 \
    --ioengine=libaio --direct=1 --size=32G --time_based --runtime=120
```

The write used `--rw=write --runtime=36`. The long read used `--runtime=600`
and was stopped by the script once the drive had warmed by no more than 1 C
in two minutes. It would also have stopped at 86 C, which was not reached.

| Test | Moved | Speed | Drive, start to peak | Hottest internal sensor |
|---|---|---|---|---|
| Write, 36 s | 211 GB | 5,848 MB/s | 52 to 64 C | 85 C |
| Read, 120 s | 637 GB | 5,305 MB/s | 55 to 73 C | 94 C |
| Read, 583 s | 3,113 GB | 5,336 MB/s | 57 to 84 C | 107 C |

The long read, from its start:

| Time | Drive | Hottest internal sensor | Speed in that second |
|---|---|---|---|
| 1 min | 66 C | 88 C | 5,333 MB/s |
| 2 min | 72 C | 94 C | 5,334 MB/s |
| 3 min | 76 C | 99 C | 5,445 MB/s |
| 5 min | 80 C | 103 C | 5,261 MB/s |
| 7 min | 82 C | 105 C | 5,321 MB/s |
| 9 min | 83 C | 107 C | 5,350 MB/s |

"Drive" is the overall temperature the drive reports (`Composite`), which its
90 C warning applies to. The hottest sensor is the one Linux labels
`Sensor 1`; the drive reports no usable limit for it. The fan was turning in
60% of the long read's samples, and the processor stayed between 35 and 39 C.
After the 120 s read the drive took 150 s to cool from 73 to 58 C.

**Against the runs in
["the M.2 drive"](#2026-12-24-the-m2-drive-how-fast-it-is-what-limits-it-and-its-heat):**

- **No heatsink:** about two minutes of mixed tests took the drive from 66 to
  88 C, and a read test fell from 5,240 to 2,979 MB/s. The tests were not the
  same as these, but none of these slowed down.
- **The heatsink fitted before:** no difference is shown. Its 215 GB write
  warmed the drive by 11 C, from 64 to 75, and this one by 12 C, from 52 to
  64. It had no long read to compare with.

**Not shown:** the room's temperature, which was not recorded, so the 83 C
holds only for the conditions of that run; the drive in an enclosure; a write
longer than 36 s; and the two heatsinks under the same test from the same
starting temperature.

## 2026-12-30 UTC, Arduino's stock firmware: the fan's speed and cooling, run by a forum user

**Not measured by this project.** The user `ptillisch` ran
`tools/fancooltest.py run` on their own Ventuno Q and posted the result as
[post 6 of the forum topic "Fan is not running and no sensors can be found"](https://forum.arduino.cc/t/fan-is-not-running-and-no-sensors-can-be-found/1473400/6),
in answer to a request for a run on the stock firmware. The post does not give
the firmware's version.

> **The report's first line says "Image 0.6.16". That is only a label,** the text
> typed after `--image`. The script does not read the firmware's version. The
> data is from a board with Arduino's stock firmware.

The run started at 02:26 UTC and was posted at 03:29 UTC. The room was 18.0 °C at
the start and at the end.

| Drive | Speed Linux reads, middle (lowest to highest) | Hottest | Board power | Rise per watt | Steady |
|---|---|---|---|---|---|
| 100% | 5263 (5200 to 5330) | 27.2 C | 11.27 W | 0.82 C/W | yes |
| 80% | 4537 (4472 to 4592) | 27.5 C | 10.90 W | 0.87 C/W | yes |
| 60% | 3682 (3670 to 3764) | 28.0 C | 10.62 W | 0.94 C/W | yes |
| 40% | 2688 (2680 to 2754) | 29.4 C | 10.46 W | 1.09 C/W | yes |
| 20% | 1376 (1344 to 1404) | 33.2 C | 10.33 W | 1.47 C/W | yes |
| 40% | 2698 (2680 to 2766) | 30.4 C | 10.54 W | 1.18 C/W | yes |
| 10% | 1172 (1038 to 1212) | 41.9 C | 10.44 W | 2.29 C/W | no |
| 0% | 0 | 47.2 C | 10.58 W | 2.76 C/W | no |

The two 40% steps differ by 1.0 °C.

**The speed column is not the fan's speed.** From 20% up it is within 2% of what
image 0.6.15 showed, which wrote a raw timer period, and 0.45 of its 100% reading
is 2368 revolutions per minute (RPM), where image 0.6.16 counted 2374 from the
pulses. At 10% it reads nearly the same as at 20% while the processor is 8.7 °C
hotter, so that reading is wrong as well. The 0.45 and the pulse count both assume
two pulses a revolution, and no tachometer has checked either.

The temperatures are from another board in another room, so a small difference from
the entries below does not show that one firmware cools better.

## 2026-12-29 UTC, release v0.6.16: the fan without Linux's fan driver

**Board:** Ventuno Q, kernel `6.8.0-1096-qcom`, the release image. The board was
shut down, unplugged and plugged back in, and Linux was started once with
`initcall_blacklist=emc2305_init`, which leaves out its fan driver. `cov board` was
read about every 9 s. RPM is revolutions per minute.

| Time since Linux's kernel started | Fan, from `cov board` | Hottest sensor |
|---|---|---|
| 25 to 269 s | 0 RPM, drive 0, "set by nobody yet" | 49.8 to 51.4 °C |
| 278 s | 660 RPM, drive 51 of 255, "set by the fallback" | 50.0 °C |
| 427 s, the last reading | 797 RPM, drive 51 | 45.3 °C |

By the microcontroller's own clock the fan came on at about 5 minutes. The
kernel's clock starts later. The owner heard the fan turning, quietly, so its 5 V
supply is on without the driver too.

## 2026-12-28, release v0.6.16: built, flashed and checked

**The image.** Built from commit `fa0fb54` with `SOURCE_DATE_EPOCH=1798509666`, on
an Apple silicon Mac with Zephyr software development kit (SDK) 1.0.1, into two
folders: both `zephyr.bin` 119560 bytes, SHA-256
`99197ab7287c3a0aa05dfc145c5c4d73d8d2773649bcb1d709d383cb27d45312`, no warnings.

**The wheel** is `cov` 0.2.7, which adds `cov board`: SHA-256
`e9b9453c87fdf1be6e62a0d32cb72f35f659c779fe744fde3f2ccaec3e321c08`. Its `covlink`
is byte for byte that of release v0.6.15.

**Board:** Ventuno Q, kernel `6.8.0-1096-qcom`. The flash read back matching,
`whoami` answered after 0.6 s, and Linux's session was unbroken. The fan stayed at
40% across it. Then:

| Check | Result |
|---|---|
| `cov mcuwhoami --count 20` | 20 of 20 parsed |
| `cov pageproxy --count 20` | 20 of 20 whole, 0 stale restarts |
| `cov handshake blocks`, `cov handshake idle --sec 3` | both pass |
| `cov covlink --selftest` | pass |
| `cov covlink acq --rate 1000000 --seconds 3` | LOSSLESS, 9093 blocks |
| `cov covlink acq --pins A3 --rate 3158000 --seconds 3` | LOSSLESS, 28718 blocks |
| `cov board`, with light 1 set to red 200 and blue 40, and light 3 to green 255 | those levels, and the fan at 1357 RPM, 102 of 255; the same fan line with `--serial` |
| `cov dac status` | off |

**A slow turning fan no longer reads as stopped.** Each drive held with the
processor idle, the pulses counted over 10 s:

| Drive | Speed from the pulses, RPM | Speed the image reports, RPM | Speed Linux reads, RPM |
|---|---|---|---|
| 40% | 1368 | 1369 | 1368 |
| 20% | 785 | 785 | 982 |
| 10% | 323 | 318 | 982 |

RPM is revolutions per minute, with two pulses a revolution assumed. All three
columns rest on that, so they can agree and be wrong together: no tachometer has
checked the speed. Linux put back in charge had the fan off.

**Not repeated on this image:** the test signal on A0, CAN traffic, and writing
header pins. The restart, the lights and the cooling were checked on the earlier
builds of 0.6.16 below, which lack the starting light, the slow fan's reading and
the `board` verb.

**The starting light,** on the build before this one, which differs only in the
`board` verb: after power-on the owner saw one dim light, and saw it go out. About
80 s after power-on the status page said Linux was showing the lights.

## 2026-12-29 UTC, image 0.6.16 that can cut the power: the restart

Flashed over the first stage. It read back the same, answered after 0.6 s, and
Linux stayed up. The fan's drive of 40% carried over.

**The button held for 10 s restarted the board,** watched by the owner: yellow,
about a second of red, then no power. No one touched the supply. From the logs:

| Time, UTC | Event |
|---|---|
| 01:26:33 | Linux logged the press |
| about 01:26:44 | the microcontroller unit (MCU) started, with brown-out as the cause |
| about 01:27:35 | Linux's kernel started |

Linux came up with no failed service, and set the fan to 0. For about 50 s the
fan was off and the lights dark, and the owner took the board for dead.

**Not checked on the board:** the button held during the first 120 s, and from before power-on, is covered by the
code's own tests only.

## 2026-12-28, image 0.6.16, first stage: the lights and the power button

**Asked:** whether the lights and the button do what the board duties
specification says. The owner watched and answered.

| Lights | Answer |
|---|---|
| Red, then green, then blue on each of the four lights | yes, all four |
| All four faded up and down in white | smooth |
| Orange, purple and dim white | right color, steady, no flicker |
| Four different colors at once, all 12 lines at different levels | steady, no flicker |

| Button, with the lights set to dim blue first | Answer |
|---|---|
| Pressed briefly | light 0 flashed yellow, then blue again |
| Held about 5 s | light 0 blinked yellow, the others stayed blue, then all blue |
| Let go while all four were red | all blue again |
| Held past the red | the image noted one restart as due, and the board stayed on |

Only one restart was noted for all the presses, so none of the shorter ones
counted. Linux took a press as a request to sleep and refused it, because its
sleep target is masked. The times held are the owner's estimates: the script did
not record the key events.

**Dimming and the converter.** One channel at 1,000,000 samples a second for 2 s,
three times with the lights off and three with all 12 lines dimmed, in turn:
every numbered block arrived in all six runs, 6061 to 6064 of them, with no
overrun and nothing late. Dimming took 0 interrupts. Analog noise was not
compared, because the input was not connected.

## 2026-12-28, image 0.6.16, first stage: the fan's speed and cooling

**Asked:** the same as for image 0.6.15 above, with the same board, load and
script. The first stage of the image cannot cut the power.

**At each drive,** the room at 19.4 °C at the start and 20.6 °C at the end:

| Drive | Speed Linux reads, RPM | Hottest | Board power | Rise per watt | Steady |
|---|---|---|---|---|---|
| 100% | 2374 | 31.6 C | 14.66 W | 0.79 C/W | yes |
| 80% | 2106 | 31.7 C | 14.16 W | 0.82 C/W | yes |
| 60% | 1780 | 31.9 C | 13.75 W | 0.87 C/W | yes |
| 40% | 1342 | 32.9 C | 13.44 W | 0.96 C/W | yes |
| 20% | 0, wrong | 36.9 C | 13.33 W | 1.27 C/W | yes |
| 40% | 1346 | 34.1 C | 13.51 W | 1.04 C/W | yes |
| 10% | 0, wrong | 43.8 C | 13.41 W | 1.77 C/W | no |
| 0% | 0 | 50.8 C | 13.54 W | 2.28 C/W | no |

The two 40% steps differ by 1.2 °C, and the room warmed by 1.2 °C over the run.

**The speed now comes from a count** of the fan's pulses, with two pulses a
revolution assumed. At 40% the image counted 44.61 pulses a second over 45 s,
which is 1338 revolutions per minute (RPM); Linux read 1336.

**Held at the slow drives for 20 s each,** with no load, counting the image's
pulses over 10 s:

| Drive | RPM from the pulses | RPM on the status page | RPM Linux reads |
|---|---|---|---|
| 40% | 1338 | 1339 | 1338 |
| 20% | 764 | 765 | 0 |
| 10% | 306 | 304 | 0 |

So the image has a speed from the pulses at every drive, and the wrong 0 is only in what
Linux shows.

**Open: a slow fan reads 0 in Linux.** For any speed under 960 RPM the image is
written to send 0xFFF0, which should read as 960. Linux showed 972 and 1022 in
the heat-and-cool rounds, but 960 has never been seen. It is therefore likely
that Linux takes 0xFFF0 for a stopped fan. The value sent was not read directly.

## 2026-12-28, image 0.6.15: the fan and the cooling, before image 0.6.16

**Asked:** how fast the fan turns and how well it cools at each drive, and
whether Linux turns it on and off as it should. These are the readings that
image 0.6.16 will be compared with.

**Board:** Ventuno Q, kernel `6.8.0-1096-qcom`, image 0.6.15. The load is one
hashing process on each of the eight cores, about 3 W more than idle, which is
light. "Hottest" is the hottest of the processor's sensors.

**At each drive,** with `tools/fancooltest.py run`, the cores' clocks fixed, and
the room at 20.0 °C at the start and 18.9 °C at the end:

| Drive | Speed Linux reads, RPM | Hottest | Board power | Rise per watt | Steady |
|---|---|---|---|---|---|
| 100% | 5288 | 31.6 C | 14.61 W | 0.83 C/W | yes |
| 80% | 4492 | 31.8 C | 14.28 W | 0.87 C/W | yes |
| 60% | 3666 | 32.4 C | 13.92 W | 0.93 C/W | yes |
| 40% | 2664 | 33.7 C | 13.63 W | 1.05 C/W | yes |
| 20% | 1385 | 37.4 C | 13.43 W | 1.34 C/W | yes |
| 40% | 2667 | 34.5 C | 13.69 W | 1.10 C/W | yes |
| 10% | 3290 | 42.0 C | 13.42 W | 1.68 C/W | no |
| 0% | 0 | 50.9 C | 13.53 W | 2.32 C/W | no |

The two 40% steps differ by 0.8 °C, within the 1 °C the plan allows, so the run
counts. The speeds Linux reads are revolutions per minute (RPM) in name only:
the image writes a raw timer period, so the true speed is estimated at 0.45 of
the reading, with two pulses a revolution assumed. At 10% that period no longer
fits its register, and the reading is meaningless.

**Starts from rest,** watched by the owner: 10 of 10 at 10%, 10 of 10 at 20%, and
9 at 40% with one not answered. By ear, the fan is noticeable above 60%.

**Linux in charge,** six rounds of the same load on and then off, reading twice a
second and writing no setting:

| Check | Result |
|---|---|
| Fan turned on | 7 times, each near 38 °C |
| Fan turned off | 8 times, each near 35 °C |
| Linux's step and the drive disagreed | in 0 of 1468 readings |
| Changes of step that came with a sensor alarm | 15 of 15 |

Linux's devicetree gives this sensor no regular check, so Linux acts only when
an alarm comes. In the first round several alarms near 35 °C passed before one
turned the fan off.

**The same with the finished script,** `fancooltest.py cycles`, once a second. The
room was last read at 18.9 °C, about four hours before:

| Round | Fan on at | Hottest | Fan off at | Off after the load ended |
|---|---|---|---|---|
| 1 | 39.0 °C | 39.0 °C | 35.3 °C | 23 s |
| 2 | 37.9 °C | 37.9 °C | 35.7 °C | 6 s |
| 3 | 37.5 °C | 38.6 °C | 34.9 °C | 2 s |
| 4 | 37.5 °C | 38.3 °C | 35.3 °C | 1 s |
| 5 | 37.9 °C | 37.9 °C | 34.5 °C | 0 s |
| 6 | 37.5 °C | 37.9 °C | 34.5 °C | 0 s |

On and off in 6 of 6 rounds; the step and the drive never disagreed; with the
drive at 0 the fan was read as turning for 3 s at most.

**Two faults in the test, not in the board,** both found here:

- An earlier version switched the sensor off to hold the fan. Above 38 °C its
  alarm then repeated about 19,000 times a second and took one core. That run's
  20, 10 and 0% steps are not used. The script now changes the sensor's policy to
  `user_space` and leaves it on, and no flood came back.
- After the script handed the fan back, Linux kept it at 40% for 45 minutes, down
  to 27.5 °C, in both runs. It worked again once the processor had passed 38 °C
  and cooled. Why the hand-back does this was not found. Linux in charge is
  therefore tested by itself, with `fancooltest.py cycles`.

**Not shown:** cooling under a heavy load, such as a large model on the neural
processing unit; and the true speed, by a tachometer.

## 2026-12-27, release v0.6.15: built, flashed and checked

**Asked:** whether the image and wheel of release v0.6.15 build the same
twice, and work on the board.

**Both do.** The image is 0.6.14's code: with comments removed, no C source,
header or devicetree file it is built from differs from the v0.6.14 tag. What
changed is the version number and a license comment in the status page. The
wheel is `cov` 0.2.6, whose change is in the 2026-12-24 entry below.

**The image.** Built from commit `a726b36` with
`SOURCE_DATE_EPOCH=1798431060`, that commit's time, on an Apple silicon Mac
with Zephyr software development kit (SDK) 1.0.1. `west build -p always` into
two folders: both `zephyr.bin` 118828 bytes, SHA-256
`57a94893846afd30646949808de5d3708613140ad9767ce5626871d1157e9b87`.

**The wheel.** `covlinkbuild.py --dynamic`, twice, in Ubuntu 22.04 on aarch64
with GCC 11.4.0: `covlink` 78856 bytes, SHA-256
`b91d8ccf400f6a04da395e7c8b0bc14cd2c6fc5eebc4a29fb5fd258db660adcc` both
times. The wheel that carries it is
`b61824db89cd4b5f9b729fc4959ddfccc808bf1a9c3d27ab467017399dd57b4f`.

**Board:** Ventuno Q, kernel `6.8.0-1096-qcom`, on image 0.6.14, nothing
connected to A0. The wheel was installed, then `cov-mcu-0.6.15.covimg` was
flashed with this commit's `mcuflash.py`: read back matching, `whoami` after
1.1 s, kept, Linux's session unbroken. Then:

| Check | Result |
|---|---|
| `cov mcuwhoami --count 20` | 20 of 20 parsed, firmware 0.6.15 |
| `cov usblink whoami` | the report, over the bulk link |
| `cov pageproxy --count 20` | 20 of 20 whole, 0 stale restarts |
| `cov handshake blocks`, `cov handshake idle --sec 5` | both pass |
| `cov covlink --selftest` | pass |
| `cov covlink acq --rate 1000000 --seconds 5` | LOSSLESS, 15156 blocks |
| `cov covlink acq --pins A3 --rate 3158000 --seconds 5` | LOSSLESS, 47851 blocks |
| `cov covlink acq --pins A0,D2 --rate 3158000 --seconds 3` | LOSSLESS, 47858 blocks |
| `cov blocks run --pins A3 --rate 3158000 --seconds 5` | LOSSLESS, 47853 blocks |
| triangle on A0 at 500 kHz, `cov blocks run --pins A0 --rate 1000000 --seconds 3` | LOSSLESS, 9094 blocks, `shape=checked`, `bad_shape=0`; the triangle still on afterwards |
| `cov covlink acq --drive-a0 --rate 1000000 --seconds 3` | LOSSLESS, 9093 blocks |
| `cov covlink acq --drive-a0 --rate 3158000 --seconds 3` | LOSSLESS, 28712 blocks |
| `cov covlink acq --pins A3 --drive-a0` | refused |
| `cov acqstream release`, then a run with neither option | LOSSLESS, 6064 blocks, `test=off` |

`can0` to `can2`, the fan controller and the lights were present to Linux.

**Not shown:** traffic on CAN, a header pin written with `cov gpio`, round-trip
times, and this image rebuilt on another computer.

## 2026-12-27, release v0.6.14 rebuilt on another computer

**Asked:** whether the v0.6.14 image can be rebuilt byte for byte on a
computer other than the one that made the release.

**It can.** **Board:** none. **Computer:** an Apple silicon Mac, macOS
27.2.1, with every build tool native arm64. Zephyr software development kit
(SDK) 1.0.1 with its `arm-zephyr-eabi` GCC 14.3.0, Python 3.13.18, west
1.5.0, and Homebrew's `cmake`, `ninja` and `dtc` 1.8.1.

**Command,** in an empty folder, the steps in
[`QUICKSTART.md`](../QUICKSTART.md), "To check a release image against its
source"; Zephyr's Python packages were already installed, and `west update`
fetched one commit deep:

```sh
west init -m https://github.com/NoahChristian/Cloudless-Open-Ventuno-COV --mr v0.6.14 .
west update -n -o=--depth=1
west patch apply
SOURCE_DATE_EPOCH=1797900074 west build -b ventunoq_mcu -d build/mcu cloudless-open-ventuno/mcu
```

`zephyr.bin` is 118756 bytes, SHA-256
`1980615ec32061a03b35a21ba252a2b14842bcc2de4ae1cd1e85952af1bf2c7a`: the
value in the release notes, and the one `mcuimg.py verify` prints for the
published `cov-mcu-0.6.14.covimg`.

**Not shown:** the `cov` wheel rebuilt on another computer, and this build
flashed to a board.

## 2026-12-25, the processor's event counters through `perf`

**Asked:** whether an open profiler can read the performance monitoring unit
(PMU) of the board's Cortex-A78C and Cortex-A55 cores.

**It can, if one set of counters is named. Without that, `perf stat` counts
wrongly and gives no warning.**

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, `perf` 6.8.12 from Ubuntu's
`linux-tools-6.8.0-1093-qcom`, run with `sudo`. **Program:** a Python loop
adding three million squares, held on one core with `taskset`.

Linux offers two sets, `armv8_cortex_a78` and `armv8_cortex_a55`, and lists
both as covering cores 0 to 7. Cycles over processor time, with only the
`armv8_cortex_a78` set in use:

| Core | Clock counted | Core's maximum |
|---|---|---|
| 2, Cortex-A78C | 2.350 GHz | 2.3616 GHz |
| 4, Cortex-A55 | 1.958 GHz | 1.9584 GHz |

The `armv8_cortex_a55` set by itself also counted cycles and instructions
correctly on both cores.

**Both sets at once:** `perf stat -e cycles,instructions` opens the two
together, and one of the counts comes out about double:

| Core | Count | `a78` set | `a55` set |
|---|---|---|---|
| 2 | cycles | 1,146,494,423 | 1,146,494,423 |
| 2 | instructions | 4,523,643,677 | 8,871,792,309 |
| 4 | cycles | 4,986,558,571 | 9,763,715,737 |
| 4 | instructions | 4,761,798,961 | 9,229,349,653 |

**Sampling:** `perf record` with the `a78` set took samples on cores 2 and 4
and named the functions. With the `a55` set it took none on either, though
the counters' interrupts arrived.

**Not shown:** events other than cycles and instructions, and the other six
cores. How to use it is in [`notes/bench/perf.md`](notes/bench/perf.md).

## 2026-12-25, GenieX on the NPU: the same 4B file, and a mixture-of-experts model

Board: Ventuno Q, kernel 6.8.0-1093-qcom, running from an added M.2 drive.

**Asked:** whether Qualcomm's published speeds for Qwen3.5-4B on this board,
several times the ones measured here through Arduino's image, can be
reached; and how a small mixture-of-experts model runs, one that uses only
some of its weights for each token.

**What ran.** GenieX v0.14.0, Qualcomm's open application for language
models, installed in the home folder of the ordinary user with no change to
the system, and its benchmark tool from the same release
(`geniex-bench-linux-arm64-v0.14.0.tar.gz`, SHA-256
`d2bd4c51ff047a52732be59b4b6f84d989a4b8cb747e310d3d400db3d353d582`). It
carries its own llama.cpp, at upstream commit `223a76a1f3`, with the digital
signal processor (DSP) half already built by Qualcomm. The libraries it
loads for this do not name Qualcomm AI Engine Direct (QNN). The board's
`libcdsprpc.so.1` and `libadsprpc.so.1` have to be linked into the benchmark
tool's `lib` folder as `libcdsprpc.so` and `libadsprpc.so`; without them it
stops with `No valid devices found in 'HTP0'`.

```sh
geniex-bench --plugin llama_cpp -m MODEL.gguf --device npu -p 512 -n 128 -r 3 -c 4096
geniex-bench --plugin llama_cpp -m MODEL.gguf --device cpu -t 4 -p 512 -n 128 -c 4096
```

Qwen3.5-4B is the file of the 2026-12-21 entry. The other model is
Apache-2.0 and its file matches the published hash:

| Model | File | Bytes | Revision | SHA-256 |
|---|---|---|---|---|
| Granite 4.0 H Tiny, 7 billion parameters, 6 of 64 experts used for each token, 36 of 40 layers Mamba rather than attention | [ibm-granite/granite-4.0-h-tiny-GGUF](https://huggingface.co/ibm-granite/granite-4.0-h-tiny-GGUF) `granite-4.0-h-tiny-Q4_0.gguf` | 3962938208 | `240a43d5` | `85c1f5484c7974a06d33642779ed633b144d7cfa0b498a64e35d08a7116882ef` |

**Speed,** tokens a second, reading a 512-token prompt and writing 128:

| Model | Runs on | Reading | Writing | Runs of the tool |
|---|---|---|---|---|
| Qwen3.5-4B | NPU | 1516.7 to 1519.8 | 14.1 to 14.3 | 3, of 3 repetitions each |
| Qwen3.5-4B | 4 CPU threads | 19.5 | 5.9 | 1, of 1 repetition |
| Granite 4.0 H Tiny | NPU | 737.1 to 737.9 | 21.9 to 22.1 | 2, of 3 repetitions each |
| Granite 4.0 H Tiny | 4 CPU threads | 34.4 | 19.7 | 1, of 2 repetitions |

Through Arduino's image the same 4B file read at 115.76 and wrote at 5.17 on
the NPU, and read at 29.47 and wrote at 7.89 on 4 CPU threads. So on the NPU
GenieX reads it 13 times faster and writes it 2.8 times faster, and on the
CPU it is the slower of the two. The two carry different llama.cpp versions,
Arduino's from 2026-07-03 (`f113e02d5`) and GenieX's from 2026-12-21, 3,697
commits later, and different defaults; which difference matters was not
separated, beyond the matrix unit below.

Qualcomm publishes 1334.5 and 15.18 for this model on this board at a context
of 512 (`qualcomm/ai-hub-models` v0.70.0, `qwen3_5_4b/perf.yaml`). The runs
here used a context of 4096.

**The matrix unit.** The tool has a setting for which part of the DSP
multiplies matrices. With `--hex-mm-select 1 --hex-fa-select 1`, the vector
unit (HVX), the 4B read at 46.2 and wrote at 14.9 (one run, 2 repetitions of
64 tokens). At the defaults it read at about 1,520. So the reading speed
comes with the matrix unit (HMX), going by the tool's own name for each
setting; the writing speed does not. The unit itself was not observed.

**What they answered.** Three questions each through `geniex infer
--compute npu --temperature 0`, the 4B with `--think=false`, at most 220
tokens. The 4B wrote at 12.6 to 13.9 tokens a second and Granite at 22.0 to
22.1, first token within 0.3 s.

| Question | Qwen3.5-4B | Granite 4.0 H Tiny |
|---|---|---|
| What a USB bulk endpoint does, in two sentences | wrong in part: names keyboards and mice as users of bulk transfers | wrong in part: says a bulk transfer needs no immediate acknowledgment |
| The bat and the ball, 1.10 in total | right equations; cut off at 220 tokens before the answer | right: 0.05 |
| A Python median function | right, its example cut off at 220 tokens | right |

**Memory left behind.** Each NPU run left DSP buffers held after the tool had
exited: 8 to 9 MB with the 4B and 33 to 34 MB with Granite, in the `system`
heap of `/sys/kernel/debug/dma_buf/bufinfo`. The two CPU runs left 8 to 9 MB
too. Every remote processor read `running` throughout.

## 2026-12-24, `cov` 0.2.6: a converter run drives no pin unless told to

Board: Ventuno Q, image 0.6.14, nothing connected to A0 to A3. Up to `cov`
0.2.5 a run given no `--pins` put the digital-to-analog converter's (DAC)
triangle on A0 and left it driving. Each run below started from `dac off`,
and `cov dac status` was read after it:

| Run | Result | The DAC afterwards |
|---|---|---|
| `acqstream run --rate 50000 --seconds 1` | LOSSLESS, 152 blocks | off |
| `blocks run --rate 1000000 --seconds 2` | LOSSLESS, 6064 blocks | off |
| `blocks run --rate 3158000 --seconds 2 --channels 2` | LOSSLESS, 31913 blocks | off |
| `covlink acq --rate 1000000 --seconds 1` | LOSSLESS, 3033 blocks | off |
| `blocks run --rate 1000000 --seconds 1 --pins A3` | LOSSLESS, 3031 blocks | off |
| `blocks run --rate 1000000 --seconds 2 --drive-a0` | LOSSLESS, 6063 blocks | held on A0 until `acqstream release` |
| `acqstream run --rate 50000 --seconds 1 --drive-a0` | LOSSLESS, 152 blocks | held on A0 until `acqstream release` |

`--drive-a0` with `--pins` is refused. The runs that drive nothing say
`shape=unchecked` (`shape=deferred` from `covlink`): with no known signal on
the pin only the arrival of the blocks is checked, not the samples' values.
To repeat an entry below that checked values with no `--pins`, add
`--drive-a0`.

## 2026-12-24, the 35-billion-parameter model on a long prompt, and its power

**Asked:** how fast the model in the entry below reads a document instead of
one question, and what it costs in energy.

**On the DSP and 4 CPU cores it read 2,632 tokens in 73 s, 3.8 times faster
than on the CPU, for a third of the energy.** Same board, start-up, programs,
model and settings as the entry below, all 8 experts.

**Prompts:** the long one asks for a one-paragraph summary of the first
7,313 characters of this project's `docs/ARCHITECTURE.md` with link targets
removed (SHA-256 of the prompt `306de2c5…95e0`). The short ones, 45 tokens,
ask for a 300-word explanation. **Power** is the whole board's input, read
from the INA232 monitor every 0.1 s and averaged over each phase; idle is the
10 s before each run, 11.4 to 12.1 W with the desktop session open.

| | DSP and 4 CPU cores | 4 CPU cores |
|---|---|---|
| Reading 2,632 tokens, tokens a second | 36.0, 36.4 | 9.6 |
| its power | 19.7 W | 16.2 W |
| energy a token, whole board | 0.54 to 0.55 J | 1.68 J |
| Writing after a 45-token prompt, tokens a second | 12.0 to 12.4, four runs of five | 2.1 |
| its power | 21.2 to 21.3 W | 16.1 W |
| energy a token, whole board | 1.7 to 1.8 J | 7.5 J |
| Writing after the long prompt, tokens a second | 9.95, 9.96 | 1.7 |

The DSP runs wrote 255 tokens after the short prompt and 119 after the long
one; the CPU, one run each, wrote 127 and 31. Both long DSP runs gave the
same text. Its first 119 tokens, all that was asked for, describe the
document correctly.

**One run of the five was slow, and why was not found.** The first short run
wrote 5.97 tokens a second at 17.2 W. It spent 97 ms a token waiting for
experts from the drive, against 11 to 12 ms in the other four. A new prompt
straight afterwards ran at full speed, and so did a run after six idle
minutes, so neither explains it alone.

The drive reached 54 °C and the board's hottest sensor 47 °C.

## 2026-12-24, a 35-billion-parameter model on the DSP's vector unit, with open tools

**Asked:** whether a language model runs on the DSP with nothing from
Qualcomm's Hexagon software development kit (SDK), and how fast against the
same engine on the CPU.

**It does, writing 11.3 to 15.4 tokens a second against 2.2 to 2.7 on the
CPU.** The DSP's matrix unit was left out of both programs.

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, restarted just before, MCU
image 0.6.14, the fan under Linux's control. The model is on an added drive,
which the stock board does not have: a 2-terabyte Sandisk Optimus 7100M in
the M.2 slot, ext4, with a heatsink.

**Engine:** [`zenodante/hexagon-qwen4-v75`](https://github.com/zenodante/hexagon-qwen4-v75),
MIT, at `d3d965e4f`, unmodified. Its Linux program ran as the login user, in
an unsigned DSP session. Built on the bench computer:

```
clang --target=hexagon -mv75 -mhvx -mhvx-length=128b -mhvx-ieee-fp \
  -DN_HVX_THREADS=4 -O3 -fPIC -ffreestanding -fno-builtin \
  -c src/qwen4_skel.c -o skel.o                       # upstream clang 21.1.8
ld.lld -shared -T src/hexagon_skel.lds -soname libqwen4_skel.so \
  -o libqwen4_skel.so skel.o
aarch64-linux-gnu-gcc -O3 -DQ4_LINUX_NPU -march=armv8.2-a+fp16+dotprod \
  src/qwen4_engine.c -lm -ldl -lpthread -o qwen4_ventuno        # GCC 11.4
```

`Q4_EXPERIMENTAL_HMX`, which adds the matrix unit, is not defined. SHA-256:
`libqwen4_skel.so` `529ff6fb…d30a`, `qwen4_ventuno` `cad80ada…da0d`.

**Model:** Qwen4-35B-A3B, a mixture of 256 experts a layer of which 8 are
used for each token, in 4-bit weights:
[`mlx-community/Qwen4-35B-A3B-oQ4e-mtp`](https://huggingface.co/mlx-community/Qwen4-35B-A3B-oQ4e-mtp),
Apache-2.0, revision `b2ba2a33a33b9885ec2795ad418bcf54735499d1`. Each
downloaded file matched its published hash. The engine's own scripts
repacked it, without its image part, and each packed file's hash was checked again on the drive.

**Runs:** the engine's four benchmark prompts, up to 120 tokens each, a new
process each time:

```
qwen4_ventuno --dir packed --dense qwen4_dense_q4.bin --chat --gen 120 \
  --prompt "…" --threads 4 --cache-mb 2100 --t2-mb 4096 --mtp 2 --spec-p 2 \
  --npu            # left out for the CPU, which ran under taskset -c 0-3
```

`--npu` shares the work between the DSP and four CPU cores; it is not the
DSP alone. `--mtp 2` drafts up to two tokens ahead and checks them. Tokens a
second:

| Prompt | DSP and CPU, writing, two rounds | CPU, writing | DSP and CPU, reading | CPU, reading |
|---|---|---|---|---|
| A tool call in JSON, 63 tokens | 15.41, 15.20 | 2.71 | 19.1 | 10.0 |
| A ring buffer in C, 42 tokens | 13.23, 13.27 | 2.27 | 17.3 | 9.2 |
| An explanation in English, 39 tokens | 11.30, 11.35 | 2.37 | 16.4 | 8.9 |
| An explanation in Chinese, 45 tokens | 12.18, 12.07 | 2.19 | 18.3 | 9.5 |

The CPU column is one round, at the best of the settings tried: without
drafting and without the core pinning it wrote 1.85 to 2.15. On the C
prompt, cut to 60 tokens and with 4 experts, 6 and 8 threads were slower
than 4. This is this engine's CPU path, not the fastest a CPU could do.

**The engine's faster setting changed an answer, so it is not used above.**
Its benchmark passes `--top-k 4 --eq4`, which uses 4 experts a token, not 8.
With that, the DSP answered the JSON prompt by saying it had no such tool, in
each of its six runs; with all 8 it wrote the correct call, as the CPU did
with either. The setting read prompts faster, 22 to 26 tokens a second, and
wrote 12.4 to 14.8, with one run at 4.4, the first after the restart.

**The answers can change from run to run.** The DSP and the CPU compute an
expert with different arithmetic, and the number of experts that fit in the
DSP's memory was 1,226 in some runs and 1,225 in others. Of the eight
prompt pairs, four at each setting, the three with the same count gave the
same text; of the five with different counts, one did.

**Not shown:** how good the answers are, beyond the JSON call and that the
others start sensibly. A long prompt and power are in the entry above. The DSP's own firmware is
Qualcomm's and closed. An earlier round was stopped by the script that ran
it, not by the engine, and gave no figures.

**The drive** the model runs from is measured in its own entry,
["the M.2 drive"](#2026-12-24-the-m2-drive-how-fast-it-is-what-limits-it-and-its-heat).
The model wrote no faster with the drive's faster settings.

## 2026-12-24, the M.2 drive: how fast it is, what limits it, and its heat

**Asked:** how fast an added drive in the M.2 slot reads and writes on this
board, and whether the board or the drive sets the limit.

**The drive reads at up to 7,120 MB/s on this board. Its maker claims up to
7,250 reading in order and 6,900 writing.** The 7,120 was with two of the
board's settings changed, from areas of the drive that hold almost nothing
but zeros. A stored file read at about 6,000 with the same settings. As the
board ships, the two were about 6,360 and 4,700 to 5,450. One writer writes
1 MiB blocks at 5,650 to 6,080 as the board ships, and held 5,961 over 215
GB.

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`. The drive is a 2-terabyte
Sandisk Optimus 7100M, ext4, which the stock board does not have. Its link
runs at the full rate and width both ends support, fourth generation on four
lanes.

**Speed,** past Linux's cache with `fio` 3.36, `libaio`, a 16 GiB file, about
5 s a test, one run each. "Bare" is the drive as fitted; before the second
run it got a heatsink and the board was restarted:

| Test | Bare | With a heatsink | Operations a second, with a heatsink |
|---|---|---|---|
| Read in order, 1 MiB, queue of 8 | 4,906 MB/s | 4,994 MB/s | 4,763 |
| Read in order, 1 MiB, one at a time | 815 MB/s | 2,207 MB/s | 2,105 |
| Write in order, 1 MiB, queue of 8, limited by the test (below) | 3,433 MB/s | 3,736 MB/s | 3,563 |
| Random read, 4 KiB, four readers with a queue of 32 | 1,880 MB/s | 1,717 MB/s | 419,291 |
| Random read, 4 KiB, one at a time | 20.9 MB/s | 28.7 MB/s | 6,995 |
| Random write, 4 KiB, four writers with a queue of 32 | not recorded | 1,112 MB/s | 271,576 |
| Random write, 4 KiB, one at a time | 4.8 MB/s | 16.6 MB/s | 4,042 |
| Random read, 1,728 KiB, four at a time | 4,884 MB/s | 4,816 MB/s | 2,722 |
| Random read, 1,728 KiB, one at a time | 837 MB/s | 1,172 MB/s | 663 |

1,728 KiB is the size of one expert of the 35-billion-parameter model above.
Deeper queues and four readers at once, in 1 MiB blocks, stayed below 4,700
MB/s. The tests that keep the drive busy came out within 10% of each other
with and without the heatsink. The ones that ask for one block at a time
changed the most, but the restart came between the runs too, so the heatsink
is not shown to be the reason.

Since then the board has been moved to run from this drive. A 2 GiB file read
in order with a queue of 32 gave 5,059 MB/s. The board's own storage, its
embedded MultiMediaCard (eMMC), gave about 300 MB/s reading and 176 writing
in 1 MiB blocks with a queue of 8.

**Writing, tested again on 2026-12-25.** The two writing figures in the table
are the test program's limit, not the drive's: `fio` was told to make new
random data for every block (`--refill_buffers`), and that took 77% of one
processor core. With the heatsink, the board running from the drive, no
setting changed, one run each of 12 to 19 GB into one file:

| Write in order, 1 MiB blocks | MB/s |
|---|---|
| New data for every block, one writer, queue of 8 | 3,773 and 3,813 |
| The same, two writers in separate areas | 5,996 |
| The same, three writers | 5,324 |
| Data made beforehand, one writer, queue of 8 | 5,921 and 5,654 |
| The same, queue of 32 | 6,078 |
| The same, four writers, queue of 8 each | 4,584 |
| The same, one writer, 128 KiB blocks, queue of 64 | 5,117 |

Two writers with new data for every block came as fast as one with data made
beforehand, so the drive gains nothing from the repeated blocks. One write of
215 GB ran at 5,961 MB/s for 36 s, between 5,552 and 6,193 in every 2 s, and
took the drive from 64 to 75 C. What keeps writing below the maker's 6,900
was not looked for; the two settings below were not tried for writing.

**Heat.** Without a heatsink, about two minutes of back-to-back tests took the
drive from 66 to 88 C, and a read test that had given 5,240 MB/s at the start
gave 2,979 at the end. The drive reports 90 C as its warning limit and 94 C
as critical. With the heatsink the tests in the table started at 37 C and
none ended above 51 C, though each was shorter and the drive was cooler to
begin with. The board's fan follows the processor's temperature, not the
drive's. The drive's own reading is in thousandths of a degree:

```sh
cat /sys/class/nvme/nvme0/hwmon*/temp1_input
```

**What holds the drive back** was looked for the same day with a small
program that reads a file past the cache, from 4 KiB or 2 MiB memory pages.
The CPU is not it: the rate was the same with every core held awake at full
clock. Megabytes a second, one run of 4 s each:

| Address translation, packet size | 32 reads of 1 MiB, 4 KiB pages | the same, 2 MiB pages | 4 reads of 1,728 KiB, 4 KiB pages |
|---|---|---|---|
| strict, 128 bytes: as the board ships | 4,714 | 5,371 | 4,172 |
| lazy, 128 bytes | 5,826 | 5,907 | 5,160 |
| strict, 256 bytes | 4,799 | 5,670 | 4,120 |
| lazy, 256 bytes | 5,947 | 5,987 | 5,033 |

Linux on this board clears the drive's entries in the memory protection unit
after every transfer; "lazy" (`DMA-FQ` in the drive's `iommu_group/type`)
clears them in batches, and lets the drive reach a buffer for a short time
after its release. That was worth 24%. Packets of 256 bytes, which both ends
support, were worth 1 to 6% at most, and read requests of 4,096 bytes
nothing. The model wrote no faster with lazy translation, 12.3 and 12.4
tokens a second.

**The board's path to the drive carries about 7,120 MB/s.** The table above
reads a stored file, and there the drive is the limit. Areas of the drive
that hold almost nothing but zeros read faster, at the same rate at 300, 1024
and 1500 GiB in; 32 reads of 1 MiB, 2 MiB pages, one run of 3 s each:

| Address translation, packet size | The model file | Nearly empty areas |
|---|---|---|
| strict, 128 bytes: as the board ships | 5,449 | 6,354 to 6,364 |
| lazy, 128 bytes | 5,953 | 6,727 to 6,733 |
| lazy, 256 bytes | 6,025 | 7,120 to 7,122 |

The link moves 7,877 MB/s before packet overhead, the rate of four fourth-generation lanes;
with about 24 bytes added to each 256-byte packet that leaves about 7,200.
Linux asks the chip's internal buses for the whole 7,877. So the shipped
settings, not the board's hardware, cost the empty areas 11%, and a stored
file stays near 6,000 because of the drive. Whether this drive reads stored
data faster in another computer was not tried.

With translation off altogether (`identity`) the drive did not start: its
first command timed out, and it came back after a restart. The board was left
as it ships.

**Data and link.** With 256-byte packets and strict translation, four of the
model's files read back with their recorded hashes. The link logged a few
errors that it corrected by itself, seven in all by the end of the settings
tests, and none it could not correct.

**Not shown:** the drive's speed in another computer, its speed when nearly
full, writing more than 215 GB at once, and any other drive.

## 2026-12-24, the 9B on the NPU after a restart: eight loads of eight

**Asked:** whether the 9-billion-parameter model's failure to load on the
NPU, six of seven attempts in the entry "2026-12-21, larger language models
through llama.cpp", came from the model or from the state the board was in.

**Before the restart** the board had been up 4 days 20 hours. Its kernel
log held 14 failed releases of DSP memory (`unmmap pt … ERROR`), all on
2026-12-22 from 02:43 to 03:41, and every `failed to map buffer` line came
after them. A test program that maps 256 MiB buffers for the DSP until one
is refused, or until it has mapped 14, stopped at 2, in both runs. After
the restart it mapped all 14, in all three runs.

**After the restart,** boot `b803c141…`, kernel `6.8.0-1093-qcom`, the
same model file (its SHA-256 checked again after a new download), the same
runtime image and wrapper, two NPU sessions (`GGML_HEXAGON_NDEV=2`,
`-dev HTP0/HTP1 -ngl 99`), first load 8 minutes or less after start-up:

- **Seven short runs** (`-p 64 -n 16 -r 1`), each a new container and a new
  load: seven loaded, in 13 to 16 s a run. Reading 66.75 to 68.49 tokens a
  second; writing 2.47 to 3.27.
- **The full benchmark** (`-p 512 -n 128 -r 3`) loaded as the eighth.

No release or mapping error was logged, and the remote processors read
`running` throughout.

| Model | NPU, reading a 512-token prompt | NPU, writing 128 | CPU 4 threads, reading | CPU 4 threads, writing |
|---|---|---|---|---|
| 9B | 85.94 ± 0.07 | 3.19 ± 0.05 | 14.65 ± 2.85 | 4.46 ± 0.01 |

The CPU figures are from the 2026-12-21 entry and were not run again. The
NPU reads 5.9 times faster and writes 1.4 times slower. Board power while
running, model loading included, was 15.87 W, from 8.29 W idle.

**So the failures came from the board's state, not the model's size.** The
order of the log lines, and the restart clearing it, fit DSP memory that
was never released. Which program left it, and whether the fault is the
driver's, was not traced; it did not come back in these eight loads.

## 2026-12-24, image 0.6.14: round trips timed again as the board ships

**Asked:** what a round trip takes with Linux's deep idle left as the board
ships, on the current image. The published figures were one run on image
0.3.3.

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, up 4 days 20 hours, the
desktop session idle; the MCU on image 0.6.14 (SHA-256 `1980615e…2c7a`),
the digital-to-analog converter off, `arduino-router` stopped. **Tool:**
`cov` 0.2.5, run as the login user:

```
cov usblink latency --sizes 1,224 --iters 1000                       # 20 runs
cov usblink latency --sizes 1,16,64,128,192,224,512,1000 --iters 1000   # 5 runs
```

Every echo in all 25 runs came back intact.

**The two headline sizes, 20 runs of 1000 calls each.** Times in
microseconds; each run gives one median:

| Size | Middle of the 20 medians | Lowest | Highest | Runs with a median above 1000 | Image 0.3.3, one run |
|---|---|---|---|---|---|
| 1 B | 221.9 | 195.2 | 1695.6 | 2 | 156.0 |
| 224 B | 227.8 | 210.6 | 1979.9 | 3 | 2879.4 |

**Every size, five runs:**

| Size | Middle of the 5 medians | Lowest | Highest |
|---|---|---|---|
| 1 B | 203.6 | 155.8 | 208.5 |
| 16 B | 206.1 | 201.5 | 216.1 |
| 64 B | 212.4 | 204.4 | 320.4 |
| 128 B | 236.2 | 208.5 | 637.3 |
| 192 B | 214.3 | 211.8 | 2088.2 |
| 224 B | 229.6 | 219.6 | 2229.7 |
| 512 B | 263.0 | 247.6 | 1929.7 |
| 1000 B | 496.0 | 278.1 | 2420.2 |

**A run is usually fast and now and then slow.** Most medians at 224 bytes
fall between 210 and 280 µs; a few fall between 1.6 and 2.3 ms, which is
the size of the 1.45 to 1.76 ms exit times Linux lists for its two deep
idle states. The 0.3.3 figure at 224 bytes looks like one of the slow
runs. What makes a run slow was not traced.

**Against stock Bridge,** whose one run gave 2757.6 µs at 1 byte and 4479.7
at 224: 12.4 and 19.7 times faster. Bridge was not timed again, and its
one run was on kernel `6.8.0-1078-qcom`.

**At 1 byte this is slower than the 0.3.3 run,** 221.9 against 156.0 µs.
None of the 20 runs was as fast as 156.0; one of the five was. Whether the
image, the kernel or the one run explains it was not tested.

**Not timed again:** round trips with deep idle held off, which needs
root. The 131.8 and 248.7 µs figures are still from image 0.3.3.

## 2026-12-21, larger language models through llama.cpp: 4B and 9B, and what each answered

**Asked:** whether the NPU pulls ahead of the CPU as the model grows, and
how answers change with size. Same board, runtime image, wrapper and
`llama-bench` settings as the entry below; only the model changes. Both
models are Apache-2.0, ungated, from the same family as the 0.8B, and
each file's SHA-256 matches the hash Hugging Face publishes for it:

| Model | File | Size | Parameters | Revision | SHA-256 |
|---|---|---|---|---|---|
| Qwen3.5-4B, 4-bit | [unsloth/Qwen3.5-4B-GGUF](https://huggingface.co/unsloth/Qwen3.5-4B-GGUF) `Qwen3.5-4B-Q4_0.gguf` | 2.40 GiB | 4.21 billion | `e87f1764` | `298fcb5fe7a77ccc79745ae24751560c5ac56874caff4bb39b1f2055bd72b8bb` |
| Qwen3.5-9B, 4-bit | [unsloth/Qwen3.5-9B-GGUF](https://huggingface.co/unsloth/Qwen3.5-9B-GGUF) `Qwen3.5-9B-Q4_0.gguf` | 5.00 GiB | 8.95 billion | `3885219b` | `17670346b4260ddcb0173965145155885024f3c9a4a24389a3370751edbcde24` |

**Speed**, tokens a second, mean of three; the 0.8B row is from the entry
below:

| Model | NPU, reading a 512-token prompt | NPU, writing 128 | CPU 4 threads, reading | CPU 4 threads, writing | CPU 8 threads, reading | CPU 8 threads, writing |
|---|---|---|---|---|---|---|
| 0.8B | 390.94 | 11.99 | 160.87 | 32.74 | 142.57 | 25.95 |
| 4B | 115.76 ± 0.78 | 5.17 ± 0.12 | 29.47 ± 0.01 | 7.89 ± 0.01 | 28.95 ± 0.10 | 6.54 ± 0.33 |
| 9B | did not load | did not load | 14.65 ± 2.85 | 4.46 ± 0.01 | 12.34 ± 0.80 | 3.67 ± 0.13 |

As the model grows, the NPU's lead in reading grows, from 2.4 to 3.9
times the faster CPU setting, and its deficit in writing shrinks, from
2.7 to 1.5 times slower. On the 4B the CPU still writes faster. Board
power while running, model loading included, was 16.33 W on the NPU and
15.23 W on 4 CPU threads for the 4B, and 14.87 W on 4 CPU threads for the
9B, from 8.4 to 9.1 W idle.

**The 9B on the NPU.** (Loaded on eight tries of eight after a restart:
"2026-12-24, the 9B on the NPU after a restart: eight loads of eight".)
One NPU session did not load it: llama.cpp gives
each session 3,355,443,200 bytes (3.1 GiB), smaller than the model.
Split across two sessions (`GGML_HEXAGON_NDEV=2`, `-dev HTP0/HTP1`), it
loaded once and ran a short test, reading 64 tokens at 63.10 tokens a
second and writing 16 at 3.07. It then failed to load on all six later
attempts, including the same command, each time with
`HTP0 buffer mapping failed : domain_id 3 size 259805184` and
`unable to allocate HTP0-REPACK buffer`. The free memory on Linux was
4716 MiB, with 12123 MiB available, at the time. Why the mapping failed after
one success was not traced. The remote processors read `running`
throughout.

**What each answered.** `llama-completion` on 4 CPU threads, greedy
(`--temp 0`), the model's own chat format with its thinking step left
empty, at most 220 tokens. The 9B needs `-c 2048`: without it,
`llama-completion` sizes the context to the model's full maximum, and the
kernel killed it for running out of memory with 11.66 GiB resident.

| Question | 0.8B | 4B | 9B |
|---|---|---|---|
| In two sentences, what does a USB bulk endpoint do? | wrong: called it "a device", and repeated itself | mostly right: high throughput over low latency, large transfers; one invented detail, "a single interrupt for each transfer block" | right: large transfers, integrity over speed, latency acceptable, file transfers and printing |
| A Python function for the median of a list | right; imports `math` without using it | right, with a docstring and two examples | right, with a full docstring; cut off by the 220-token limit in its examples |
| Bat and ball: total 1.10, the bat 1.00 more; the ball's cost? | right: 0.05 | correct working, cut off by the 220-token limit before the result | correct working, named it a trick question, cut off by the limit before the result |
| One-sentence summary of three sentences about this board | accurate, dropped USB | accurate and complete | accurate and complete |

On the NPU, the 0.8B gave the same answers as on the CPU, except in the
summary, which changed wording after a few words and gained the word
"high-resolution", which the text does not say; differing arithmetic
explains a different word being chosen, though that was not traced
token by token. Writing on the CPU ran at 32.5 to 33.1 tokens a second for
the 0.8B, 7.6 to 7.8 for the 4B and 4.5 to 4.6 for the 9B, matching
`llama-bench`.

Commands, as in the entry below with the model changed, and:

```
GGML_HEXAGON_NDEV=2 llama-bench -m /models/Qwen3.5-9B-Q4_0.gguf -dev HTP0/HTP1 -ngl 99 -p 64 -n 16 -r 1
llama-completion -m /models/Qwen3.5-9B-Q4_0.gguf -dev none -ngl 0 -t 4 -c 2048 -n 220 --temp 0 -no-cnv --no-display-prompt -p "<chat-formatted question>"
```

Not done: the 4B's and 9B's answers on the NPU; a longer limit, so the
bat-and-ball working reaches its result; and why the 9B's second NPU
session stopped mapping its buffer.

## 2026-12-21, a language model on the NPU and the CPU through llama.cpp

**Asked:** whether a real model, rather than synthetic layers, runs on the
neural processing unit (NPU) through an open runtime, and how it compares
with the board's central processing unit (CPU). No camera is involved.

**Runtime:** llama.cpp at upstream commit `f113e02d5` (build 9868, MIT),
as Arduino ships it in its App Lab image
`ghcr.io/arduino/app-bricks/llamacpp-npu-runner:0.11.2`, whose label
gives MPL-2.0 and [arduino/app-bricks-py](https://github.com/arduino/app-bricks-py)
as its source. It reaches the NPU through llama.cpp's own Hexagon backend:
`libggml-hexagon.so` on Linux loads the open FastRPC library
(`libcdsprpc.so`), and `libggml-htp-v75.so`, built from llama.cpp's own
source, runs on the digital signal processor (DSP). Qualcomm AI Engine
Direct (QNN) is not used. Building that DSP half needs Qualcomm's Hexagon
software development kit (SDK), which this entry did not do: it ran the
image's own copy. The image ran with `docker run` directly, not through
App Lab's service, with only `/dev/fastrpc-cdsp`, `/dev/dma_heap/system`
and a read-only models folder passed in.

**Model:** Qwen3.5-0.8B with 4-bit weights (`Qwen3.5-0.8B-Q4_0.gguf`,
473.21 MiB, 752.39 million parameters), Apache-2.0, from
[unsloth/Qwen3.5-0.8B-GGUF](https://huggingface.co/unsloth/Qwen3.5-0.8B-GGUF)
at the revision App Lab's model list pins, `f4db1b3e`. Its SHA-256,
`444406ddd926550c724ec18d5120a9d40ded44908a063b0e66e9a7e5464c652c`,
matches the hash Hugging Face publishes for that file. No account or
terms were needed to download it.

**Results:** `llama-bench`, three repetitions each, reading a 512-token
prompt and then writing 128 tokens. Board power is the INA232's input
reading every 0.1 s across the whole run, model loading included, so it
is not turned into energy per token:

| Where it runs | Reading the prompt, tokens a second | Writing, tokens a second | Board W while running | Board W idle before |
|---|---|---|---|---|
| NPU | 390.94 ± 10.02 | 11.99 ± 0.74 | 15.12 | 8.52 |
| CPU, 4 threads | 160.87 ± 0.09 | 32.74 ± 0.11 | 14.81 | 9.00 |
| CPU, 8 threads | 142.57 ± 0.56 | 25.95 ± 2.68 | 14.92 | 8.51 |

The NPU reads the prompt 2.4 times faster than the faster CPU setting and
writes 2.7 times slower. Why writing is slower was not traced: writing
takes one token at a time, and each step is handed to the DSP, but the
cost of a hand-over was not measured here. Why 4 CPU threads beat 8 was
not traced either. llama.cpp's DSP code already asks for the highest
clock itself (its `htp/main.c` turns dynamic clock scaling off and pins
the bus corner), so there was no vote to add.

The fan was off before the NPU and 8-thread runs and already on, at 2684
RPM, before the 4-thread run; all three ended with it at about 2680 RPM.
Every run exited 0 with no error from the Hexagon backend, and the remote
processors read `running` before and after.

Commands, through a wrapper that runs the image's tool with the devices
above and `-v $HOME/llm/models:/models:ro`:

```
llama-bench -m /models/Qwen3.5-0.8B-Q4_0.gguf -dev HTP0 -ngl 99 -p 512 -n 128 -r 3
llama-bench -m /models/Qwen3.5-0.8B-Q4_0.gguf -dev none -ngl 0 -t 4 -p 512 -n 128 -r 3
llama-bench -m /models/Qwen3.5-0.8B-Q4_0.gguf -dev none -ngl 0 -t 8 -p 512 -n 128 -r 3
```

Not done: a larger model; the time a single hand-over to the DSP takes
inside a writing step; energy per token with model loading left out; and
llama.cpp's NPU backend built from source here.

## 2026-12-21, the NPU in 8-bit integers, its power, and eight minutes at full clock

**Asked:** what the neural processing unit (NPU) does with an 8-bit
integer graph, what it costs in board power, and whether its full clock
holds under a sustained load. Same board and runtime as the two entries
below; `bench/npu/qnnbench.c` now also takes `--dtype int8`, and
`--hold SECONDS --window SECONDS` ([how both work](notes/bench/npu.md)).

**8-bit against 16-bit**, both with the `max` vote, each against QNN's
CPU backend in 32-bit floating point. Operations are counted as before,
two per multiply-add, whether floating-point or integer:

| Network | 16-bit median ms | billion operations a second | 8-bit median ms | billion operations a second | 8-bit over 16-bit | 8-bit's largest difference, relative |
|---|---|---|---|---|---|---|
| 8 3x3 convolutions, 56x56, 64 channels | 0.664 | 2784.1 | 0.202 | 9160.2 | 3.3x | 3.2e-2 |
| 8 fully connected 2048 to 2048, batch 256 | 5.015 | 3425.4 | 0.941 | 18251.2 | 5.3x | 2.5e-2 |
| 8 3x3 convolutions, 28x28, 256 channels | 2.047 | 3615.2 | 0.411 | 18016.0 | 5.0x | 2.8e-2 |

The 8-bit ranges are fixed, not calibrated: inputs in [-1, 1], every
layer's outputs in [0, 6], the weights across their own largest value.
After eight layers the outputs differ from the CPU's by at most 2.5 to
3.2% of the largest output; a 2-layer network differed by 1.1 to 1.3%,
one to two 8-bit steps. The 16-bit differences are unchanged from the
entries below.

**Board power**, from the board's INA232 input monitor as
[`notes/bench/power.md`](notes/bench/power.md) describes: a 5 s idle
reading taken by the program itself before each run, then the 28x28, 256
channel network back to back on the NPU alone for 30 s:

| Graph and vote | Idle W | Busy W | Added W | Inferences a second | Energy per inference, millijoules (mJ) | Billion operations a second per added W |
|---|---|---|---|---|---|---|
| 16-bit, no vote | 8.48 | 10.27 | 1.79 | 65.4 | 27.4 | 270.1 |
| 16-bit, `max` | 8.55 | 16.87 | 8.33 | 462.3 | 18.0 | 410.8 |
| 8-bit, `max` | 8.46 | 18.69 | 10.22 | 2313.0 | 4.4 | 1673.7 |

The added power is the whole board's response, the CPU core that feeds
the NPU, the memory and the fan included, as that note explains. The
fan, driven by this project's image as Linux's `emc2305` driver asks,
was off before the 8-bit run and ran at 102 of 255, about 2700
revolutions per minute (RPM), from 11 s into it.

**Eight minutes, 8-bit, `max`**, the same network, read every 30 s:

| | Lowest window | Highest window |
|---|---|---|
| Inferences a second | 2313.7 | 2320.9 |
| Board W | 18.60 | 18.75 |
| Hottest thermal zone, C | 44.9 | 46.8 |

1,112,158 inferences in 480 s, 2316.9 a second, 4.375 mJ each over a
10.14 W rise; the hottest zone was one of the NPU's own sensors
(`nsp-0-0-0-thermal`, `nsp-0-1-0-thermal`) throughout. No window fell
below the first by more than 0.31%, so nothing throttled in eight minutes
at the room's temperature, which was not measured.

Every run exited 0 with no error from the runtime, and the remote
processors read `running` after each.

Commands:

```
ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp ./qnnbench --net mlp --batch 256 --width 2048 --layers 8 --iters 30 --samples 4 --perf max --dtype int8
ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp ./qnnbench --net conv --hw 28 --channels 256 --layers 8 --iters 20 --samples 2 --backends htp --dtype int8 --perf max --hold 480 --window 30
```

## 2026-12-21, the NPU with a performance vote

**Asked:** how much of the neural processing unit (NPU) the runtime's
default leaves unused. The entry below, "the NPU on synthetic networks",
made no vote. Same board, runtime and networks; `bench/npu/qnnbench.c`
now takes `--perf svs|nom|turbo|max`, which votes through the Hexagon
Tensor Processor (HTP) backend's performance interface, documented in
Qualcomm's `QnnHtpPerfInfrastructure.h`: automatic clock and voltage
scaling off, performance mode, sleep off, the core's and bus's voltage
corners pinned to the one named, and the call path polling. Each vote is
made after the device is opened and before the graph is built, and its
identifier destroyed before the device is freed.

NPU alone, 16-bit floating point, median of 50 and 30 inferences:

| Vote | 8 3x3 convolutions, 56x56, 64 channels | | 8 fully connected 2048 to 2048, batch 256 | |
|---|---|---|---|---|
| | median ms | billion operations a second (GFLOP/s) | median ms | GFLOP/s |
| none | 3.809 | 485.6 | 29.159 | 589.2 |
| `svs` | 3.125 | 591.9 | 28.579 | 601.1 |
| `nom` | 0.804 | 2301.3 | 6.157 | 2790.3 |
| `turbo` | 0.672 | 2753.0 | 5.140 | 3342.6 |
| `max` | 0.662 | 2794.2 | 4.999 | 3436.3 |

Then at `max` against QNN's CPU backend, outputs compared:

| Network | NPU median ms | NPU GFLOP/s | CPU median ms | NPU over CPU | Largest difference, relative |
|---|---|---|---|---|---|
| 8 3x3 convolutions, 56x56, 64 channels | 0.704 | 2628.9 | 72.721 | 103x | 1.0e-3 |
| 8 fully connected 2048 to 2048, batch 256 | 5.011 | 3428.6 | 170.012 | 34x | 8.4e-4 |
| 8 3x3 convolutions, 28x28, 256 channels | 2.066 | 3580.6 | 179.406 | 87x | 8.1e-4 |

- **With no vote, the NPU runs about as at the lowest corner tried.**
  From `nom` up it is 4.7 to 5.8 times faster than with no vote.
- **The vote changes the speed and not the arithmetic**: each network's
  largest difference from the CPU is the same at `max` as with no vote,
  to every digit printed (0.0031793, 0.0035591, 0.0031863).
- **Every run exited 0 with no error from the runtime**, and the board's
  remote processors read `running` before and after.
- **Not measured:** power drawn, and whether these clocks hold over a
  sustained load. The runs were short; the first thermal zone read 37.9 to
  38.6 C across them.

Commands:

```
ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp ./qnnbench --net conv --hw 56 --channels 64 --layers 8 --iters 50 --samples 4 --backends htp --perf nom
ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp ./qnnbench --net conv --hw 28 --channels 256 --layers 8 --iters 20 --samples 2 --perf max
```

## 2026-12-21, image 0.6.14: every sample checked at 3.158 MHz, one channel and two

**Asked:** whether the claim "no block lost, every sample's value checked"
at 3.158 MHz rests on one run that did both. In the image 0.6.11 entry it
does not: there the values were checked by `cov acqstream run`, the reader
in Python, which lost blocks at those rates and checked the ones it got,
while the lossless runs were separate ones read by `covlink`.

Board: Ventuno Q, image 0.6.14 as released, `cov` 0.2.5. The older form
of the run, without `--pins`, so the image drives its own triangle on A0,
and on A1 with two channels. What was wired to A0 and A1 is not known:
with the DAC off, a collect read A0 at a median of 514 and A1 at 636,
matching neither the resistors of the earlier entries (2038 and 7). The
DAC drives both pins during the run either way; `probe_a0` and `probe_a1`
read 1530 to 1540 against a `dac_base` of 1536.

| Run | Blocks numbered | Received | Values checked | Failed the values check |
|---|---|---|---|---|
| `cov blocks run --rate 3158000 --seconds 5`, one channel | 47857 | 47857 | 47857 | 0 |
| `cov blocks run --rate 3158000 --seconds 5 --channels 2` | 79751 | 79751 by `covlink`; 51889 by the Python checker | 51889 | 0 |
| `cov covlink acq --rate 3158000 --seconds 5 --channels 2 --record FILE`, then `cov acqstream check FILE` | 79758 | 79758 | 79758 | 0 |

- **One channel: settled in one run.** `cov blocks run` received every
  block and checked every sample, with no failures. The checker in Python
  took 11.4 s of wall time for the 5 s run, catching up from `covlink`'s
  queue, whose high water was 25.7 MB.
- **Two channels through `cov blocks run`: not settled.** The link was
  lossless in C, but the Python checker fell behind past `covlink`'s 32 MiB
  queue and lost 27862 blocks of its own (`dropped=27862`, line
  `INCOMPLETE`); the 51889 it got all passed.
- **Two channels, recorded and checked afterwards: settled.** The
  recording, 81.6 MB, held every block, and `cov acqstream check` passed
  every sample with no failure, no gap and no bad interval.

So the claim holds at 3.158 MHz on one channel and two, read by `covlink`;
on two channels the check that covers every sample is the recording,
checked afterwards, as `QUICKSTART.md` says for rates above 110 kHz.
`cov acqstream release` afterwards: `ok: stopped, DAC off`.

## 2026-12-21, the NPU on synthetic networks

The neural processing unit (NPU), driven through Qualcomm AI Engine Direct
(QNN). Board: Ventuno Q, kernel `6.8.0-1093-qcom`, image 0.6.14 on the
microcontroller (not involved). Qualcomm's `qairt-libs` and
`qairt-dsp-binaries` 2.49.0 installed from `ppa:ubuntu-qcom-iot/qcom-ppa`
by the owner, which accepts Qualcomm's AI Stack License. Run as the user
`arduino`, no root, no container.

First, Qualcomm's own check, from `qairt-tools` unpacked with `dpkg -x`
into the user's home:

```
qnn-platform-validator --backend dsp --coreVersion --libVersion --testBackend
Core Version: Hexagon Architecture V75
Unit Test: Passed
```

Then `bench/npu/qnnbench.c` ([how it works](notes/bench/npu.md)), built
on the bench computer with `aarch64-linux-gnu-gcc` against the
`qairt-headers` 2.49.0 headers and run with
`ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp`. Each line builds one synthetic
network from fixed-seed weights, runs it on the Hexagon Tensor Processor
(HTP) backend in 16-bit floating point and on QNN's CPU backend in 32-bit,
and compares the outputs over every sample. The CPU backend is QNN's own,
not a tuned library, so its column says what QNN gets from the CPU, not
what the CPU can do. Floating-point operations count two per multiply-add.

| Network | Billion floating-point operations (GFLOP) per inference | NPU median ms | NPU GFLOP/s | CPU median ms | CPU GFLOP/s | NPU over CPU | Largest difference, relative |
|---|---|---|---|---|---|---|---|
| 4 fully connected 256 to 256, batch 1 | 0.0005 | 0.377 | 1.4 | 0.065 | 8.1 | 0.17x | 6.5e-4 |
| 8 fully connected 1024 to 1024, batch 64 | 1.07 | 3.208 | 334.7 | 11.095 | 96.8 | 3.5x | 9.3e-4 |
| 8 fully connected 2048 to 2048, batch 256 | 17.2 | 29.189 | 588.6 | 170.318 | 100.9 | 5.8x | 8.4e-4 |
| 8 3x3 convolutions, 56x56, 64 channels | 1.85 | 3.945 | 468.9 | 71.669 | 25.8 | 18x | 1.0e-3 |
| 4 3x3 convolutions, 112x112, 64 channels | 3.70 | 7.975 | 463.9 | 131.266 | 28.2 | 16x | 7.4e-4 |
| 8 3x3 convolutions, 28x28, 256 channels | 7.40 | 14.083 | 525.4 | 181.546 | 40.8 | 13x | 8.1e-4 |

- **Every run exited 0 with no error from the runtime**, and every
  comparison agreed to within about 0.1% of the largest output, which is
  what 16-bit floating point allows. About half of each output was
  non-zero, so the comparison covers real values, not ReLU zeros.
- **Preparing the graph runs on the board** through `libQnnHtpPrepare.so`:
  36 to 555 ms, growing with the weights. The first inference after it
  took 1.6 to 31.6 ms, against medians of 0.4 to 29.2 ms.
- **A tiny network is slower on the NPU**: 0.38 ms against the CPU's
  0.07 ms. Each NPU call crosses to the DSP and back; how much of the
  0.38 ms that crossing takes was not measured.
- **No power vote was made**, so the NPU ran at whatever clock the
  runtime's default chose; QNN's HTP performance settings may raise these
  figures. They did, by 4.7 to 5.8 times: "the NPU with a performance
  vote", above. No 8-bit integer graph was tried, which is the form the
  NPU is fastest at.

Before the program freed its context, device and backend itself, the HTP
backend printed errors at exit naming an undefined mutex handle and
"Failed to clean up hexNNGraph"; the results were the same. Freeing them
in reverse order before exit leaves the runtime's error log empty, and
every run above was made that way.

Command, for the third row:

```
ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp ./qnnbench --net mlp --batch 256 --width 2048 --layers 8 --iters 20 --samples 4
```

## 2026-12-21, release v0.6.14: rebuilt the same, flashed as released

**Asked:** whether the image and wheel published as release v0.6.14 come
from this source, and whether the released image is the one the board ran.

**The image.** `west build -p always` twice, into two empty folders, from
commit `7459c5b`, with `SOURCE_DATE_EPOCH=1797900074` (the commit time of
`13776b1`, the last change to `mcu/`, `shared/`, `boards/`, `zephyr/` and
`west.yml`): both `zephyr.bin` 118756 bytes, SHA-256
`1980615ec32061a03b35a21ba252a2b14842bcc2de4ae1cd1e85952af1bf2c7a`. Against
the image the board checks above ran (`a5ffdadd…f781`), 7 bytes differ,
all in the whoami `built` string, now `Dec 22 2026 00:41:14`: the compiler
takes `__DATE__` and `__TIME__` from `SOURCE_DATE_EPOCH`. The image's
printable strings hold no path, user or host name. Not shown: the same
build on another computer.

**The wheel.** `covlinkbuild.py --dynamic` then `covwheel.py wheel`,
twice: `covlink` `a8f01d70…71c2f0` and the wheel
`972d19d4963441bf850467a5a6513c4603ce5326656586f188c2af0dbaa12179` both
times, the wheel the board already had installed.

**On the board.** `cov-mcu-0.6.14.covimg`, the release asset itself, signed
over `1980615e…2c7a`, was flashed over the image above: read back matching,
`whoami` after 1.1 s, kept, Linux's session unbroken. Then, with the sine
still on A3 and the resistors on A0 and A1:

| Check | Result |
|---|---|
| `mcuwhoami --count 3` | 3 of 3 parsed with the token |
| `handshake blocks`, `handshake idle --sec 5` | both pass |
| `blocks run --pins A3 --rate 3158000 --seconds 5` | LOSSLESS, 47849 blocks |
| triangle on A0 at 500 kHz, `blocks run --pins A0 --rate 1000000 --seconds 3` | LOSSLESS, `shape=checked`, `bad_shape=0` |
| `blocks run --rate 1000000 --seconds 2`, 0.6.13's form | LOSSLESS; `acqstream release` turns the DAC off |
| `gpio` mode, write and read on D7 and D8 | each reply as asked; D8 followed its own pulls, not D7: the jumper had been taken off, so D7 driving D8 was not repeated |

## 2026-12-21, image 0.6.14: a 1 MHz sine on A3

**Board:** as in "image 0.6.14: D7 and D8 through the gpio verb" below.
**Signal:** a bench function generator's sine, set to 1 MHz, offset 1.55
V and amplitude 1.55 V (peak), straight to A3 on the `JANALOG` header, its
ground to the header's ground. The resistors on A0 and A1 and the jumper
from D7 to D8 still on. Test signal off.

**Asked:** whether a collect on A3, through ADC3, carries the voltage on
that pin, by recovering the frequency of a signal from outside.

**Level first.** The generator's first setting put 6.7% of 100 kHz
samples at 4095 and 2.1% at 0, so it was turned down before anything else
ran. At the setting above, 99990 samples at 100 kHz read 0 to 3981 codes,
0 to 3.21 V at 3.3 V full scale, with 1752 at 0: the trough at ground.

**Frequency.** `taskset -c 2 cov acqstream run --rate 3000000 --seconds 1
--pins A3 --dump F` numbered 9099 blocks of 330 samples and kept 5092, the
Python reader falling behind as at 100 kHz in "A0 and A1 undriven" below;
the blocks it kept are each contiguous. The dump's runs of consecutive
blocks, each Hann-windowed and transformed, the peak placed by a parabola
through the three bins around it:

| Runs | Samples | Strongest frequency |
|---|---|---|
| the longest, 296 blocks | 97680, 32.56 ms | 999997.8 Hz |
| the 86 of 8 blocks or more | 2640 or more each | median 999997.8 Hz, 999997.6 to 999998.0 Hz |

1 MHz to 2.2 parts per million, which is the generator's clock and the
MCU's together; this does not say which. Codes over the run: 0 to 4000,
mean 1941.8. The harmonics fold above 1.5 MHz at this rate and were not
measured.

**Lossless through `covlink`.** `cov blocks run --pins A3 --seconds 5`:

| Rate | Blocks numbered | Dropped | Verdict |
|---|---|---|---|
| 3 MHz | 45460 | 0 | LOSSLESS |
| 3.158 MHz, `actual_hz` 3157894.7 | 47854 | 0 | LOSSLESS |

## 2026-12-21, image 0.6.14: D7 and D8 through the gpio verb

**Board:** as in "image 0.6.14: A0 and A1 undriven" below. **Wiring:** a
jumper from D7 (`PB3`, the first pin of the lower digital header) to D8
(`PB4`, the last of the upper), and the resistors on A0 and A1 still on.

**Asked:** whether the `gpio` verb drives one header pin and reads another
through a wire, with the pins where Arduino's pinout puts them.

Each `cov gpio` command and the line it printed:

| Command | Printed |
|---|---|
| `mode D8 pull-down`, `mode D7 output --level 0`, `read D8` | `D8 pull-down 0` |
| `write D7 1`, `read D8` | `D8 pull-down 1` |
| `write D7 0`, `read D8` | `D8 pull-down 0` |
| both released, then `mode D7 pull-down`, `mode D8 output --level 0`, `read D7` | `D7 pull-down 0` |
| `write D8 1`, `read D7` | `D7 pull-down 1` |
| `write D8 0`, `read D7` | `D7 pull-down 0` |
| both released, then `mode D7 pull-up`, `read D7` | `D7 pull-up 1` |
| `mode D7 pull-down`, `read D7` | `D7 pull-down 0` |
| both released, `list` | all 57 pins released |

The level a `mode` reply prints is the pin's as it was before the new pull
took hold: `mode D7 pull-up` printed 0 and the `read` after it 1, and
`mode D8 pull-down`, the first command, printed 1. Read the pin after
changing its mode, not from the `mode` reply.

## 2026-12-21, image 0.6.14: A0 and A1 undriven with the test signal stopped

**Board:** Ventuno Q, the same boot, MCU image 0.6.14 (SHA-256
`a5ffdadd…f781`), the `cov` package 0.2.5 with `covlink` rebuilt from the
committed source (SHA-256 `a8f01d70…71c2f0`). **Wiring,** all on the
`JANALOG` header: A0 to `+3V3` through 10 kilohms and to ground through
10 kilohms, so about 1.65 V; A1 to ground through 10 kilohms. Nothing else
on any pin.

**Asked:** whether A0 and A1 are left undriven when the DAC's triangle is
stopped, which "image 0.6.14: the test signal its own call" below could not
show with nothing on the pins; and what voltage the converters' full scale
is, since the header pins' level was not recorded.

`cov dac stop`, then `cov acqstream run --rate 100000 --seconds 1 --pins
<pin> --dump F` on each pin; then `cov dac start --pins A0,A1 --rate
10000` and the same; then `cov dac stop` and the same again. The codes,
over 99990 to 100320 samples a stopped run:

| Triangle | A0, the divider | A1, to ground |
|---|---|---|
| stopped | 2016 to 2058, median 2038 | 2 to 11, median 7 |
| on, both pins | 1534 to 2562: base 1536, amplitude 1023 | 1534 to 2049: base 1536, amplitude 511 |
| stopped again | 2020 to 2055, median 2038 | 2 to 15, median 7 |

Stopped, each pin sits where its resistors put it, far from the DAC's base
of 1536, and returns there after the triangle runs; on, the DAC's output
overrides the 10 kilohms on both. A0's 1.65 V reading 2038 of 4095 puts
full scale at about 3.3 V; with a 1.8 V reference it would have read about
3750. A first try with A1 wired to `+3V3` by mistake read 4034 stopped,
which is that pin pulled up, and is not counted.

**The Python reader dropped blocks on a checked pin.** The runs above with
the triangle on were each missing about half their blocks, counted by the
MCU as `dropped`: blocks made while every send buffer was still waiting.
Repeated with `cov acqstream run`, no resistors changed:

| Triangle | Collect | Blocks numbered | Dropped |
|---|---|---|---|
| A0 at 10 kHz | A0 at 100 kHz | 303 | 159 |
| A0 at 10 kHz | A1 at 100 kHz, not checked | 303 | 0 |
| A0 and A1 at 10 kHz | A0 at 100 kHz | 303 | 157 |
| A0 and A1 at 100 kHz | A0 at 100 kHz | 303 | 0 |
| A0 at 1 MHz | A0 at 1 MHz | 3035 | 1119 |
| A0 and A1 at 1 MHz | A0 at 1 MHz | 3032 | 1050 |
| A0 at 500 kHz | A0 at 1 MHz | 3037 | 1237 |

The same four checked cases with `cov blocks run`, which reads through
`covlink`, for 2 s: triangle at 10 kHz, 100 kHz, 1 MHz and 500 kHz against
a collect at 100 kHz, 100 kHz, 1 MHz and 1 MHz, each LOSSLESS,
`shape=checked`, `bad_shape=0`, `dropped=0`. So the firmware keeps up and
the Python reader falls behind on a pin it checks, except with the triangle
at the collect's own rate. Why that case keeps up was not traced.

**Found on the way:** the `covlink` in the wheel installed for "image
0.6.14: the test signal its own call" was built two minutes before
`host/covlink.c` was changed to say `shape=deferred`, so on the board it
still said `shape=unchecked`. Rebuilt and reinstalled: `shape=deferred`,
then `handshake idle` passed and `mcuwhoami` 2 of 2.

## 2026-12-21, image 0.6.14: the test signal its own call, a collect on the pins asked for, and the gpio verb

**Board:** Ventuno Q, the same boot (`boot_id` `cd859787…`), Linux as
shipped, a desktop session logged in, nothing wired to any header pin.
**Images:** MCU 0.6.14 twice. The first build, 118748 bytes, SHA-256
`0ce7cec2919842f4b477af166947aa55c41c8db56358f0bcbc30dc902835e7be`, was
written over 0.6.13, read back matching and kept when it answered after
1.1 s; the checks below found three faults in it. The rebuild, 118756
bytes, SHA-256
`a5ffdaddb2388b5b0150335a41d36bf1a1c0e66a12bd698f3e3b9110fb03f781`, was
written over it the same way, read back matching and kept after 1.1 s, with
Linux's session unbroken both times. **Host:** the `cov` package 0.2.5,
with `covlink` built from the same tree. **Changed from 0.6.13:** the DAC's
triangle starts and stops by its own request (`acq` op 5), a collect names
its pins and leaves the DAC alone (op 4), op 3 stops a run and turns the
DAC off, and verb 0x0A reads and drives the header pins
([`PROTOCOL.md`](PROTOCOL.md), "Acquisition verb" and "GPIO verb"). A
request in 0.6.13's form gets 0.6.13's reply, triangle included.

**Asked:** whether each new request does what `PROTOCOL.md` says on the
board, whether every refusal names its reason, and whether 0.6.13's
behavior is unchanged.

**The first build's faults, all fixed in the rebuild:**

| Seen | Cause | Fix |
|---|---|---|
| After a run in 0.6.13's form and `cov acqstream release`, a triangle started with `cov dac start` was reported `test=held:A0` to the next collect, while `cov dac status` said it was on | the legacy run kept its claim on the DAC after it ended, so the next collect, stopping the run before it, stopped the triangle's timer | a run gives up the DAC when it ends or is stopped (`mcu/src/acq_run.c`) |
| A collect on A0 with the triangle on A0 never said its values were checked | a fully checked run printed no `shape=` word; a triangle at half the collect's rate was refused | any whole multiple is checked; the line says `shape=checked` (`python/cov/acqstream.py`) |
| A refused start printed `status=5 len=48` and no reason | `covlink` did not print the reply's text | it prints `reason:` with the firmware's text (`host/covlink.c`) |

**The rebuild,** each a `cov` command on the board:

| Command | Result |
|---|---|
| `blocks run --rate 1000000 --seconds 1`, `acqstream release`, `dac start --pins A0 --rate 500000`, then `blocks run --rate 1000000 --seconds 5 --pins A0` | LOSSLESS, `test=A0 shape=checked bad_shape=0`; `dac status` still on afterwards |
| `dac start --pins A0 --rate 1000000`, collect A0 at 1 MHz for 3 s | LOSSLESS, `shape=checked bad_shape=0` |
| the same triangle, collect A0 at 3 MHz for 3 s | LOSSLESS, `shape=checked bad_shape=0` |
| the same triangle, collect A3 at 1 MHz | LOSSLESS, `test=A0 shape=unchecked`: the triangle is not on A3 |
| `gpio mode D2 input`, then collect D2 | refused, `reason: pin 2 is held by the gpio verb; release it first` |
| collect A3 at 3.2 MHz | refused, `reason: pin 17 cannot be sampled at that rate by the converters that reach it` |
| collect A2 and A3 as a pair | refused, `reason: pin 16 cannot pair with the other: two pins must differ and both reach ADC1 and ADC2` |
| collect D2 at 100 kHz for 8 s, and during it `gpio mode D2 input` | `bulk link busy; asking over the serial port`, then `failed: pin 2 is sampled by a live acq run; stop it first`; the collect LOSSLESS, and `gpio list` shows D2 released after |
| `gpio mode 14 input`, `gpio mode 59 output` | `bad arguments: pin 14 is not a header pin this image drives`, and the same for 59 |
| `gpio read D25` on a released pin | `failed: pin 25 is released; set a mode first` |
| `gpio list` | 57 pins, every one released |
| collect D41 at 7.869 MHz, A3 at 3.158 MHz, each 2 s | LOSSLESS, both |
| `blocks run --rate 1000000 --seconds 1`, 0.6.13's form | LOSSLESS; `dac status` then says `held`, and `acqstream release` turns it off |
| `mcuwhoami --count 5` | 5 of 5 parsed with the token |
| `handshake blocks` | 1000 of 1000 blocks, 1000 rising edges and 1000 interrupts on the attention line, none lost |
| `handshake idle --sec 5` and `--sec 60` | no attention event or interrupt, no processor time used; the MCU's main loop woke twice in each |

On the first build, with nothing on any pin: D6 at 1 MHz and A0 with D2 as
a pair at 3.158 MHz were LOSSLESS, and with the triangle stopped A0's probe
read 524 codes against the DAC's base of 1536.

**Two wakes, not one.** `handshake idle` had passed on image 0.6.1 with one
main-loop wake, for the closing `hsstat` request ("2026-12-19, MCU image
0.6.1: the fan, the lights and the power button"). Since an image between
0.6.2 and 0.6.13, `usb_link.c` also wakes the main loop when an IN transfer
completes, for a sender waiting on a free slot, so that request's reply
wakes it a second time. The count was 2 at 5, 20 and 60 s, so it does not
grow with the time spent idle, and nothing else woke the MCU. `cov
handshake idle` now expects 2. It had not been run on any image since
0.6.1.

**Not shown here:** that A0 and A1 are undriven while the triangle is
stopped, which needs a known source on the pin; a signal from outside on
any pin, such as a 1 MHz sine on A3; a jumper from A0 to A3 carrying the
triangle; the `gpio` verb driving one pin and reading another.

## 2026-12-21, image 0.6.13: test frames built in place, filled and checked a word at a time

**Board:** Ventuno Q, the same boot (`boot_id` `cd859787…`), Linux as
shipped, load average 0.1 to 0.2, a desktop session logged in. **Image:**
MCU 0.6.13, 114204 bytes, SHA-256
`4f73f6767df232ac51d7c1f4b21777eaad546714c3b1188a166d3f499bf2eb5f`, signed
as `cov-mcu-0.6.13.covimg`, the same Zephyr and patches. `tools/mcuflash.py
flash` wrote it over 0.6.12, read it back matching, and kept it when it
answered after 1.1 s. **Changed from 0.6.12:** the `stream` request builds
each chunk's header and data straight into the transfer and frames it there
(`linkf_encode_in_place()`, `linkst_tx_build_test()`), where 0.6.12 built
the data in one buffer and copied it twice; the test data is filled, and
the `sink` request's data checked, a 32-bit word at a time, 16 bytes a
pass, each word one `UADD8` on the Cortex-M33 (`shared/linkstream.c`); and
the stream selftest runs at start, its result on the status page. **Host:**
`covlink` built from this tree (`32a2dad1…`), the same frame building and
word check, run by `cov linksweep` from this tree with `--cpu 2`, 4
megabytes (MB) of data a run, every setting twice; medians of the two.

**Asked:** what building in place and the word-wide fill save on the MCU,
and the two directions' rates with the reader held on one fast core.

**Why core 2.** Cores 0 to 3 are Cortex-A78C; 2 and 3 run to 2.36 GHz,
0 and 1 to 2.11 GHz, and the USB controller's interrupt, `dwc3`, is
handled on core 0 (`/proc/interrupts`). The 0.6.12 runs were not pinned, so
their Linux-side times are not a like-for-like baseline for these; the
MCU's own times, building and sending, are.

**Checks first.** The status page's "Test data written and checked by"
read `UADD8, selftest passed`. The image's disassembly has `uadd8` in both
loops and no call to a copy in `stream_verb`. 484 runs of the sweep, 0
failed: every chunk arrived, in order, with its data intact.

**MCU to Linux**, the same grid as 0.6.12. A selection:

| Chunk | Bytes a transfer | In flight | µs a transfer | MB/s | Building | Sending |
|---|---|---|---|---|---|---|
| 249 | 260 | 1 | 62.5 | 3.98 | 7% | 91% |
| 249 | 260 | 4 | 38.3 | 6.49 | 11% | 86% |
| 249 | 3900 | 4 | 99.6 | 37.45 | 73% | 21% |
| 1011 | 1024 | 1 | 125.2 | 8.07 | 11% | 88% |
| 1011 | 1024 | 4 | 83.5 | 12.10 | 28% | 70% |
| 1011 | 2048 | 1 | 125.2 | 16.14 | 22% | 77% |
| 1011 | 2048 | 4 | 83.6 | 24.17 | 43% | 55% |
| 1011 | 4096 | 1 | 125.6 | 32.17 | 44% | 55% |
| 1011 | 4096 | 4 | 113.3 | 35.65 | 48% | 50% |
| 64 | 4048 | 4 | 170.0 | 20.30 | 79% | 9% |

Building and sending are shares of the run's time on the MCU's clock.
Fitted over all 212 stream runs, building a frame costs 1.36 µs plus
14.7 ns a data byte, R squared 0.79; 0.6.12's fit was 1.64 µs plus 41.9 ns.
A frame of 1011 data bytes took 16.3 µs on average, from 13.3 to 23.7 µs,
where 0.6.12's took 44.0 µs. The spread within one size is what lowers R
squared; what makes it was not traced. With one transfer in flight, every
transfer from 1024 to 4096 bytes took 125.1 to 126.2 µs, one microframe,
where 0.6.12 took 200.7 µs at 4096 bytes. The fastest settings were 37.45
MB/s, 249-byte chunks, and 35.65 MB/s, 1011-byte chunks, both 4096-byte
transfers and four in flight; two in flight came within 1% of four at
4096 bytes.

**The direct memory access (DMA) burst**, 1011-byte chunks: bursts of 4, 8 and 16 words and
unspecified length gave 35.44 to 35.54 MB/s at four in flight, single words
33.09.

**Linux to MCU**, the same grid as 0.6.12. Fitted, as shipped, residuals
root mean square (RMS):

| Receive buffer | Fixed | A KiB | R squared | Residuals, RMS |
|---|---|---|---|---|
| 512 bytes | 821 µs | 78.2 µs | 0.980 | 153 µs |
| 1024 bytes | 797 µs | 61.2 µs | 0.973 | 140 µs |
| 2048 bytes | 785 µs | 55.3 µs | 0.974 | 125 µs |
| 4096 bytes | 779 µs | 53.7 µs | 0.976 | 116 µs |

The highest rate was 16.25 MB/s, 64 chunks of 1011 bytes to a write into
4096-byte buffers.

**Deep idle held off**, as for 0.6.12:

| Receive buffer | Fixed | A KiB | R squared | Residuals, RMS |
|---|---|---|---|---|
| 512 bytes | 112 µs | 71.8 µs | 0.998 | 56 µs |
| 4096 bytes | 113 µs | 45.9 µs | 0.9995 | 19 µs |

The highest rate was 21.24 MB/s, 64 chunks of 1011 bytes to a write into
4096-byte buffers. The stream with deep idle held off, 249 and 1011-byte
chunks: every setting within 0.4% of the runs above but one, 260-byte
transfers four in flight, 1.8% faster.

Why: [`notes/mcu/usb_link.md`](notes/mcu/usb_link.md), "Setup and
transfer".

## 2026-12-21, image 0.6.12: transfer size swept both ways, each transfer's cost split

**Board:** Ventuno Q, the same boot (`boot_id` `cd859787…`), Linux as
shipped, load average 0.1 to 0.3, a desktop session logged in. **Image:**
MCU 0.6.12, 110968 bytes, SHA-256
`a182ab7915a6e29fc5820c2477286213bea9b2b22ff90ca8b2b623a58b829aa2`, signed
as `cov-mcu-0.6.12.covimg`, the same Zephyr and patches. `tools/mcuflash.py
flash` wrote it over 0.6.11, read it back matching, and kept it when it
answered after 0.6 s. **Changed from 0.6.11:** the `stream` request may
set the bytes a transfer carries, the transfers in flight and the USB
controller's direct memory access (DMA) burst, and its reply then adds the
MCU's time building frames and sending them; the `sinkstat` request may set
the size of the receive buffers (`PROTOCOL.md`). The short forms are
unchanged. **Host:** `covlink` built from this tree
(`c79b4948…`), with `--xfer`, `--inflight`, `--burst` and `--out-bytes`,
run by `cov linksweep` from this tree, 4 megabytes (MB) of data a run, every
setting twice; medians of the two.

**Asked:** what a transfer costs whatever it carries, and what each byte
costs, each way; and whether the DMA burst, the receive buffers and
Linux's deep idle change either.

**Checks first.** The short `stream` and `sink` forms behaved as on 0.6.11:
20.61 MB/s for 20000 chunks of 1011 bytes in 5001 transfers, and the
converter lossless at 1 MHz. 504 runs of the sweep, 0 failed: every chunk
arrived, in order, with its data intact.

**MCU to Linux**, `stream`, 64 to 1011 data bytes a chunk, transfers capped
at 512 to 4096 bytes, one, two or four in flight, burst of four words. A
selection of the 60 settings:

| Chunk | Bytes a transfer | In flight | µs a transfer | MB/s | Building | Sending |
|---|---|---|---|---|---|---|
| 249 | 260 | 1 | 61.0 | 4.08 | 28% | 70% |
| 249 | 260 | 4 | 41.0 | 6.07 | 28% | 68% |
| 1011 | 1024 | 1 | 125.2 | 8.07 | 31% | 67% |
| 1011 | 1024 | 4 | 81.6 | 12.39 | 62% | 36% |
| 1011 | 2048 | 1 | 125.2 | 16.14 | 63% | 35% |
| 1011 | 2048 | 4 | 112.7 | 17.93 | 88% | 10% |
| 1011 | 4096 | 1 | 200.7 | 20.13 | 87% | 11% |
| 1011 | 4096 | 4 | 197.4 | 20.47 | 89% | 9% |
| 64 | 4048 | 4 | 277.4 | 12.44 | 83% | 5% |

Building and sending are shares of the run's time on the MCU's clock.
Fitted over all 120 runs, building a frame costs 1.64 µs plus 41.9 ns a data
byte, residuals 6.0 µs root mean square (RMS). With one transfer in flight,
every transfer that ended on a whole packet, 512, 1024 or 2048 bytes, took
125 µs; transfers that ended short took 61 µs at 260 bytes, 100 at 780 and
112 at 975. Two in flight matched four within 1% everywhere but the
512-byte transfers.

**The DMA burst**, 1011-byte chunks, transfers of 1024 to 4096 bytes: fixed
cost 87.2 to 87.7 µs and 26.8 to 27.1 µs a kibibyte (KiB) at one in flight,
38.6 to 40.9 µs and 38.7 to 39.5 µs a KiB at four, for single words,
unspecified length and bursts of 4, 8 and 16 words alike.

**Linux to MCU**, `sink`, 64 to 1011 data bytes a chunk, 1 to 64 chunks a
write, receive buffers of 512 to 4096 bytes. Fitted, as shipped:

| Receive buffer | Fixed | A KiB | R squared | Residuals, RMS |
|---|---|---|---|---|
| 512 bytes | 599 µs | 122 µs | 0.945 | 403 µs |
| 1024 bytes | 669 µs | 96 µs | 0.913 | 405 µs |
| 2048 bytes | 622 µs | 83 µs | 0.897 | 390 µs |
| 4096 bytes | 622 µs | 78 µs | 0.874 | 407 µs |

The two runs of a setting differed by up to three times. The highest rate
was 12.92 MB/s, 64 chunks of 1011 bytes to a write into 4096-byte buffers.

**Deep idle held off.** `covlink --idle-off`, run as root, writes a zero
to `/dev/cpu_dma_latency` for the run (Phase 4). Fitted:

| Receive buffer | Fixed | A KiB | R squared | Residuals, RMS |
|---|---|---|---|---|
| 512 bytes | 110 µs | 105 µs | 0.998 | 96 µs |
| 4096 bytes | 88 µs | 70.6 µs | 0.994 | 98 µs |

A write of one 64-byte chunk took 125 and 134 µs. The highest rate was
14.24 MB/s, 16 chunks of 499 bytes to a write into 4096-byte buffers. The
stream with deep idle held off, 249 and 1011-byte chunks: every time a
transfer within 1% of the runs above.

Why: [`notes/mcu/usb_link.md`](notes/mcu/usb_link.md), "Setup and
transfer".

## 2026-12-21, image 0.6.11: the digital-to-analog converter stepped by its own timer, after the sample

**Board:** Ventuno Q, the same boot (`boot_id` `cd859787…`), Linux as
shipped, `cov` 0.2.4. **Image:** MCU 0.6.11, 109220 bytes, SHA-256
`411601304d8bcd16f3c5db972fd7ea2adcae8854b4afb43c3ae78c19506ff05b`, signed
as `cov-mcu-0.6.11.covimg`, the same Zephyr and patches. `tools/mcuflash.py
flash` wrote it over 0.6.10, read it back matching, and kept it when it
answered after 1.1 s; the Linux session was unbroken. **Changed from
0.6.10:** the digital-to-analog converter (DAC) steps its triangle on TIM7,
which counts with TIM6 and updates 36 timer clocks after it with 6.5
sampling cycles and 60 with 12.5, so each step comes after the converter's
sampling window closes; and every run that does not take turns puts the
kernel clock selection back on the bus clock (`notes/mcu/acq_run.md`, "The
outliers").

**Asked:** whether the values check now holds on paced runs, from a fresh
start and after a run that takes turns, and whether anything else changed.

**The values.** `cov.acqstream run`, 1 s a run, the reader in Python, which
loses blocks at these rates and checks the ones it gets:

| Rate | Channels | Mode | Blocks checked | Failed |
|---|---|---|---|---|
| 100 kHz | 1 | paced | 303, lossless | 0 |
| 1, 2, 2.4, 2.424, 3 and 3.158 MHz | 1 | paced | 1,464 to 2,156 a run | 0 in every run |
| 1, 2, 2.4 and 3.158 MHz | 2 | paced | 1,468 to 1,768 a run | 0 in every run |
| 3.2 MHz | 1 | turns | 1,792 | 336 |
| 5 MHz | 1 | turns | 1,448 | 780 |
| 7.869 MHz | 1 | turns | 2,060 | 940 |
| 1, 2.4 and 3.158 MHz, after a turns run at 3.2 MHz | 1 | paced | 1,652 to 2,295 a run | 0 in every run |

Recorded blocks, each sample against a least-squares line through its 32
neighbors, 120 blocks a rate:

| Paced, one channel | Root mean square (RMS) error | 99th percentile | Largest | Beyond 15 codes |
|---|---|---|---|---|
| 1 MHz | 1.2 codes | 3.1 | 5.8 | 0% |
| 2.4 MHz | 1.3 | 3.2 | 6.4 | 0% |
| 2.424 MHz | 1.3 | 3.4 | 6.6 | 0% |
| 3.158 MHz | 6.5 | 19.7 | 23.7 | 5.5% |
| 3.158 MHz, after turns at 3.2 MHz | 6.5 | 19.7 | 23.5 | 5.5% |

On 0.6.10 the same measure gave 11.2 to 16.5 codes RMS and 43 to 60 at the
largest at every paced rate. At 3.158 MHz alternate samples still sit about
4.5 codes either side of the line. Taking turns at 5 and 7.869 MHz gave
13.3 and 13.5 codes RMS and 61 and 60 at the largest, as before.

**Everything else.** `covlink acq`, 5 s a run: lossless at 1, 2 and 3.158
MHz on one and two channels, and at 3.2, 5, 6.234 and 7.869 MHz taking
turns, each within 20 blocks of 0.6.10's count, none refused on its
interval; 8 MHz on one channel and 3.2 MHz on two refused with status 3.

## 2026-12-21, image 0.6.10: the converters clocked by the second phase-locked loop while they take turns

**Board:** Ventuno Q, the same boot as the entries for 0.6.9 (`boot_id`
`cd859787…`), Linux as shipped, `cov` 0.2.4. **Image:** MCU 0.6.10, 109068
bytes, SHA-256
`da87c329a8199901851ceb677c0d87db40c71527ec71747e47028ba50da9d109`, signed
as `cov-mcu-0.6.10.covimg`, built from Zephyr v4.5.0 with the same four
patches. `tools/mcuflash.py flash` wrote it over 0.6.9, read it back
matching, and kept it when it answered after 0.6 s; the Linux session was
unbroken. **Changed from 0.6.9:** with one channel above 3.158 MHz, where
ADC1 and ADC2 read PA4 in turn, the converters run from the second
phase-locked loop's (PLL2's) R output, set for each run to 19 x 240 MHz
divided by the timer clocks a pair of samples takes at the rate asked. The
rate becomes 2 x 240 MHz divided by a whole number, as every other rate is
240 MHz divided by one, and up to 7.869 MHz, where the converter clock
reaches the datasheet's 75 MHz. The modes the timer paces are unchanged
(`notes/mcu/acq_run.md`, "The converters' clock").

**Asked:** whether the pair now runs at the rate asked, whether the modes
the timer paces are unchanged, and whether the triangle's values check
holds while the converters take turns.

**The rate.** `covlink acq`, the reader in C, 5 s a rate, one channel:

| Asked | In the reply | Blocks | Rate the block count gives | Refused on interval | Lost |
|---|---|---|---|---|---|
| 3.2 MHz | 3.200000 MHz | 48,489 | 3.2003 MHz | 0 | 0 |
| 4 MHz | 4.000000 | 60,619 | 4.0009 | 0 | 0 |
| 5 MHz | 5.000000 | 75,770 | 5.0008 | 0 | 0 |
| 6.25 MHz | 6.233766 | 94,470 | 6.2350 | 0 | 0 |
| 7 MHz | 6.956522 | 105,418 | 6.9576 | 0 | 0 |
| 7.8 MHz | 7.741935 | 117,323 | 7.7433 | 0 | 0 |
| 7.868852 MHz | 7.868852 | 119,256 | 7.8709 | 0 | 0 |

The block count gives the rate as blocks x 330 samples / 5 s, so it counts
the run's few milliseconds past 5 s too: it sits 0.01 to 0.03% above the
reply at every rate, as a 1 MHz run the timer paces did, 15,153 blocks for
1.0001 MHz. Every block's median measured interval matched the reply's to
the microsecond, and none was refused on its interval, where on 0.6.9 every
block from 3.33 to 4.29 MHz was. 7.9 MHz was taken and ran at 7.868852 MHz,
since it rounds to the same 61 timer clocks a pair; 8 MHz was refused with
status 3.

**The modes the timer paces.** One channel at 1, 2 and 3.158 MHz, and two at
1, 2 and 3.158 MHz, were lossless, each within 6 blocks of 0.6.9's count at
the same rate; 3.2 MHz on two channels was refused with status 3. Turns
at 5 MHz, then paced at 2 MHz, turns at 7.869 MHz and paced at 1 MHz, 3 s
each, were all lossless, so the clock moves both ways between runs.

**The values.** `cov.acqstream`, the reader in Python, fits the triangle in
each run's first block and predicts every later one. It cannot keep up at
these rates and lost most blocks, which leaves the check on the rest:

| Rate | Mode | Blocks checked | Failed the values check |
|---|---|---|---|
| 1 MHz | paced | 3,240 | 1 |
| 3.158 MHz | paced | 3,992 | 3,992 |
| 3.2 MHz | turns | 2,836 | 451 |
| 5 MHz | turns | 3,316 | 1,819 |
| 7.869 MHz | turns | 3,040 | 836 |

Every block at 3.158 MHz failed with the converters on the bus clock, so the
failures are not from PLL2. Blocks recorded at 2, 2.35, 2.4, 3.158 and 5 MHz
show what fails. Fitted to a straight line, a block climbs or falls 1.000
codes a sample at every paced rate and 0.500 at 5 MHz in turns: two samples
to each step of the triangle, as the reply's samples per trigger says, which
holds only if the pair runs at the rate the timer steps the triangle. The
codes span 1505 to 2585 at every rate: the triangle's 1536 to 2559, and
the worst samples either side of it. What exceeds the check is the single
worst sample. The check refuses a block whose largest distance from the
prediction exceeds 48 codes; the largest distance from a block's own line,
in the median block, was 41 codes at 2 MHz, 52 at 3.158 MHz and 48 at 5
MHz. At 2 MHz every
eighth sample reads 20 to 30 low, the pattern recorded in Phase 6; at 3.158
MHz samples also read up to about 45 high.

**The outliers, traced the same day.** `cov.acqstream run --dump` recorded
0.5 s of blocks at each rate; each sample was compared with a
least-squares line through its 32 neighbors.

- Paced, the error repeats every 8 samples: odd samples on the line, every
  second sample about 7 codes low, every fourth about 17, every eighth 30
  to 40, which is the count of the digital-to-analog converter's (DAC's)
  bits flipping at the step. Outliers
  beyond 15 codes were 8.5 to 9% of samples in each eighth of a block at 2
  MHz, half high and half low.
- 100 kHz, 1 MHz and 2.4 MHz recorded one after another gave the same root
  mean square (RMS) error, 14.2 codes; 2.424 MHz, 6.5 sampling cycles where
  2.4 MHz has 12.5, gave 11.2.
- A paced 1 MHz run after a run that took turns, which leaves the kernel
  clock selection on PLL2 at that run's frequency:

| Turns run before it | PLL2 left at | RMS error | Blocks failing the values check |
|---|---|---|---|
| 7.869 MHz | 74.75 MHz | 12.0 codes | 0 of 968 |
| 6.316 MHz | 60.0 MHz | 13.2 | 644 of 974 |
| 5 MHz | 47.5 MHz | 14.2 | 1,009 of 1,024 |
| 3.2 MHz | 30.4 MHz | 16.5 | 1,076 of 1,076 |
| 7.869 MHz, again | 74.75 MHz | 12.0 | 12 of 920 |

Nothing in a paced run uses PLL2 but the DAC, through that selection, so
the DAC is clocked by it. The DAC steps 7 of its cycles after the timer
edge that starts the converter's sampling, and the errors fit the step's
distance from the end of the sampling window
(`notes/mcu/acq_run.md`, "The outliers"). Taking turns at 5 MHz, the RMS
error was 12.3 codes with no pattern by sample index.


## 2026-12-20, image 0.6.9: the USB controller's own direct memory access, and four sends in flight

**Board:** Ventuno Q, the same boot as the next three entries (`boot_id`
`cd859787…`), Linux as shipped, `cov` 0.2.4. **Image:** MCU 0.6.9, 108580
bytes, SHA-256
`e20d17a2cd6f28b9ef905ceb52d4e0236587fc05aff69c7556969a17acc2be38`, signed
as `cov-mcu-0.6.9.covimg`, built from Zephyr v4.5.0 with this repository's
four patches to its STM32 USB driver (`zephyr/patches/`, applied by `west
patch apply`). `tools/mcuflash.py flash` wrote it over 0.6.8, read it back
matching, and kept it when it answered after 0.6 s; the Linux session was
unbroken. **Changed from 0.6.8:**

- The Universal Serial Bus (USB) controller moves packets between its
  first in, first out (FIFO) buffers and memory with its own direct memory
  access (DMA) engine. Patch 0004 arms the status stage of a control read
  for zero bytes, without which an image with DMA on did not enumerate
  (`notes/mcu/usb_dma.md`).
- Four IN transfers queued with the driver, where there was one. Patch 0001
  closes the race that made more than one stall the link; the sends have a
  buffer pool of their own, and the driver's message queue is 16 deep
  (`notes/mcu/usb_link.md`, "Several transfers in flight").
- The link's IN endpoint has a transmit FIFO of three packets, from patch
  0002, where it had one.
- Patch 0003 masks the controller's interrupt for an endpoint receiving
  from the host answering not acknowledged (NAK), which nothing handles.

**Asked:** whether 0.6.9 enumerates with DMA on, and what DMA and the deeper
queue give.

**Enumeration.** Linux numbered the device twice during the flash, as in
seven of the ten earlier flashes this boot, so the flasher's sequence and
not DMA causes it. It came up as `1209:0001` "Ventuno Q MCU" with all four
interfaces. Linux's CAN driver bound all three channels; it sends a
control write as it binds, whose data stage is a receive on endpoint 0 by
DMA. It also logged `Couldn't send data format (err=-32)` probing interface
1.3, the link, which it did on every enumeration of 0.6.8 too. The serial
port answered 20 of 20 identity requests, and `tools/canloop.py` passed 200
of 200 frames, 100 of them flexible data rate, on each of `can0` to `can2`.

Registers read over Serial Wire Debug (SWD) while the image ran:

| Register | Value | Meaning |
|---|---|---|
| `GAHBCFG` | `0x00000027` | DMA on |
| `GDFIFOCFG` | `0x03EE0400` | the DMA's FIFO base set |
| `DIEPTXF4` | `0x018001C2` | the link's transmit FIFO, 384 words |
| `DOEPMSK` | `0x0000002B` | the receive NAK interrupt masked |
| `DOEPCTL0` | `0x80028000` | endpoint 0 armed for the next setup packet |

**Link.** `covlink stream --count 20000 --size 1011`, twelve times: every
run complete, none lost, 21.046 to 21.091 megabytes (MB) a second, in 5001 transfers of up to
4096 bytes, and 308 to 320 ms of the reader's processor time a run. 0.6.7
streamed 14.25 to 14.61 MB/s. `covlink sink`, 20000 frames, two rounds, none
lost:

| Frame payload, frames a send | Round 1, MB/s | Round 2, MB/s |
|---|---|---|
| 499, 1 | 1.062 | 0.706 |
| 499, 16 | 6.860 | 11.481 |
| 507, 1 | 1.449 | 2.098 |
| 507, 16 | 5.270 | 15.134 |
| 1011, 1 | 2.493 | 2.975 |
| 1011, 16 | 9.803 | 8.342 |

The rounds differ by up to three times, so the sink's rate is not settled
by these runs. `cov usblink lengths` sent every request length from 8 to
1024 bytes, 1014 of 1014 answered. The Python reader in `cov usblink`
received 1.90 MB/s and sent 2.43.

**Converter.** `covlink acq` swept one and two channels, 5 s a rate. One
channel was lossless to 3.158 MHz, and above it as the 0.6.8 entry
describes, with no block dropped any more. Two channels were lossless at 2,
2.4, 3 and 3.158 MHz, where 0.6.8 lost blocks above 2.4 MHz; 3.2 MHz was
refused with status 3.

**Load.** The method of the 0.6.7 entry, as `loadrun069.sh`, outside the
repository, with a stream long enough to last the 8 s of program-counter
sampling. Runs of 10 s, all lossless, at most 5 blocks waiting. Records under
`img069/` in this board's folder of records.

| Run | Transfers | Reader's processor time | MCU busy | MCU busy on 0.6.7 |
|---|---|---|---|---|
| idle | | | 0.0% | 0.0% |
| stream, 1011 bytes, 21.112 MB a second | 55001 | 3.48 s | 100% | 81.9% |
| one channel, 3.158 MHz | 23925 | 2.03 s | 38.8% | 48.8% |
| two channels, 2 MHz | 25254 | 2.11 s | 41.2% | 50.9% |
| two channels, 2.4 MHz | 30306 | 2.41 s | 48.7% | 50.9%, a fifth of the blocks lost |
| two channels, 3 MHz | 37884 | 2.77 s | 61.9% | 55.5%, a third lost |
| two channels, 3.158 MHz | 39876 | 2.84 s | 65.1% | |

In the stream, the USB driver and STMicroelectronics (ST)'s hardware abstraction layer (HAL)
took 3.4% of the MCU, where they took 15.7% on 0.6.7; its interrupt handler
alone went from 14.5% to 1.6%. The MCU now has no idle time in the stream:
`stream_verb` 45.4%, `memcpy` 22.4% and the frame check 18.7%. So the MCU's
own work on each frame, not USB, now limits the stream. In the converter
runs the USB interrupt handler is under 1%, where it was about 10%, and
`dma_cb`, the frame check and `memcpy` are most of what is left. The 3 MHz
run is busier than on 0.6.7 because it sends every block, where 0.6.7
dropped a third.

**Not shown.** The values of samples at any rate above 2 MHz: these runs
count blocks and do not check samples. What the deeper transmit FIFO gives
apart from DMA. Why the sink's rounds differ so much.

## 2026-12-20, `cov` 0.2.4: the zero-length packet in the same request

**Board:** Ventuno Q, the same boot, MCU image 0.6.8. **Changed on Linux:**
a send whose length is a whole number of packets ends in a zero-length
packet. Until `cov` 0.2.4 both senders, `covlink`'s in C and `cov
usblink`'s in Python, sent it as a second synchronous request. From 0.2.4
they ask for it in the same request, with `USBDEVFS_URB_ZERO_PACKET`.
**Asked:** what the second request cost.

`covlink sink`, 20000 frames, the old and the new reader taking turns, two
rounds. A payload of 499 or 1011 bytes makes a frame of exactly one or two
512-byte packets, so it needs the zero-length packet; 507 does not, and
shows the spread between runs. MB/s, none lost:

| Payload, frames a send | Round 1, old | Round 1, new | Round 2, old | Round 2, new |
|---|---|---|---|---|
| 499, 1 | 0.903 | 0.949 | 0.512 | 1.004 |
| 499, 16 | 3.629 | 5.716 | 5.081 | 8.498 |
| 507, 1 | 1.276 | 1.241 | 1.656 | 1.976 |
| 507, 16 | 7.920 | 8.930 | 5.183 | 6.607 |
| 1011, 1 | 1.751 | 2.237 | 1.272 | 1.784 |
| 1011, 16 | 6.586 | 7.869 | 6.288 | 7.838 |

The new reader was faster in every run that needs the zero-length packet,
by 5 to 96%. The 507-byte runs, which do not, moved by -3 to +28%, so only
the larger gains stand out from the spread. Records under `zlp/` in this
board's folder of records.

## 2026-12-20, images 0.6.7 and 0.6.8: both converters on one pin, and the DMA interrupt below USB's

**Board:** Ventuno Q, the same boot, Linux as shipped, `cov` 0.2.3, whose
readers take the start reply's new last byte. **Images:** MCU 0.6.7,
108328 bytes, SHA-256
`c60f30567ddc2d05654ba62969cb22ba5cc96d629d74d2b654d5686d303b4338`, then
0.6.8, 108392 bytes, SHA-256
`203a9fff5047721d31dc77165282b17c46d8a9e002eaac5e38908718f17bdd0d`.
`tools/mcuflash.py flash` wrote each over the one before, read it back
matching, and kept it when it answered after 0.6 s; the Linux session was
unbroken both times. **Changed from 0.6.6, in 0.6.7:**

- Above 2.4 MHz the converters sample for 6.5 cycles, not 12.5, so one
  converter, or two at the same instants, reach 3.158 MHz.
- Above 3.158 MHz on one channel, the analog-to-digital converters (ADCs)
  ADC1 and ADC2 read A0 in turn, the timer starting each pair.
- The start reply ends in the samples each timer trigger yields
  (`docs/PROTOCOL.md`).

**In 0.6.8:** the pair runs continuously from the timer's first trigger; the
general-purpose direct memory access (GPDMA) controller's interrupts rank one below the USB
controller's; and the run's self-stop count starts again whenever no block
is waiting. **Asked:** how far the rate goes with shorter sampling and both
converters. How all of it works, and why:
[`notes/mcu/acq_run.md`](notes/mcu/acq_run.md), "The ceiling on the rate",
"Two converters on one pin" and "Why the DMA interrupt ranks below USB's".

**One channel.** `covlink acq` swept the rates below, 5 s each:

| Rate asked | 0.6.7 | 0.6.8 |
|---|---|---|
| 2 to 3.158 MHz | lossless | lossless |
| 3.33 to 4.29 MHz | 4096 blocks, every one refused on its interval, then the run stopped itself | about 95,700 blocks, every one refused |
| 4.62 MHz | the same | 61,960 of 95,726 refused |
| 5 MHz | the same | 5,131 refused and 23,724 dropped, of 95,731 |
| 5.45 and 6 MHz | the same | 28,302 and 28,416 dropped, none refused |
| 6.5 MHz | refused with status 3 | refused with status 3 |

On 0.6.7 each pair was started by a trigger, and the triggers that came
while a pair was converting were ignored. Asked for 3.2 MHz, which gives
3.158 MHz with ADC2 19 cycles behind ADC1, 47,849 blocks came, none
refused. On 0.6.8 every rate from 3.33 to 6 MHz made the same
number of blocks, one every 52 µs: the pair ran at 6.32 MHz, whatever was
asked. Blocks refused are those that came too early for the rate asked;
blocks dropped are those the link did not take, 6.32 million 16-bit samples
a second being 12.6 MB a second. 0.6.9 carried them all, and its 5.45 and 6
MHz runs report lossless at a rate they were not taken at. 0.6.7's runs
stopped after 4096 blocks because the self-stop counted callbacks while
nothing was waiting to be sent, which 0.6.8 corrected.

**Two channels:**

| Rate | 0.6.7, dropped | 0.6.8, dropped |
|---|---|---|
| 2 MHz | none of 50,518 | none of 50,518 |
| 2.4 MHz | 13,042 of 60,621 | none of 60,623 |
| 3 MHz | 25,514 of 75,768 | 8,320 of 75,779 |
| 3.158 MHz | 29,588 of 79,756 | 12,005 of 79,765 |
| 3.2 MHz | refused with status 3 | refused with status 3 |

Every block dropped found every transfer buffer waiting to be sent, and no
run counted a DMA or converter overrun. Between the two images, GPDMA
channel 7's interrupt priority was written one below USB's over SWD into
the running 0.6.7, and the same sweep then lost none at 2.4 MHz, 4,365 at
3 MHz and 11,959 at 3.158 MHz. 0.6.8 has the change built in.

**Load on 0.6.7.** The method of the 0.6.6 entry, as `loadrun067.sh`,
outside the repository: 10 s runs, the MCU's program counter sampled for
8 s. Records under `img067/` in this board's folder of records.

| Run | MCU busy | Largest shares |
|---|---|---|
| stream, 1011 bytes, 14.25 MB a second | 81.9% | `stream_verb` 29.5%, `memcpy` 15.6%, the USB interrupt handler 14.5%, the frame check 12.5% |
| one channel, 3.158 MHz | 48.8% | `dma_cb` 18.8%, the USB interrupt handler 9.5%, the frame check 8.4% |
| two channels, 2 MHz | 50.9% | `dma_cb` 19.7%, the USB interrupt handler 9.5% |
| two channels, 2.4 MHz, 26,061 of 121,222 blocks dropped | 50.9% | `dma_cb` 18.4%, the USB interrupt handler 9.8% |
| two channels, 3 MHz, 51,924 of 151,520 dropped | 55.5% | `dma_cb` 19.5%, the USB interrupt handler 10.2% |

The MCU dropped blocks while about half idle, so its processor was not
what limited it.

**Not shown.** Whether the samples are right at any rate above 2 MHz:
every run here counts blocks and none checks samples. At 6.32 MHz the
reader's check cannot apply, because the digital-to-analog converter (DAC)'s triangle no longer steps
with the samples. Where ADC2's samples fall between ADC1's.

## 2026-12-20, image 0.6.6: 16-bit samples written straight into frames, and a second channel

**Board:** Ventuno Q, the same boot as the next four entries (`boot_id`
`cd859787…`), Linux as shipped. **Image:** MCU 0.6.6, 108064 bytes,
SHA-256 `f4057a847b6cd94854d4712cf0f0584b1eef579eb5f283ef3d47518d25c7d592`,
signed as `cov-mcu-0.6.6.covimg`. `tools/mcuflash.py flash` wrote it over
0.6.5, read it back matching, and kept it when it answered after 1.1 s; the
Linux session was unbroken. **Changed from 0.6.5:**

- Blocks carry their sample width in the header's last byte, which was
  reserved (`notes/shared/acq.md`, "Sample width and alignment"). The
  converter sends its 12-bit codes as unsigned 16-bit samples, where it
  sent 32-bit ones.
- The direct memory access (DMA) callback writes each block's whole frame
  into a 4096-byte transfer buffer, copying the samples from the DMA buffer
  as they lie (`notes/shared/acqframe.md`). It no longer builds a block in
  memory and encodes it.
- A block holds 330 sets of one channel or 198 of two, where it held 48,
  and up to four blocks go in a transfer
  (`notes/mcu/acq_run.md`, "Block size").
- A second channel: the analog-to-digital converter (ADC) ADC2 reads A1 at
  the same instants as ADC1 reads A0, and the digital-to-analog converter
  (DAC)'s second channel drives A1 with a triangle half as tall.
- The rate limit is 2 MHz, where it was 800 kHz.
- The send does not wait for the link; the end of a transfer wakes the
  main loop.
- The image is built with link-time optimization (LTO).

**Changed on Linux, first:** `cov` 0.2.2 and its `covlink` read the width
and take `--channels`. With 0.6.5 still on the chip they read its blocks
without loss: `covlink acq` at 100 and 550 kHz, `cov acqstream` at 50 kHz
and `cov blocks` at 300 kHz. 0.6.5 refused `--channels 2` with status 3.
**Asked:** what writing the frames in place, and a second channel, cost
and allow.

**Rates.** `covlink acq --rates 400000,800000,1200000,1600000,2000000`,
5 s a rate, once with one channel and once with two. Every run lost
nothing: no block missing, dropped, refused or flagged, and no DMA or
converter overrun. The median interval was the expected one each time.

| Rate | One channel: blocks | Most waiting | Two channels: blocks | Most waiting |
|---|---|---|---|---|
| 400 kHz | 6060 | 2 | 10103 | 4 |
| 800 kHz | 12125 | 4 | 20205 | 4 |
| 1.2 MHz | 18187 | 4 | 30306 | 4 |
| 1.6 MHz | 24245 | 4 | 40412 | 12 |
| 2 MHz | 30309 | 4 | 50512 | 9 |

"Most waiting" is the MCU's own count of blocks written and not yet sent,
of the 64 its 16 transfer buffers hold. Every probe of A0 and A1, with the
DAC held at 1536, read 1531 to 1538.

**Values.** `cov blocks run --rate 2000000 --seconds 2`, which checks every
sample against the triangle, with one channel and then two: 12124 blocks,
4000920 samples, and 20211 blocks, 8003556 samples, none missing and none
off the triangle. At 100 kHz and 50 kHz the same check passed through
`cov acqstream`, with two channels too, A1 on its own, shorter triangle,
so channels read the wrong way round would have failed. Python checked
the 2 MHz runs more slowly than they arrived: a block waited a median 0.45
and 1.60 s, in at most 2.5 and 11.4 megabytes (MB) of `covlink`'s queue,
and none was dropped.

**Load.** `loadrun065.sh`'s method, outside the repository as
`loadrun066.sh`: each run's Linux processor time and interrupts, then the
same runs with the MCU's program counter sampled for 8 s over Serial Wire
Debug (SWD). Records under `img066/` in this board's folder of records.

| Run | Transfers | Reader's processor time | Board busy, cores | USB interrupts a second | MCU busy | MCU busy on 0.6.5 |
|---|---|---|---|---|---|---|
| idle | | | 0.15 | 0 | 0.0% | 0.0% |
| stream, 1011 bytes, 16.131 MB a second | 35001 | 4.85 s (`sys` 2.71) | 0.70 | 3106 | 84.5% | 85.3% |
| converter, 300 kHz | 9092 | 1.74 s (`sys` 1.46) | 0.29 | 871 | 7.2% | 35.1% |
| converter, 550 kHz | 5562 | 0.92 s (`sys` 0.65) | 0.24 | 533 | 9.4% | 56.8% |
| converter, 800 kHz | 6062 | 1.46 s (`sys` 0.92) | 0.29 | 580 | 12.3% | 71.2% |
| converter, 2 MHz | 15153 | 2.79 s (`sys` 1.59) | 0.37 | 1400 | 31.6% | |
| two channels, 800 kHz | 10103 | 2.21 s (`sys` 1.32) | 0.33 | 962 | 20.3% | |
| two channels, 2 MHz | 25257 | 3.48 s (`sys` 1.70) | 0.45 | 1830 | 51.6% | |

At 800 kHz on one channel the MCU is busy a sixth as long as on 0.6.5, and
the reader on Linux takes a quarter of its processor time: 1.46 s, where
it took 6.34, with 580 USB interrupts a second, where there were 6507.
0.6.5 sent about 8000 transfers a second; 0.6.6 sent 606, four blocks
each. With two channels at 2 MHz, four million samples a second, the MCU
is idle 48.4% of the time. Its largest shares there are `dma_cb` 19.4%,
the USB driver's interrupt handler 9.7%, `unit_crc16` 8.8% and `memcpy`
4.6%. At 800 kHz on one channel `dma_cb` is 4.9%, where `acq_push`,
`acq_encode`, `dma_cb` and `acq_close` were 26.6%. The stream's numbers
did not move.

The reader took more processor time at 300 kHz than at 550: a 300 kHz
block lasts 1.1 ms, so blocks are not held for a second one, and each is
its own transfer, 9092 of them. At 550 kHz three go together.

After these runs Linux's fan driver had the fan off, cooling state 0 of
10, with the board's warmest sensors at 37 to 40 °C, as the 2026-12-19
entry for MCU image 0.6.1 describes.

**Not shown.** Rates above 2 MHz, which the image refuses. Whether holding
blocks for longer than 2 ms would lower Linux's cost at the middle rates
enough to be worth the delay. What the flags cost: one byte a set, a third
of a one-channel block of 16-bit samples, sent whether or not any set is
flagged.

## 2026-12-20, image 0.6.5: deeper buffers on the link

**Board:** Ventuno Q, the same boot as the next three entries (`boot_id`
`cd859787…`), Linux as shipped. **Image:** MCU 0.6.5, 106424 bytes,
SHA-256 `9a02c2ca1f2289fda05fd9ba540fb90691ebffc84371b8df1d913e8d3a3c6413`,
signed as `cov-mcu-0.6.5.covimg`. `tools/mcuflash.py flash` wrote it over
0.6.4, read it back matching, and kept it when it answered after 0.6 s; the
Linux session was unbroken. **Changed from 0.6.4:** the `stream` verb packs
its frames into transfers of up to 4096 bytes, as the converter already did
(`notes/mcu/usb_link.md`, "Several frames to a transfer"); each of the four
receive buffers is 4096 bytes, eight high-speed packets, where it was one
("Receive buffers of eight packets"); and the controller's buffer pool is
32768 bytes, where it was 16384. **Changed on Linux, first:** both senders,
`covlink` and `cov` 0.2.1, follow a send that fills its last packet with a
zero-length packet (`notes/host/covlink.md`, "Ending a send"), because an
eight-packet buffer completes only when full or at a short packet.
**Asked:** what deeper buffers on each side buy, and what they cost.

**The senders before the image.** `cov` 0.2.1 was installed with 0.6.4
still on the chip, where a zero-length packet arrives as an empty transfer.
Every send whose length is a multiple of 512 bytes now adds one: `covlink
sink` of 4000 chunks of 1011 bytes, 1024 on the wire, lost none one to a
transfer or 16 to a transfer, nor did 507-byte chunks 16 to a transfer;
`cov usblink sink` lost none; and `cov usblink lengths` passed every
request length from 8 to 1024 bytes. The board reads the packet size of
the endpoint Linux sends on from sysfs as `0200`, 512.

**Depth.** The runs of the 0.6.4 entry below, repeated with the same
counts and sizes. A stream of 40000 chunks of 1011 bytes, by how many
receive requests, USB request blocks (URBs), Linux keeps queued, in
megabytes (MB) per second:

| URBs queued | 0.6.4 | 0.6.5 |
|---|---|---|
| 1 | 1.793 | 3.833 |
| 2 | 4.663 | 8.530 |
| 4 | 6.908 | 13.955 |
| 8 | | 16.109 |
| 32 | 8.087, 40001 transfers | 16.169, 10001 transfers of 4096 bytes |

With 32 queued, chunks of 64 bytes streamed at 10.471 MB/s, 0.512 on
0.6.4, and of 507 bytes at 12.161 MB/s. A transfer holds as many frames as
leave room for one more of the largest, 1024 bytes, so 64-byte chunks went
41 to a transfer of 3075 bytes.

Sends to the MCU, 30000 chunks of 1011 bytes, by chunks a transfer:

| Chunks a transfer | 0.6.4 | 0.6.5 | Zero-length packet on 0.6.5 |
|---|---|---|---|
| 1 | 1.993 | 1.224 | after every send |
| 4 | 3.377 | 2.667 | after every send |
| 16 | 5.604 | 6.260 | after every send |
| 64 | 6.881 | 9.915 | after every send |

Every send lost nothing and failed no check, in these runs and in sends of
10000 chunks that end on a packet boundary and that do not:

| Chunk | On the wire | Chunks a transfer | MB/s |
|---|---|---|---|
| 499 bytes | 512 bytes | 1 | 0.640 |
| 499 bytes | 512 bytes | 8 | 3.145 |
| 507 bytes | 520 bytes | 1 | 1.305 |
| 507 bytes | 520 bytes | 16 | 6.770 |
| 64 bytes | 75 bytes | 1 | 0.211 |
| 64 bytes | 75 bytes | 64 | 4.721 |

**What the zero-length packet costs.** One chunk a transfer, the 520-byte
frames, which end short, took 389 µs a send, and the 512-byte frames, which
need a zero-length packet, 780 µs: both senders make it a second
synchronous call, `USBDEVFS_BULK` with length 0, and the second call costs
nearly as much as the first. On 0.6.4, before the flash, 1024-byte frames
one to a transfer took 917 µs a send with it, against 507 µs in the depth
runs without it. So the drop at one and four chunks a transfer is the
senders', not the image's: with the packet sent on both images, 0.6.5 was
the faster, 1.224 MB/s against 1.103 one to a transfer and 6.260 against
4.702 sixteen to a transfer (the 0.6.4 runs were 4000 chunks, these
30000).

Linux can carry the zero-length packet in the same request:
`USBDEVFS_SUBMITURB` with `USBDEVFS_URB_ZERO_PACKET` set, reaped with
`USBDEVFS_REAPURB`. A script outside the repository sent the same sink
frames from Python both ways, 3000 a run, alternating:

| Frame | Two calls | One request, flag set | Nothing after it |
|---|---|---|---|
| 1024 bytes | 605.3, 632.9 µs | 578.3, 549.7 µs | |
| 512 bytes | 455.6, 446.4 µs | 375.4, 349.7 µs | |
| 520 bytes | | 254.2 µs | 266.7 µs |

Every run received all 3000. The flag saves 30 to 100 µs of the second
call, and the packet still costs about 100 µs: the 512-byte frames with it
against the 520-byte frames without it. Neither sender uses the flag yet.

**Load.** The processor load runs of the 0.6.4 entry with longer counts,
because the streams now end inside the 8 s that the MCU's program counter
is sampled over Serial Wire Debug (SWD); a send of 507-byte chunks one to
a transfer added; and the converter at 800 kHz in place of 600. The
records are outside the repository, under `img065/` in this board's folder
of records.

| Run | Rate | Reader's processor time | Board busy, cores | CPU 0 busy | USB interrupts a second | MCU busy |
|---|---|---|---|---|---|---|
| idle | | | 0.15 | 0.00 | 0 | 0.0% |
| stream, 1011 bytes | 16.172 MB/s | 4.98 s (`sys` 1.88) | 0.82 | 0.13 | 3056 | 85.3% |
| stream, 64 bytes | 10.495 MB/s | 5.00 s (`sys` 1.71) | 0.73 | 0.00 | 3007 | 85.0% |
| sink, 16 chunks a transfer | 6.226, 7.397 MB/s | 1.75 s (`sys` 0.75) | 0.30 | 0.01 | 766 | 41.7% |
| sink, 1 chunk a transfer | 1.114, 1.530 MB/s | 1.96 s (`sys` 1.67) | 0.33 | 0.10 | 2185 | 11.3% |
| sink, 507 bytes, 1 a transfer | 1.314, 1.212 MB/s | 1.86 s (`sys` 1.52) | 0.38 | 0.01 | 2566 | 14.5% |
| converter, 300 kHz | lossless | 4.56 s (`sys` 4.04) | 0.54 | 0.07 | 4978 | 35.1% |
| converter, 550 kHz | lossless | 5.62 s (`sys` 4.79) | 0.98 | 0.41 | 6558 | 56.8% |
| converter, 800 kHz | lossless | 6.34 s (`sys` 5.24) | 0.85 | 0.01 | 6507 | 71.2% |
| idle | | | 0.15 | 0.00 | 0 | 0.0% |

The Linux columns are from the first pass, the MCU's from the second; a
sink's two rates are the two passes'. The largest MCU shares: streaming
1011 bytes, `stream_verb` 31.1%, `memcpy` 15.8%, `unit_crc16` 11.9%,
`USB_WritePacket` 8.1%; sinking 16 a transfer, `on_link_frame` 18.6%,
`USB_ReadPacket` 6.4%, `unit_crc16` 5.5%; the converter at 800 kHz,
`acq_push` 11.3%, `acq_encode` 6.4%, `dma_cb` 5.6%, `unit_crc16` 5.2%.

Against 0.6.4: the stream of 1011-byte frames doubled, and for each MB it
cost Linux under a third of the cores, 0.05 a MB/s against 0.17, with half
the USB interrupts. The MCU is now 85% busy streaming, where it was half
idle, and over half of that is the verb's own work: `stream_verb` fills
each chunk with its test pattern a byte at a time, and the chunk is copied
three times, into the stream chunk, into the frame and into the
controller's buffer. Sinking 16 a transfer took the MCU 5.6% for each MB/s,
where it took 11.4% (65.7% busy at 5.771 MB/s). The converter's path did
not change, and neither did its numbers: it still sends about 8000
transfers a second at 550 and 800 kHz, 79653 in 10 s at 800, the largest
1076 bytes, because it sends what is queued as soon as the transfer in
flight completes.

**Not shown.** What holds the stream at 4000 transfers of 4096 bytes a
second, one every two microframes: the MCU at 85% busy points at its own
work, not traced further. Why the reader's processor time for the same
stream was 4.98 s in the first pass and 2.67 s in the second: it ran on
six cores, then five, and nothing more was looked at. Why sends of
1011-byte chunks ran 19% faster batched and 37% faster one at a time in the
second pass, while OpenOCD was running on core 7, and 507-byte ones 8%
slower: not traced. Whether the flag, in both senders, wins back the
single sends: the experiment above was Python only.

## 2026-12-20, image 0.6.4 on the board, and the load it carries

**Board:** Ventuno Q, the same boot as the next two entries (`boot_id`
`cd859787…`), Linux as shipped. **Image:** MCU 0.6.4, which is 0.6.3 with
one devicetree property added: it maps the backup memory as normal memory
(`notes/mcu/board-duties.md`, "Mapped as normal memory"). 106336 bytes, SHA-256
`9b20c8197dbe2f04d320a56e46987e969a24f33faf391c18b4718bbc08f877f2`, signed
as `cov-mcu-0.6.4.covimg`. `tools/mcuflash.py flash` wrote it, read it back
matching, and kept it when it answered after 0.6 s. **Asked:** whether it
runs, and what the load runs of the processor load entry below now show.

**On the board.** The halfword write that faulted in 0.6.3 is still in
0.6.4, `strh.w r3, [r4, #261]` at 0x08004634, and now runs. Read over
Serial Wire Debug (SWD), with the processor halted for the reads and the
region number register put back after them, the memory protection unit
(MPU) holds region 2 over 0x40036400 to 0x400373FF, with memory attribute
index 2, which `MAIR0` (0x0044FFAA) sets to 0x44: normal memory, not
cached. The region is read and written from privileged code only, and never
executed. The status page's "Check field computed by" row reads `CRC unit`,
so the image's startup check of the cyclic redundancy check (CRC) unit
passed.

**Runs.** The nine workloads of the processor load entry below, with the
same scripts, both passes; then one converter run at 800 kHz, sampled. The
records are kept outside the repository, under `load064/` and `img064/` in
this board's folder of records.

| Run | Rate | Reader's processor time | Share of one core | Board busy, cores | CPU 0 busy | USB interrupts a second |
|---|---|---|---|---|---|---|
| idle | | | | 0.15 | 0.01 | 0 |
| stream, 1011 bytes | 8.087 megabytes (MB) per second | 4.72 s (`sys` 3.60) | 62.9% | 1.34 | 0.71 | 6790 |
| stream, 64 bytes | 0.512 MB/s | 6.76 s (`sys` 6.19) | 54.2% | 1.04 | 0.60 | 6703 |
| sink, 16 frames a transfer | 5.595 MB/s | 0.60 s (`sys` 0.17) | 7.4% | 0.23 | 0.02 | 348 |
| sink, 1 frame a transfer | 2.645 MB/s | 1.30 s (`sys` 0.98) | 15.8% | 0.28 | 0.00 | 2588 |
| converter, 300 kHz | lossless | 4.24 s (`sys` 3.80) | 40.9% | 0.69 | 0.23 | 4788 |
| converter, 550 kHz | lossless | 5.87 s (`sys` 4.62) | 56.4% | 0.62 | 0.01 | 6463 |
| converter, 600 kHz | lossless | 5.99 s (`sys` 4.25) | 57.4% | 0.68 | 0.02 | 6608 |
| idle | | | | 0.15 | 0.01 | 0 |

| Run | Samples | MCU busy | Largest shares |
|---|---|---|---|
| idle (both) | 7881, 7890 | 0.0% | `arch_cpu_idle` 100% |
| stream, 1011 bytes | 7796 | 50.1% | `stream_verb` 11.8%, `memcpy` 5.7%, `unit_crc16` 4.9%, `USB_WritePacket` 3.8%, `HAL_PCD_IRQHandler` 3.2% |
| stream, 64 bytes | 7744 | 26.6% | `HAL_PCD_IRQHandler` 2.0%, `stream_verb` 1.5%, `z_try_abort_timeout` 1.3% |
| sink, 16 frames a transfer | 7805 | 65.7% | `on_link_frame` 17.0%, `HAL_PCD_IRQHandler` 7.3%, `USB_ReadPacket` 5.2%, `unit_crc16` 4.4%, `USB_ReadInterrupts` 3.5%, `memcpy` 2.1% |
| sink, 1 frame a transfer | 7658 | 28.1% | `on_link_frame` 7.1%, `USB_ReadPacket` 2.2%, `unit_crc16` 2.0% |
| converter, 300 kHz | 7608 | 35.2% | `acq_push` 4.4%, `dma_cb` 2.5%, `acq_encode` 2.1%, `memcpy` 1.9%, `unit_crc16` 1.6% |
| converter, 550 kHz | 7726 | 56.1% | `acq_push` 8.4%, `acq_encode` 4.4%, `dma_cb` 4.3%, `memcpy` 3.7%, `unit_crc16` 3.3% |
| converter, 600 kHz | 7638 | 58.9% | `acq_push` 8.8%, `dma_cb` 4.7%, `acq_encode` 4.7%, `memcpy` 4.6%, `unit_crc16` 3.8% |
| converter, 800 kHz, run alone | 7733 | 70.5% | `acq_push` 11.3%, `acq_encode` 6.2%, `memcpy` 5.3%, `dma_cb` 5.3%, `unit_crc16` 4.7% |

Against 0.6.2 in the processor load entry: the stream of 1011-byte frames
went from 4.797 to 8.087 MB/s with the MCU half idle where it had been
fully busy; sends to the MCU went from 3.364 to 5.6 to 5.8 MB/s in batches
of 16, and from 1.683 to 2.5 to 2.6 MB/s one frame at a time; and the
converter is lossless at 600 kHz, where 0.6.2 lost 5286 blocks. `memset`
is gone from the converter's samples, `memcpy` fell from 23.2% to 3.7% at
550 kHz and from 38.0% to 5.7% while streaming, and the frame check from
15.7 to 24.1% in the table to 3.3 to 4.9% in `unit_crc16`. Sampling changed
no converter result; the two passes' sink rates differed by 3 to 5%, 5.595
and 5.771 MB/s batched, 2.645 and 2.516 MB/s not.

**What holds the stream now: one transfer a USB microframe.** 8000
transfers of 1011 bytes a second is 8.088 MB/s, the rate measured. The
64-byte stream ran at 8000 transfers a second on both images, and every
converter run above 384 kHz, where one block a microframe no longer keeps
up, used 80005 to 80007 transfers in 10 s, the MCU putting 1.4 blocks in
each at 550 kHz. So Linux now handles 8000 transfers a second where 0.6.2,
saturated, gave it 1919 USB interrupts a second at 550 kHz with 5.6 blocks
in each, and the reader's share of a core rose from 28.1% to 56.4%. Per
transfer its cost is the same as before, 67 to 79 µs. CPU 0, which takes
every interrupt from this USB controller, was 0.71 busy while streaming,
nearly all of it softirq.

**Rate sweep.** `covlink acq --rates 600000,650000,700000,750000,800000
--seconds 5`: lossless at every rate, 800 kHz included, the highest the
image accepts (`MAX_RATE_HZ`, set in Phase 6 when the processor could go
no faster). Then 10 s at 800 kHz, sampled, in the last row above: lossless,
166673 blocks.

**Not shown.** What holds sends to the MCU at 5.6 to 5.8 MB/s, now that it
is a third idle: not looked into. Whether the converter can now go past
800 kHz: that needs `MAX_RATE_HZ` raised, so a new image. Where Linux's 67
to 79 µs a transfer goes inside the kernel: still not profiled.

## 2026-12-20, image 0.6.3 restarting at every start

**Board:** Ventuno Q, the same boot. **Image:** MCU 0.6.3 (`62940fa7…`),
from the processor load entry. **Asked:** why it never answered once
flashed.

**Flashing.** `tools/mcuflash.py flash` wrote it and read it back
matching, then found no USB device 1209:0001 for 20 s and put 0.6.2 back,
which answered in 0.6 s. Linux's kernel log for that window holds the
disconnect and, 4 to 5 s later, one "new high-speed USB device" line with
no descriptor read after it. Every flash in this entry and the one above,
0.6.4's included, has that line at the same point, so it comes from the
flash sequence and not from the image.

**Seen over SWD.** Flashed again with a 90 s health window
(`--health-timeout 90`). From 8 s after the read-back, the program counter
was sampled for 5 s as in the processor load entry, then the processor was
halted once. In time order the samples repeat about every 3 ms: three in
`memset`, clearing memory at start; one later in the start, which moves
between clock setup, the controller area network (CAN) driver,
`crc_unit_init`, the boot banner's `printk` and, now and then, a thread;
then one that is not a code address, the reset. The halt landed in
`stm32_clock_control_init` on the start's stack, with the fault status
registers clear. Back on 0.6.2, its status page read "Last restart: reset
pin, software reset". 0.6.2 clears those flags at every start, so 0.6.3
had reset itself by software, which in this image only its fatal error
handler does.

**Caught.** Flashed a third time, with the debug unit's vector catch on
fault entry (`DEMCR` 0x010007F0) and hardware breakpoints on
`k_sys_fatal_error_handler` and `sys_arch_reboot`, all set without halting.
Before it exits, the script removes the breakpoints, clears vector catch
and turns halting debug off; a dry run against 0.6.2 showed that first.
An earlier version of the script stopped at its first halt request and
caught nothing; that flash is not counted here.

| Halt | Where | What it read |
|---|---|---|
| fault entry | `z_arm_hard_fault`, exception 6, a UsageFault | `CFSR` 0x01000000, the `UNALIGNED` bit (`SCB_CFSR_UNALIGNED_Pos`, bit 24, in the Common Microcontroller Software Interface Standard (CMSIS) header `core_cm33.h`); stacked program counter 0x08004634; stacked `r3` 0x00005D34; running thread `z_main_thread` |
| fatal handler | `k_sys_fatal_error_handler` | reason 31, `K_ERR_ARM_USAGE_UNALIGNED_ACCESS` (Zephyr `arch/arm/arch.h`, counted from `K_ERR_ARCH_START` = 16) |
| reboot | `sys_arch_reboot` | the next start follows |

0x08004634 is `sysutil_init`, `mcu/src/sysutil.c:261`:
`backup.fan[FAN_PRODUCT] = 0x34; backup.fan[FAN_VENDOR] = 0x5D;`. With
`-O2` the compiler joined those two byte writes into one
`strh.w r3, [r4, #261]`, a halfword write to 0x40036505, an odd address;
0.6.2's `-Os` code writes the two bytes separately. `backup` is the backup
memory at 0x40036400, in the processor's peripheral address range, and no
MPU region covered it, so the processor treated it as Device memory. The
configuration control register (`CCR`), read on 0.6.4, is 0x00000611, with
`UNALIGN_TRP` clear: unaligned access to ordinary memory is allowed, and
this write faulted because of where it went. Zephyr runs application-level
initialization in the main thread before `main()`, so the image never
reached its USB setup. The fix is in the entry above, where the same
instruction runs. The flash logs, the samples and the captures are kept
outside the repository, under `img063/` in this board's folder of records.

## 2026-12-20, processor load from link transfers

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, the same boot as the next
entry (`boot_id` `cd859787…`), a desktop session logged in over remote
desktop, Linux as shipped with deep idle allowed. **Image:** MCU 0.6.2
(`ada9b785…`). **Reader:** the installed `cov covlink`, written in C, 32
transfers queued. **Asked:** how busy each processor is while the link
carries data, and with what.

**Runs.** Nine workloads in this order, the whole set run twice - once for
Linux's counters, once with the MCU sampled: 12 s idle;
`covlink stream --count 60000 --size 1011`;
`stream --count 100000 --size 64`;
`sink --count 50000 --size 1011 --batch 16`;
`sink --count 22000 --size 1011 --batch 1`;
`acq --rate R --seconds 10` at 300, 550 and 600 kHz; 12 s idle. The
records and the scripts that took and read them are kept outside the
repository, under `load/` in this board's folder of records.

**Linux, how.** `/proc/stat`, `/proc/interrupts` and `/proc/softirqs` read
before and after each run, and the reader's own processor time from
`/usr/bin/time` and from `covlink` itself (`cpu_ms`). Busy is user, nice,
system, interrupt and softirq time over the run, in cores of the eight.
This kernel is built without `CONFIG_IRQ_TIME_ACCOUNTING`, so interrupt
time is sampled by the 1000 Hz tick rather than timed. Every interrupt from
the USB host controller the MCU is attached to (`xhci-hcd:usb3`, bus 3) is
taken on CPU 0.

| Run | Rate | Reader's processor time | Share of one core | Board busy, cores | CPU 0 busy | USB interrupts a second |
|---|---|---|---|---|---|---|
| idle | | | | 0.16 | 0.00 | 0 |
| stream, 1011 bytes | 4.797 megabytes (MB) per second | 5.35 s (`sys` 4.13) | 42.6% | 0.67 | 0.16 | 3284 |
| stream, 64 bytes | 0.512 MB/s | 6.23 s (`sys` 5.90) | 50.0% | 0.90 | 0.22 | 6209 |
| sink, 16 frames a transfer | 3.364 MB/s | 1.00 s (`sys` 0.42) | 6.9% | 0.21 | 0.01 | 210 |
| sink, 1 frame a transfer | 1.683 MB/s | 2.24 s (`sys` 1.81) | 17.2% | 0.33 | 0.01 | 1656 |
| converter, 300 kHz | lossless | 3.50 s (`sys` 3.10) | 34.0% | 0.50 | 0.05 | 5030 |
| converter, 550 kHz | lossless | 2.91 s (`sys` 2.20) | 28.1% | 0.36 | 0.01 | 1919 |
| converter, 600 kHz | 5286 blocks lost | 1.97 s (`sys` 1.26) | 19.1% | 0.35 | 0.03 | 759 |
| idle | | | | 0.15 | 0.00 | 0 |

Linux pays by the transfer: 89 µs of the reader's processor time for each
1011-byte transfer, 62 µs for each 64-byte one, 102 µs for each unbatched
send, and 321 µs for each send of 16 frames, most of it kernel time. With
the converter its cost falls as the rate rises, because the MCU puts more
blocks in each transfer: 1.2 blocks a USB interrupt at 300 kHz, 5.6 at
550 kHz, 14.9 at 600 kHz. At 600 kHz, where blocks are lost, the reader
used 19% of one core. Linux's own steal count, kept apart from busy, was
0.19 to 0.22 cores idle and 0.28 to 0.38 during the runs; what this kernel
counts as steal was not looked into, and its log names no source for it.

**MCU, how.** Its program counter, read from the Data Watchpoint and Trace
(DWT) unit's sample register (`DWT_PCSR`, 0xE000101C) without halting or
resetting it: the board's own OpenOCD read the register over Serial Wire
Debug (SWD) in a loop (`read_memory`), pinned to Linux core 7, for 8 s from
1.5 s into each run, about 940 samples a second. Each sample was mapped to
the function holding it with the image's executable and linkable format
(ELF) file, which reproduces the flashed binary byte for byte under
Zephyr's own `objcopy` options. An idle MCU's samples all fall on the `wfi`
instruction in `arch_cpu_idle`, so busy is the share of samples anywhere
else. Sampling changed no result: 4.797 MB/s streamed, the converter
lossless at 300 and 550 kHz, and 5276 blocks lost at 600 kHz against 5286
without it.

| Run | Samples | MCU busy | Largest shares |
|---|---|---|---|
| idle (both) | 7860, 7839 | 0.0% | `arch_cpu_idle` 100% |
| stream, 1011 bytes | 7538 | 100.0% | `memcpy` 38.0%, `linkf_crc16_update` 24.1%, `stream_verb` 16.5%, `USB_WritePacket` 4.0%, `HAL_PCD_IRQHandler` 2.7% |
| stream, 64 bytes | 7613 | 35.0% | `memcpy` 4.9%, `linkf_crc16_update` 3.5%, `HAL_PCD_IRQHandler` 2.5% |
| sink, 16 frames a transfer | 7816 | 86.4% | `linkf_crc16_update` 18.2%, `on_link_frame` 15.3%, `HAL_PCD_IRQHandler` 13.3%, `memcpy` 10.3%, `USB_ReadInterrupts` 5.1%, `USB_ReadPacket` 3.9% |
| sink, 1 frame a transfer | 7719 | 37.6% | `linkf_crc16_update` 9.2%, `on_link_frame` 7.2%, `memcpy` 5.5% |
| converter, 300 kHz | 7613 | 71.5% | `memset` 13.4%, `memcpy` 12.4%, `linkf_crc16_update` 8.7%, `acq_push` 4.9% |
| converter, 550 kHz | 7455 | 100.0% | `memset` 24.7%, `memcpy` 23.2%, `linkf_crc16_update` 15.7%, `acq_push` 8.5%, `acq_encode` 5.9%, `dma_cb` 4.5%, `acq_close` 3.0%, `USB_WritePacket` 2.4% |
| converter, 600 kHz | 7746 | 100.0% | `memset` 26.7%, `memcpy` 23.4%, `linkf_crc16_update` 17.0%, `acq_push` 9.7%, `acq_encode` 5.7%, `dma_cb` 4.9% |

The MCU is the side that runs out: streaming at 4.8 MB/s and converting at
550 and 600 kHz it had no idle samples at all, while the reader on Linux
used under half of one core. Streaming 64-byte transfers it was 35% busy,
held to one transfer a USB microframe, not by its processor.

**Where the MCU's time goes.** Per converter block, one channel of 48 sets:
`acq_begin()` cleared the whole block, 832 bytes, with `memset`;
`linkst_tx_build()`, `linkf_encode()` and `usb_link_send()` then copied the
256 encoded bytes three times with `memcpy`, into a stream chunk, a frame
and a USB buffer, and `linkf_encode()` computed the frame's check; then
`USB_WritePacket()` copied the buffer into the controller's transmit first
in, first out (FIFO) buffer. The `memcpy` and `memset` in this image are the
C library's byte-at-a-time versions, 26 and 16 bytes of code that move one
byte a loop. The image is built with size optimization (`-Os`), and with it
the compiler selects the toolchain's `thumb/v8-m.main+fp/hard/space`
library variant; `-O2` selects `thumb/v8-m.main+fp/hard`, whose `memcpy`
and `memset` are 236 and 174 bytes and move words. The frame check reads a
256-entry table from flash, one entry a byte. Moving bytes between memory
and the USB controller's FIFOs, the work its own direct memory access (DMA)
engine would take over, was 2.4 to 4.0% in `USB_WritePacket()` and 1.9 to
3.9% in `USB_ReadPacket()`.

**Image 0.6.3, built, not flashed.** Three changes aimed at those: the frame
check computed by the MCU's cyclic redundancy check (CRC) unit, with the
table kept as the fallback (`notes/shared/linkframe.md`, "The CRC unit on
the MCU"); `CONFIG_SPEED_OPTIMIZATIONS`, for the word-wide `memcpy` and
`memset`; and `acq_begin()` setting only the header
(`notes/shared/acq.md`, "Starting a block"). 106320 bytes, SHA-256
`62940fa75b79fffd951743f63cf1db93e27f14946e1b43fb07a5c2e073b2c01c`, signed
as `cov-mcu-0.6.3.covimg`. The host selftests pass against its shared code.
Speed optimization also compiles all of this project's MCU code with `-O2`,
so a cycle figure taken before 0.6.3 is from a different compilation.

**Not shown.** Where the 60 to 100 µs a transfer goes inside the Linux
kernel: not profiled. What 0.6.3 changes: that needs the flash, and the
same scripts. Deep idle held off: not run in this entry.

## 2026-12-20, image 0.6.2: lost receive buffers fixed, direct memory access (DMA) tried

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, one boot (`boot_id`
`cd859787…`) throughout, a desktop session logged in over remote desktop,
Ethernet connected. **Images:** 0.6.1, then 0.6.2 (90928 bytes, SHA-256
`ada9b785cc16186a77d941c511fe395399f79441053399d42f3492496d980deb`), both
built in the pinned Zephyr v4.5.0 workspace and flashed with
`mcuflash.py`. **Run:** on the board as user `arduino`, `covlink` from the
installed `cov` 0.2.0 wheel (`fda8b6d3…`): `stream --count 20000 --size N`,
`sink --count 20000 --size N --batch B`, and
`acq --rates 550000,600000,700000,800000 --seconds 5`, then 550 and 600 kHz
again. The MCU's counters were read from its status page with
`cov pageproxy --fetch index` before and after a run. Background in
[`notes/mcu/usb_link.md`](notes/mcu/usb_link.md), "Receive buffers", and
[`notes/mcu/usb_dma.md`](notes/mcu/usb_dma.md). The reports are kept
outside the repository, under `usbdma/` in this board's folder of records.

**The USB controller's registers, on 0.6.1,** read with the board's own
OpenOCD over Serial Wire Debug (SWD) after `reset_config srst_only
srst_nogate` and `init`,
with no halt and no reset:

| Register | Value |
|---|---|
| `GAHBCFG` | 0x00000001 |
| `GRXFSIZ` | 0x000000AA |
| `DIEPTXF0` | 0x001000AA |
| `GSNPSID` | 0x4F54430A |
| `GHWCFG2` | 0x228FE052 |
| `GHWCFG3` | 0x03B882E8 |
| `GHWCFG4` | 0xE2103A30 |
| `GDFIFOCFG` | 0x03B80400 |
| `DIEPTXF1` to `DIEPTXF4` | 0x008000BA, 0x0008013A, 0x00800142, 0x008001C2 |

What each says is in the note. In short: a DMA engine of the controller's
own, switched off; first in, first out (FIFO) buffers ending at word 577
of 1024; per-endpoint DMA state
from word 952.

**0.6.1, Linux loaded.** The first runs found the board's load average at
8.2: `snap-store`, from the desktop session, at 367% of one core,
`gnome-remote-desktop` at 83% and `gnome-shell` at 42%. They were left
running. Megabytes (MB) per second; "lost" is frames the MCU never counted:

| Run | 1011 bytes | 507 bytes | 64 bytes |
|---|---|---|---|
| `stream` | 4.794, 4.794 | 4.052 | 0.512 |
| `sink --batch 16` (64 bytes: 64) | 3.765 to 3.790, 9 to 24 lost, four runs | 2.998 to 3.060, 1846 to 2002 lost, five runs | 2.379, 2.394, none lost |
| `sink --batch 1` | 2.747, none lost | 2.079 and 1.941, none lost | |

Every loss came with frames refused for their check field: one refused
per frame lost at 1011 bytes, one per about two lost at 507. At 550 kHz the
converter was lossless twice; at 600 kHz the MCU dropped 2632 and 2633
blocks, at 700 kHz 21398, at 800 kHz 40216.

**Where the frames went.** Around one `sink --size 507 --batch 16`, which
lost 1846 frames with 928 refused, the status page read:

| Counter | Before | After |
|---|---|---|
| Frames refused for their check field | 0 | 928 |
| Receive queue full | 4045 | 4973 |
| Transfers in | 352509 | 373761 |

"Receive queue full" rose by exactly the number refused. "Transfers in"
rose by 21252: 1250 transfers of 16 frames, 8320 bytes each, are 17
packets apiece, 21250, plus 2. The controller delivered every packet Linux
sent, and the link code dropped 928 of them. Around a `--batch 1` run
neither counter moved. Why the queue overflowed is in the note.

**USB DMA on: no enumeration.** An image with `CONFIG_COV_USB_DMA=y` and
otherwise the 0.6.2 source (90944 bytes, `88f03d34…`) read back intact;
no USB device with identifier (ID) 1209:0001 appeared in the 20 s health
window, and the
flasher restored 0.6.1, which answered after 0.6 s, Linux's session
unbroken. Linux's kernel log for that window is quoted in the note: the
device answered its device descriptor and its address, then timed out
(`-110`) on its configuration descriptor, and later attempts failed on the
first descriptor read or with `-71`.

**0.6.2, DMA off, with the receive fix.** Flashed through `mcuflash.py`,
kept, whoami after 0.6 s. The load average had fallen to 0.45 and
`snap-store` was gone; `gnome-remote-desktop` was at 17%. Linux as shipped:

| Run | 1011 bytes | 507 bytes | 64 bytes |
|---|---|---|---|
| `stream` | 4.796, 4.795 | 4.055 | 0.512 |
| `sink --batch 16` (64 bytes: 64) | 3.327 to 3.461, four runs | 2.622 to 2.793, five runs | 1.806, 1.998 |
| `sink --batch 1` | 1.475 to 1.577, four runs | 0.747 to 0.860, four runs | |

The converter: lossless at 550 kHz twice; at 600 kHz 2618 and 2620 blocks
dropped, at 700 kHz 21395, at 800 kHz 40216, as on 0.6.1. Around a
`sink --size 507 --batch 16` the status page's check-field and "Receive
queue full" counters did not move, and "Transfers in" rose by 21252 again.

The same `sink` runs with `--idle-off`, run as root, holding deep idle off:

| Run | 1011 bytes | 507 bytes | 64 bytes |
|---|---|---|---|
| `sink --batch 16` (64 bytes: 64) | 4.167, 4.168 | 3.914, 3.594 | 2.968 |
| `sink --batch 1` | 4.043, 4.085 | 3.475, 2.159 | |

Across all 28 `sink` runs on 0.6.2, no frame was lost or refused.

**Not shown:** why DMA mode stops endpoint 0 (the note gives a candidate
from the source, not a cause); whether the receive fix, which holds at most
four buffers, costs anything in `--batch 1` sends as shipped. Those ran at
1.475 to 1.577 MB/s at 1011 bytes, against 2.062 and 2.091 on image 0.5.5
on 2026-12-19 ("the link read in C"), with a different desktop state; on
0.6.1 today they were measured only with the board loaded. The stream and
converter runs do not use the receive path.

## 2026-12-20, the converter's blocks in Python, read in C

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, MCU image 0.6.1, `cov`
0.2.0 installed with pip as in the entry below, from a wheel carrying
`covlink` linked dynamically. **Run:** on the board, from `/tmp`,
`cov blocks run --rate HZ --seconds S`, which starts
`covlink acq --blocks -` and reads the blocks from its pipe, and
`cov covlink acq` alone for comparison. Background in
[`notes/python/cov.md`](notes/python/cov.md), "Blocks from C", and
[`notes/host/covlink.md`](notes/host/covlink.md), "Blocks for another
process".

**Every sample checked and no block lost, to 550 kHz.** 5 s each, with
the shape check; the delay is from covlink seeing a block to Python taking
it:

| Rate | Blocks | Delay, ms: median, 99th percentile, longest | Python processor time, s |
|---|---|---|---|
| 10 kHz | 1041 | 0.71, 1.0, 6.9 | 0.22 |
| 100 kHz | 10418 | 0.30, 1.2, 7.0 | 1.14 |
| 200 kHz | 20838 | 0.46, 1.7, 5.9 | 2.34 |
| 300 kHz | 31252 | 0.57, 4.7, 6.3 | 2.84 |
| 400 kHz | 41668 | 0.46, 2.3, 4.5 | 3.09 |
| 550 kHz | 57350 | 0.66, 1.7, 5.8 | 3.15 |

Every run: covlink's verdict on the link and Python's both `LOSSLESS`;
missing, gaps, MCU drops, bad shapes and queue drops all 0. Without the
shape check at 550 kHz, Python used 2.24 s. covlink alone at 550 kHz used
0.69, 0.73 and 1.18 s of processor time in three runs that day, and 0.77
and 0.79 s writing every block to `/dev/null`, all lossless.

**A consumer too slow on purpose.** `--work-us 600` makes Python spend
600 microseconds on every block, where at 100 kHz a block comes every 480:

| Run | covlink's queue | covlink, the link | covlink, the blocks | Python | Longest delay |
|---|---|---|---|---|---|
| 100 kHz, 20 s | 32 MiB | `LOSSLESS`, 41667 blocks | 0 dropped, at most 1362 KiB queued | `LOSSLESS`, all 41667, in 25.5 s | 5.5 s |
| 100 kHz, 30 s | 1 MiB | `LOSSLESS`, 62503 blocks, MCU dropped 0 | 5822 dropped, `INCOMPLETE`, exit 1 | `LOSS`, `missing=5822`, `queue_dropped=5822` | 4.7 s |

In the second run, with the pipe full for most of it, covlink used 3.34 s
of processor time in 30.3 s.

**The flush period.** `--flush-ms`, how long covlink may hold blocks
before writing them, 5 s runs with the shape check, all `LOSSLESS`,
measured with the build before the default became 0, which differed only
when the pipe was full:

| Rate | Period, ms | Delay, ms: median, 99th percentile | Processor time, s: covlink, Python |
|---|---|---|---|
| 100 kHz | 0 | 0.65, 0.89 | 0.62, 1.35 |
| 100 kHz | 1 | 0.88, 2.1 | 0.55, 1.24 |
| 100 kHz | 2 | 1.75, 3.4 | 0.46, 1.01 |
| 100 kHz | 10 | 6.6, 11.4 | 0.47, 1.15 |
| 550 kHz | 0 | 0.68, 1.7 | 0.86, 3.13 |
| 550 kHz | 1 | 1.0, 2.4 | 1.83, 3.77 |
| 550 kHz | 2 | 1.95, 3.4 | 1.04, 3.47 |
| 550 kHz | 10 | 9.5, 11.3 | 1.67, 3.60 |

**The first version, through C's buffered output.** It was lossless at
every rate from 100 kHz to 550 kHz, with and without the shape check, but
it had two faults. The longest delay was 300 ms in every run: the run's
last blocks waited through covlink's final 300 ms wait for stragglers. It
now writes before each such wait. And its medians, 3.9 ms at 100 kHz
falling to 1.5 ms at 550 kHz, were shorter than its 10 ms flush period
predicts. glibc ignores the size asked of `setvbuf()` when given no
buffer, and uses the file's block size: on the bench computer's Linux, a
64 KiB request came out as writes of 4096 bytes
([`notes/host/covlink.md`](notes/host/covlink.md), "Blocks for another
process"). Delays that fall as the rate rises fit writes of that size on
the board. The first version's writes could also have made covlink wait
on a full pipe. Its slow consumer, one 5 s run at 600 microseconds a
block, stayed within the pipe, so that was never measured before the ring
replaced it.

**covlink's recording buffer, now the size asked for.** `--record` had
the same fault: it asked glibc for a 1 MiB buffer without giving one, and
asked after the recording's magic was already written. So every recording
before this was written 4096 bytes at a time. covlink now gives
`setvbuf()` a buffer of its own before the first write, `--record-kib`
long, 1024 unless set. `covlink acq --rate 550000 --seconds 5 --record
FILE --record-kib K`, two rounds of each size; every run `LOSSLESS`, and
every recording `LOSSLESS` again when checked with `cov acqstream check`:

| `--record-kib` | Write calls, rounds 1 and 2 | covlink processor time, s |
|---|---|---|
| 4 | 3804, 3804 | 1.54, 1.00 |
| 64 | 239, 238 | 0.74, 0.76 |
| 1024 | 15, 15 | 0.76, 0.73 |
| 16384 | 1, 1 | 0.77, 0.77 |

The write calls are covlink's `syscw` in `/proc/PID/io`, read every 50 ms;
the table gives the last reading before it exited. One call is covlink's
own text, and a buffer's last flush can come after the last reading: with
16384 KiB the whole recording, 15.6 megabytes (MB), was still in the
buffer then.

Wheel SHA-256
`99d85a76f7126b380c83299e02d1eb67603061b7ba3ef455feab33aaef47dda1`, the
same on the board after `adb push`; its `covlink`
`922dd0cb6611ba208962ea522b9252e6e241a79ef35f4295aebf70de6d20fd55`.
The recording runs used the next build, whose `covlink` added
`--record-kib`:
`2276bac5c4a362bc7f9b2f0eb6908b437eba30112d25750faecf67ed33435c15`, the
same again when rebuilt from the final tree. That tree's wheel,
`fda8b6d374937c4255159f9376365d89ae10670636c3be53a674fb3830a3262c`, is the
one installed now. From it, `cov covlink --selftest` and
`python3 -m cov.blocks --selftest` passed, and so did one run of
`cov blocks run --rate 100000 --seconds 2 --record FILE --record-kib 256`:
`LOSSLESS`, covlink's line saying `buffer_kib=256`, and the recording
`LOSSLESS` when checked. The reports are kept outside the repository,
under `python/` in this board's folder of records.

## 2026-12-20, the `cov` package installed with pip

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, MCU image 0.6.1, Python
3.12.3. **Run:** `tools/covlinkbuild.py --dynamic` and
`python/covwheel.py wheel --covlink build/covlink-dynamic` on the bench
PC; on the board, `apt-get install --no-install-recommends python3-pip`,
then `python3 -m pip install --user --break-system-packages --no-index`
of the wheel, then each tool from the installed package, from `/tmp` so
nothing in the folder of earlier copies could load. Background in
[`notes/python/cov.md`](notes/python/cov.md).

**pip came with one other package and no compiler.** apt's history for
the install lists `python3-pip` 24.0+dfsg-1ubuntu1.3 and `python3-wheel`
0.42.0-2 and nothing else; `gcc` is still absent. Without
`--no-install-recommends`, apt's dry run listed 57 packages, among them
gcc 13, g++ 13, make and the Python headers.

**The wheel installs offline and runs.** Wheel SHA-256
`4c7d4039880806373acaad71671fee6e3456f7f222ef2749d0d43252a6db727e`, the
same on the board after `adb push`. pip put the package in
`~/.local/lib/python3.12/site-packages/cov` and `cov` in
`~/.local/bin`, with a warning that the folder is not on `PATH` yet; it
did not exist at this login, and Ubuntu's `~/.profile` adds it from the
next one. A pure-Python build of the same tree through `pip wheel .` on
the PC was byte-identical to `covwheel.py wheel`.

| Command, from the installed package | Result |
|---|---|
| `cov --version` | `cov 0.1.0` |
| `cov mcuwhoami --count 20` | 20 of 20 parsed with token `ventunoq-mcu-whoami` on `/dev/ttyACM0` |
| `cov usblink whoami` | the report, over the bulk link |
| `cov pageproxy --count 20` | 20 of 20 whole, fully rendered, uptime advancing, 0 stale restarts |
| `cov handshake levels` | `ready=1`, the MCU's counters with `dropped: 0` |
| `python3 -m cov.mcuwhoami --selftest` | 7 checks, 0 failed, on the parser the wheel carries |
| `cov acqstream run --rate 100000 --seconds 5` | LOSSLESS, 10423 blocks numbered and received |

**The wheel's `covlink` links glibc dynamically and reads as the static
one does.** The wheel carries `covlink` linked against the board's C
library, needing glibc 2.34 or later (the board has 2.39), 60008 bytes
against 723048 for the static build. The two were run alternately at
550 kHz for 5 s, three rounds, every recording checked afterwards with
`cov acqstream check`:

| Round | Dynamic, from the wheel | Static, `/tmp/cov-host/covlink` |
|---|---|---|
| 1 | LOSSLESS, 12822 records | LOSSLESS, 12822 records |
| 2 | LOSSLESS, 12824 records | LOSSLESS, 12823 records |
| 3 | LOSSLESS, 12824 records, 57352 blocks | LOSSLESS, 12820 records, 57345 blocks |

Every run: missing, gaps, late and dropped 0; the recordings' checks had 0
cyclic redundancy check (CRC) errors and 0 resyncs. One more dynamic run
checked in full: 57348 blocks numbered and received, 0 undecodable.
Hashes: dynamic `64c90a51b429194919417f3c4679299827ad80618a0d8ee8d49a86df9904528e`,
static `869c8894…`, the last of the four builds in "2026-12-19, the link
read in C".

The reports are kept outside the repository, under `python/` in this
board's folder of records.

## 2026-12-19, QAIC replaces the hand-written call encoding

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, MCU image 0.6.1, the
stock `qcom-fastrpc1` 1.0.15+repack2. **Run:** `tools/qaicbuild.sh`,
`tools/vendorcheck.py`, then `tools/dspcheck.py`,
and `tools/enginebench.py --engines hvx`, each with `--qaic`; for comparison, the committed `dspcheck.py` and `enginebench.py`
with their sources, exported with `git archive`; and two scratch scripts,
not kept, that alternate two builds of a program on one pinned core.
Background in [`notes/bench/dsp.md`](notes/bench/dsp.md), "Interfaces
generated by QAIC".

**QAIC builds from source with open tools.** `tools/qaicbuild.sh` cloned
`qualcomm/QAIC` at `a66a0019` and built version 01.00.51 with Ubuntu
22.04's Glasgow Haskell Compiler (GHC) 8.8.4 and `libghc-syb-dev` 0.7.1,
with no source change; upstream documents GHC 9.10.3 and Cabal, which
were not needed. The binary, SHA-256
`bcc216d71cb5d2e331f7accba8ac66a6f9e5286c5ad22471c834eac873ea0a26`,
reports the pinned commit through `--gitcommit`.

**The vendored files match upstream.** `vendorcheck.py --upstream` against
checkouts at the pinned commits: `vendor/fastrpc/` 6 files, `vendor/qaic/`
2 files, all matching. `inc/remote.idl` is published with carriage return
then line feed (CRLF) endings, 35 carriage returns, and is kept that way.

**The DSP check gives the same answer.** With the generated stub and skel
(report `dspcheck-qaic-final.txt`): the default session is refused with
`0x80000406`, `dynamic loading failed`; the unsigned session passes with
sum `0x616a5909`, mix `0xdd0e4eab` and magic `0x434f5644`, the values the
hand-written build returns. The module imports nothing, as before, and is
6160 bytes where the hand-written one was 4948. Hashes: module
`bc3cf42eb5c1a53a89c971a342599a9f452f0d496cd6c9ceb845ef247d330fdf`,
probe `d4b11b3eea47412d680bcb179139bcb05c9deee7b278e8d01bb6273ee0237b61`.

**The first build was not reproducible.** The generated code's error paths
log `__FILE__`, which embedded the temporary folder's path in the probe.
With `-fmacro-prefix-map` two builds give the hashes above; the module's
hash did not change.

**The generated encoding costs nothing measurable on `covdsp`.** The first
QAIC run's 16 KiB call came out at a 227.9 us minimum against 122.1 us for
the hand-written run before it, both unpinned. Pinned, the difference is
gone. Ten rounds, alternating three builds, the 16 KiB call's minimum per
run, all 60 runs passing:

| Core | Hand-written (us) | QAIC, scratch build (us) | QAIC, as `dspcheck.py` builds it (us) |
|---|---|---|---|
| 2, Cortex-A78C | 122.0 to 126.4 | 123.1 to 129.3 | 121.7 to 128.1 |
| 4, Cortex-A55 | 163.9 to 169.2 | 163.7 to 170.5 | 166.7 to 170.5 |

The QAIC build in this comparison predates the reproducibility fix; its
module is the same file.

**Every Hexagon vector extensions (HVX) kernel is still bit-exact.**
`enginebench.py --engines hvx` with QAIC passed, all 8 kernel forms
bit-exact; fft4096 is a 4096-point fast Fourier transform (FFT). Then
the two builds alternated on core 2, 3 rounds hand-written first and 5
rounds QAIC first, every run bit-exact:

| Kernel | Call minimum, hand-written (us) | Call minimum, QAIC (us) | DSP cycles, hand-written | DSP cycles, QAIC | Change |
|---|---|---|---|---|---|
| fir64 scalar | 943.3 to 1186.2 | 947.3 to 1194.7 | 1162724 | 1162695 | 0.0% |
| fir64 HVX | 176.7 to 182.1 | 178.9 to 185.4 | 42276 | 42257 | 0.0% |
| decimate16 scalar | 194.2 to 201.2 | 194.7 to 198.9 | 71250 | 71189 | -0.1% |
| decimate16 HVX | 152.6 to 159.2 | 154.9 to 160.5 | 21548 | 22819 | +5.9% |
| fft4096 scalar | 844.9 to 1053.9 | 926.4 to 1090.0 | 1016113 | 1022400 | +0.6% |
| fft4096 HVX | 553.2 to 648.9 | 547.8 to 659.4 | 524218 | 508328 | -3.0% |
| s24_to_f32 scalar | 126.7 to 128.6 | 125.3 to 128.5 | 15531 | 15593 | +0.4% |
| s24_to_f32 HVX | 121.7 to 125.1 | 118.8 to 125.3 | 2883 | 2883 | 0.0% |

DSP cycles are medians over the 8 runs. The call times of the two builds
overlap for every kernel. The FFT kernels' ranges are wide for both: over
the first 3 rounds the median of QAIC's minimums was 32 us higher for the
scalar FFT and 14 us higher for the HVX one; over the next 5, 43 us higher
and 68 us lower. A few rounds do not settle the sign of that difference.

Two cycle counts differ in every round: decimate16 HVX by +5.9% and
fft4096 HVX by -3.0%. The kernel source is unchanged, but its static
functions are inlined into a different caller, `covhvx_run` in place of
the hand-written `covhvx_skel_handle_invoke`, so the compiler schedules
them separately; the functions compiled out of line (`dspref_fir`,
`dspref_decimate`, `dspref_fft`, `dspref_s24_to_f32`) have identical
instructions in both modules, differing only in addresses, compared in
`llvm-objdump -d` output. The inlined code was not compared instruction
by instruction.

## 2026-12-19, MCU image 0.6.1: the fan, the lights and the power button

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, the boot of the entry
below; this project's MCU images 0.6.0 and 0.6.1, which add the stock
firmware's board duties in `mcu/src/sysutil.c`
([`notes/mcu/board-duties.md`](notes/mcu/board-duties.md)). **Run:**
`tools/mcuflash.py flash`, the checks named below, and two scratch tools
not kept in the repository: one reads and writes registers on Linux's
inter-integrated circuit (I2C) bus 13 through `/dev/i2c-13`, the other
prints key events from input devices. Times are Coordinated Universal Time
(UTC), from the board's clock.

**0.6.0 failed its health gate and was reverted.** The flasher checked the
signature, wrote the image and read it back matching; no `whoami` answered
within 20 s, so it wrote back the saved 0.5.5 image, which answered after
0.6 s. Linux's session was unbroken. The cause, read from source rather
than flashed for: the STM32 has one external interrupt line per pin number,
shared by every port, and Zephyr v4.5's driver gives a line to the first
port that asks and refuses any other with `EBUSY`
(`drivers/interrupt_controller/intc_gpio_stm32.c`). 0.6.0 asked for line 13
twice: for the power button on `PK13`, set up first at system start, then
for the wake line on `PG13`, in `main()`. The handshake's start failed, and
`main()` returns at that failure before it starts USB, so the image ran
with no USB device. No other pin interrupt is configured in the image.
0.6.1 moves wake to `PG12`, Linux's general-purpose input/output (GPIO) 63,
and leaves `PG13` an input, as the stock firmware sets it.

**0.6.1 was kept**: 90912 bytes, signed image SHA-256 `62241ebb…`, read
back matching, `whoami` after 0.6 s, Linux's session unbroken. Then, on
Linux:

| Check | Result |
|---|---|
| `mcuwhoami.py --count 20` | 20 of 20 |
| `handshake.py ready` | after a reset, ready fell once and rose once 0.54 s later, read by level every 1 ms on GPIO 96, with no extra change |
| `handshake.py idle` | 60.1 s: no attention interrupt, one MCU main-loop wake, the tool scheduled once |
| `handshake.py blocks` | 1000 of 1000, one interrupt each, none lost, late or damaged |
| `handshake.py burst` | 20 of 20 on one edge |
| `handshake.py wakegate` | no edge while not listening, one edge after wake rose, 5 of 5 |
| `covlink stream` | 10000 of 10000 chunks of 1011 bytes, 4.793 megabytes (MB) a second |
| `covlink sink` | 10000 of 10000 at one frame to a transfer, 1.641 MB/s. The 3.31 to 3.39 MB/s of "the link read in C" was at 16 frames to a transfer, which was not run here |
| `covlink acq --rates 120000,550000 --seconds 5 --record`, then `acqstream.py check` | lossless at both rates, 12500 and 57359 blocks, and the recording checks the same |
| `canloop.py` | `can0` to `can2`, 200 frames each, classic and flexible data-rate (FD), none missing, damaged or extra |

**The fan.** Before Linux had a driver on it, register file 0x2f held the
stock defaults: 0x66 in 0x30, the drive; 0x34 and 0x5D in the product and
vendor registers. Two reads of the tach registers 2 s apart gave 0x5A5E and
0x5A38. With the fan driver attached by hand
(`echo 13-002f > /sys/bus/i2c/drivers/emc2305/bind`, as root), the driver
wrote 0 to the drive, and the tach read 0. Linux then shows the fan in
`/sys/class/hwmon` and as cooling device `emc2305_fan`, steps 0 to 10,
bound to the CPU thermal zone `cpuss-0-0-thermal` (governor `step_wise`) at
its active trip, 38 °C with 3 °C of hysteresis. The devicetree's cooling
map gives it step 4 and up there.

Under eight busy loops for 90 s, sampled about every 3 s:

| When | Zone | Step | Drive register | Linux's `fan1_input` |
|---|---|---|---|---|
| start | 30.4 °C | 0 | 0x00 | 0 |
| 72 s | 37.1 °C | 0 | 0x00 | 0 |
| 75 to 90 s | 37.5 to 37.9 °C | 4 | 0x66 | 2422 to 2606 revolutions per minute (RPM) |
| 3 s after the load | 33.8 °C | 0 | 0x00 | 0 |

**The RPM figures in this entry are not the fan's speed.** This image wrote a raw
timer period where Linux expects a speed. The later count of the fan's pulses
gives about half as much, and no tachometer has checked that either.

At idle the zone reads 27 to 30 °C, so with the driver attached the fan
stops, where under image 0.5.5 it ran at a steady medium speed. The owner
saw it stopped at about 06:09. Later, Linux's step and the drive register,
read 0.2 s apart around a trip crossing, gave 4 and 0x00; 90 s later, and
for the 30 s after, they gave 4 and 0x66, with the fan at 2614 RPM. That
the step changed between the first two reads is likely and was not shown.

**Backup memory kept Linux's setting.** `handshake.py ready` reset the MCU
at about 05:59. After it, the drive register still held Linux's 0, not the
stock default 0x66, and the fan stayed stopped.

**The lights.** With the light driver attached by hand
(`echo 13-0022 > /sys/bus/i2c/drivers/leds-pca963x/bind`), Linux shows 12
lights in `/sys/class/leds`. The devicetree gives them colors and no names,
so the kernel calls them `pca963x:red`, `pca963x:green`, `pca963x:blue`,
then the same with `_1` to `_3`. Setting `red`, `green_1`, `blue_2` and all
three `_3` lines to 255 made registers 0x14 to 0x16 read 01 01 55, and the
owner saw, top to bottom, red, green, blue and white: suffix N is light N,
and light 0 is the top one. Set back to 0, the registers read 00 00 00.

**The power button.** With `gpio-keys` and `pmic_pwrkey`, the power key of
the Qualcomm power-management chip, both watched, the owner pressed the
board's button once. `gpio-keys` reported the Sleep key (code 142) down at
06:06:30.125 and up at 06:06:30.315; `pmic_pwrkey` counted no interrupt. So
the button reaches Linux through the MCU only. `systemd-logind` logged
"Suspend key pressed short.", 57 ms later "The system will suspend now!",
and refused, because `suspend.target` is masked. Its own handling of the
key reads `ignore` (its `HandleSuspendKey` property), so a program asked it
to suspend; which one was not identified. GNOME's key handler,
`gsd-media-keys`, holds logind's inhibitor for the key. For the 10 minutes
of the watch, GNOME's power-button action was `nothing`, so that a power
key could not start its power-off countdown; it was then put back to
`interactive`.

Under image 0.5.5, `PG9` was the ready line, and an MCU reset pressed the
Sleep key: logind logged "Suspend key pressed short." at 05:50:40, as the
flasher put 0.5.5 back. Under 0.6.1, the resets at about 05:53 and 05:59
logged none.

The board's other button is not the MCU's: it is GPIO 79, "Home Key" in the
kernel's key driver, which counted 2 interrupts for one press. Nothing on
the board acts on it.

**Traced:** Linux's bus 13 meets the MCU's I2C1, which the board definition
puts on `PB8` and `PB9`: Linux reads and writes the register files this
image serves there. The entry below left that open.

**Not shown:** that both drivers attach by themselves at the next boot;
the reboot after a 10 s hold; the 1.8 V fault path at start.

## 2026-12-19, remote desktop on the board

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, `gnome-remote-desktop`
46.3-0ubuntu1.2. **Changed,** so that the owner can reach the board's
desktop from the bench PC with Windows' Remote Desktop Protocol (RDP)
client:

| State now | Undo |
|---|---|
| GNOME desktop sharing, which shows the logged-in user's desktop, on port 3389, with the login user's credentials | `grdctl rdp disable` |
| GNOME Remote Login, which starts a login screen of its own, on port 3390, with a Transport Layer Security (TLS) key and certificate made for it under `/var/lib/gnome-remote-desktop` | as root, `grdctl --system rdp disable` |
| no screen lock: `org.gnome.desktop.screensaver lock-enabled` false | `gsettings reset org.gnome.desktop.screensaver lock-enabled` |
| no idle blanking: `org.gnome.desktop.session idle-delay` 0 | `gsettings reset org.gnome.desktop.session idle-delay` |
| no suspend on inactivity: `org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type` `nothing` | `gsettings reset org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type` |

The settings are the login user's, `arduino`. Desktop sharing refused
sessions with "Session creation inhibited" in its log while the screen was
locked, and again, with the lock off, while GNOME's screen shield was up,
which it raises after the idle delay. With both off, the shield, taken
down over its D-Bus interface, still read down 14 minutes later, and at
06:14:50 the owner's Windows client opened a session through desktop
sharing on port 3389. A screen on the board no longer blanks.

**Remote Login fails with the Windows client.** The first authentication
passed, the login screen started and the client was sent on to it, and the
second authentication failed: "client authentication failure", logged
twice by the handover service. This matches Ubuntu's bug 2141992, filed
against a later GNOME. So from Windows the board is reached through
desktop sharing, which needs `arduino` logged in at the board: after a
reboot, someone logs in at its own keyboard and screen first.

## 2026-12-19, the fan and light controllers Linux expects

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, this project's MCU image
0.5.5, the boot of the entry below. **Read:** `/sys/bus/i2c/devices`,
`lsmod`, `modinfo`, `/sys/class/hwmon` and `/sys/class/leds` on the board;
on the bench personal computer, the stock MCU flash backup of 2026-12-17
and Arduino's loader source, `arduino/ArduinoCore-zephyr` (Apache-2.0)
commit `a704d56`, `loader/fixups.c`.

**What Linux has.** Its device tree puts a bus driven from two
general-purpose input/output (GPIO) lines,
`cci1_i2c1_gpio` (bus 13, lines 567 and 568), with two devices on it: an
`emc2305` fan controller at 0x2f and an `nxp,pca9635` light controller at
0x22. Both devices exist; neither has a driver bound, though the fan driver
is built into the kernel and the light driver's module, `leds_pca963x`, is
loaded. So Linux shows no fan in `/sys/class/hwmon` and none of the
controller's lights in `/sys/class/leds`. Nothing in the kernel log names
either device.

**What answered there.** The stock MCU firmware: the loader's `fixups.c`
makes the MCU's I2C1 answer at 0x2f and 0x22 as two 256-byte register
files (Zephyr's electrically erasable programmable read-only memory, or
EEPROM, target) and acts on what Linux writes:

| Register file | What the stock MCU does with it |
|---|---|
| 0x2f, the fan controller | register 0x30 sets the fan's pulse width on `PG15` (timer 16, channel 1): a 2550 µs period, high for the register's value times 10 µs; at power-on 0x66, 40% |
| | the tach on `PA7` (timer 14, channel 1) is measured continuously and its period written to registers 0x3E and 0x3F every 2 s |
| 0x22, the light controller | registers 0x14 to 0x16 switch 12 lines on or off, the four red, green and blue lights; no dimming |
| both | kept in the MCU's backup memory, so an MCU reset keeps the fan speed and lights; cleared at power-on |

The same `fixups.c` also makes `PG9` follow the power button (`PK13`),
forces a reboot through `PK11` when the button is held 10 s, and checks a
1.8 V fault line at start-up. The stock flash backup holds the same code:
the magic number that marks its backup memory, 0x67F44F76, sits at offset
0x59A4 in both banks and in Arduino's own prebuilt loader for this board,
and the image names `eeprom@22` and `eeprom@2f`.

**The fan.** By the owner's observation, the fan on the heatsink has run at
a steady medium speed through the whole project, under the stock firmware
and under this project's image. Its speed was not measured. This project's
image does not configure `PG15` or `PA7`, so with it the fan's drive is
whatever the circuit between `PG15` and the fan's connector makes of a pin
the MCU leaves alone; the schematic shows an open-drain buffer there
(SN74LVC1G07, U32), and the Phase 8 benchmarks ran in this state.

**Not traced:** that bus 13's lines reach the MCU's `PB8` and `PB9`, the
schematic's `I2C1_1V8` net
([`notes/mcu/handshake.md`](notes/mcu/handshake.md)). That the stock MCU
answers at those two addresses is from its source and its flash image; no
transfer on the bus was seen.

## 2026-12-19, the link read in C

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, image 0.5.5, the same boot
as the entry below (`boot_id` `cd859787…`), a desktop session logged in,
Ethernet connected, Linux as shipped: no pinning or idle hold unless a row
says so. Cores 0 to 3 are Cortex-A78C, 4 to 7 Cortex-A55.
**Tools:** `host/covlink`, a static aarch64 binary from
`aarch64-linux-gnu-gcc` 11.4.0 with `-O2 -static`, run as user `arduino`
from `/tmp/cov-host`; 32 receive requests queued unless a row says
otherwise ([`notes/host/covlink.md`](notes/host/covlink.md)). Recordings
were checked on the bench personal computer with
`tools/acqstream.py check`. Four builds were used, named by what changed:
the first, until the interval check moved (below); then with it moved; then
from `tools/covlinkbuild.py` (`75601074…`); then with the sweep's exit
status fixed (`869c8894…`). The stream and sink paths did not change
between them.

**MCU to Linux, `covlink stream --count 20000 --size N`**, against the
Python reader's re-check on this kernel (the Phase 4 rows of the entry
"2026-12-19, Phases 3, 4 and 6 again on kernel 1093", as shipped), in
megabytes (MB) per second:

| Chunk data | Python, MB/s | C, 1 request queued | C, 32 queued | Transfers a second, C, 32 queued |
|---|---|---|---|---|
| 1011 bytes | 0.728 | 2.942, 2.784 | 4.791, 4.792, 4.791 | 4742 |
| 507 bytes | 0.887 | | 4.055 | 8000 |
| 64 bytes | 0.153 | | 0.512 | 8000 |

Every chunk arrived intact and in order in every run. At 507 and 64 bytes,
20000 chunks took 2.498 s each, one transfer per 125-microsecond USB
microframe; the MCU sends one transfer at a time, so with requests always
waiting on Linux that rate is the MCU's. The C reader spent 790 to 970 ms of
processor time on each 1011-byte run of 4.2 to 7.3 s.

**Linux to MCU, `covlink sink --count 20000 --size N --batch B`**, B frames
per transfer:

| Chunk data | Python, MB/s | C, 1 frame per transfer | C, batched |
|---|---|---|---|
| 1011 bytes | 1.686 | 2.062, 2.091 | 3.386, 3.313 (16) |
| 507 bytes | 1.003 | | 2.828 (16) |
| 64 bytes | 0.393 | | 2.470 (64) |

The MCU counted every chunk, in order, with no data or check-field error.

**The converter at 120 kHz**, 5 s runs (one of them 2 s), after the
interval check moved:

| Reader | Runs | Runs with loss | Queue peak | Reader's processor time per run |
|---|---|---|---|---|
| C, not pinned | 11 | 0 | 1 of 64 | 586 to 637 ms per 5 s run; 1059 and 1201 in the two that ran partly or wholly on cores 4 to 7 |
| C, `--cpu 5` (Cortex-A55), all recorded | 6 | 0 | 1 of 64 | 1349 to 1375 ms |
| Python, not pinned (entry below) | 23 | 11 | | |
| Python, `taskset -c 5` (entry below) | 4 | 3 | | |

At 120 kHz the MCU sent each block in a transfer of its own: 12502 to 12505
transfers for about 12503 blocks.

**Where loss starts**, `covlink acq --rates ... --seconds 5`:

| Rate | `--cpu 5`, recorded | Not pinned |
|---|---|---|
| 120 to 300 kHz | lossless, queue peak 1 to 9 | lossless, peak 1 |
| 400 kHz | lossless, peak 21 and 44 | lossless, peak 3 (three runs, one of 2 s) |
| 450 kHz | | lossless, peak 5 (twice) |
| 500 kHz | | lossless, peak 5 (twice) |
| 550 kHz | lossless, peak 8 | lossless, peak 8 |
| 600 kHz | 2742 of about 62500 dropped, twice | 2746 dropped |
| 800 kHz | 40588 dropped | 40578 dropped |

Every block the MCU sent arrived, at every rate; the loss at 600 and 800 kHz
is blocks the MCU dropped with its queue full, the same number whether the
reader ran on a fast core or a slow one. The MCU sent 31246 to 40005
transfers in a 5 s run at 300 and 400 kHz, 12760 and 12767 at 550 kHz, and
3992 to 3996 at 600 kHz: the recorded run there put 59794 blocks in 3992
transfers, so nearly every one carried 15 blocks, 4035 bytes, the most its
4096-byte staging buffer holds. The pinned Cortex-A55 at 400 kHz,
recording, used 2849 and 2857 ms of processor time a run, and is the least
margin seen: a queue peak of 44 of 64.

**The full checks agree.** `acqstream.py check` judged the 20 recorded runs
made after the interval check moved, 120 kHz to 800 kHz: every verdict and
every dropped count matched covlink's, no block was off the triangle
(`bad_shape=0`), no frame failed its check field, and at 550 kHz the
recorded blocks hold 550356 samples a second.

**Judged against zero.** With the first build, 4 of 10 runs at 120 kHz said
`LOSS`, each with one or two bad intervals, though every block had arrived
and the MCU's queue never held more than one. A recording of six more runs
with that build, one of them reported `LOSS` the same way, decoded in Python:
every block of all six measured 399 to 403 microseconds against the
expected 400, and `acqstream.py check` passed all six. covlink had checked
each interval inside the chunk callback, against the expected span read
from the start reply; a block that arrived in the same batch as that reply
reached the callback first and was judged against zero. The intervals are
now judged after the run ([`notes/host/covlink.md`](notes/host/covlink.md),
"Judged against zero").

**Sweep exit status.** `acqstream.py sweep` exited 0 only when its highest
lossless rate was its first, so a sweep lossless past its first rate exited
1, against its own documentation. It and `covlink acq --rates` now exit 0
when the first rate is lossless.

**So:** the blocks lost at 120 kHz on this kernel were the Python reader's.
Read in C, the converter is lossless up to 550 kHz whichever core Linux
picks, and loses blocks from 600 kHz, where the MCU's queue fills while the
reader keeps up. That the MCU's processor is what runs out at 600 kHz is
inferred from the same loss on fast and slow cores and from the drop in
transfers; it was not traced on the MCU. Nothing on the MCU was changed.

## 2026-12-19, why the converter loses blocks at 120 kHz on kernel 1093

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, image 0.5.5, after a power
cycle (`boot_id` `cd859787…`), with a desktop session logged in at the
board's own keyboard and screen, Ethernet connected. Cores 0 to 3 are
Cortex-A78C and cores 4 to 7 Cortex-A55 (part numbers 0xd4b and 0xd05).
**Tools:** `tools/acqstream.py run --rate 120000 --seconds 30`, Linux as
shipped unless a row says otherwise; and a watcher, kept outside the
repository, that ran the reader as its child and read every 10 ms the CPU
it was on (`/proc/PID/stat`), how long it had waited for a CPU
(`/proc/PID/schedstat`, the run-queue delay), and that CPU's clock
(`scaling_cur_freq`).

**The same kernel gives different runs.** In this boot, 120 kHz lost blocks
in 1 of 3 runs and then 3 of 6, and 110 kHz in 1 of 3, where the entry
below, from the boot before, saw loss in all six runs at 120 kHz and in
none of three at 110 kHz. During the first six runs, about three minutes,
Ethernet raised 2997 interrupts and the USB host controller 158489, all on
CPU 0.

**What the reader's placement and priority do:**

| Reader | Runs | Runs with loss | Queue peak in the lossless runs |
|---|---|---|---|
| not pinned, normal priority | 6 | 3: 820, 2 and 588 dropped | 15 to 17 of 64 |
| pinned to CPU 2 (`taskset -c 2`), normal priority | 6 | 0 | 7 to 14 |
| not pinned, real-time priority (`chrt -f 50`) | 6 | 0 | 8 to 24 |
| pinned to CPU 2, real-time priority | 6 | 0 | 7 to 17 |

**Where the reader ran.** Under the watcher, 14 more runs, not pinned, at
normal priority:

| Runs | Share of samples on cores 4 to 7 | Longest wait for a CPU |
|---|---|---|
| 7 with loss: 39, 43, 87, 176, 86, 58 and 16 dropped | 80 to 99% each | 0.7 ms |
| 7 lossless | 0 to about 45% each; the rest mostly on core 1 | 4.5 ms |

The reader was not held off a CPU: the longest wait in a run with loss was
0.7 ms, against the 4.5 ms of a lossless one. In the six of these runs that
also recorded the clock, cores 4 to 7 ran at a median 1209 MHz whenever the
reader was on them; their top operating point is 1958.4 MHz.

**Pinned to a Cortex-A55 core** (`taskset -c 5`), the reader lost blocks
in 3 of 4 runs of 30 s at 120 kHz (34, 2 and 54 dropped), and the fourth
was lossless with the queue peaking at 55 of 64. The core ran at a median
1209 MHz in all four.

**The new frequency floors are not the cause.** Kernel 1093's device tree
adds lower operating points to each cluster: 902.4 and 1017.6 MHz for
cores 0 and 1, 940.8 and 1094.4 MHz for cores 2 and 3, and 844.8 MHz for
cores 4 to 7. It also corrects the 1459.2 MHz point of cores 4 to 7, which
1078's tree gives as 14592 MHz. Kernel 1078's lowest points were 1190.4,
1267.2 and 1113.6 MHz. With each cluster's minimum raised to those, 1 of 6
watched runs still lost 46 blocks, with the reader on cores 5 and 6 for
89% of samples, and cores 4 to 7 again ran at a median 1209 MHz. The
minimums were set back to 902.4, 940.8 and 844.8 MHz afterwards.

**So:** at 120 kHz the reader keeps up on a Cortex-A78C core, and on a
Cortex-A55 core, at the 1209 MHz the governor gives it there, it falls
behind in most runs. Left to itself, Linux ran it mostly on the Cortex-A55
cores in about half of these runs. Pinned to CPU 2 at normal priority,
which needs no root, a sweep of 10 s runs was lossless at 140, 160, 200
and 300 kHz, and lost blocks at 400 kHz, where 313403 samples/s arrived.

**Energy-aware placement is off, so the energy model does not steer the
reader.** `/proc/sys/kernel/sched_energy_aware` reads as empty. In Linux
6.8's `kernel/sched/topology.c`, `sched_energy_aware_handler` returns an
empty read when `sched_is_eas_possible()` is false, and that function
requires the schedutil governor on every core; cores 2 and 3 run ondemand,
as they did on 1078 in Phase 1. Placement is then by core capacity, which
reads 915 for cores 0 and 1, 1024 for 2 and 3, and 446 for 4 to 7.

**Not traced:** whether kernel 1078 put the reader on the Cortex-A55 cores
less often. Its three runs at 120 kHz were lossless with the queue peaking
at 26 to 33 blocks; where the reader ran was not recorded. In this boot,
unpinned runs at normal priority lost blocks in 11 of 23, so three
lossless runs on 1078 do not settle it.

**Kernel 1078 no longer starts its drivers.** Booted once through
`grub-reboot`, it refused 219 module loads, each with a line such as
`failed to validate module [udc_core] BTF: -22`, among them the USB device
controller core, so neither adb nor Ethernet came up, and the board was
power-cycled back to 1093. Its previous boot, `5e92d936…`, the one the
updates ran in, ended at 03:01 Coordinated Universal Time on 2026-12-19
with no such refusal.
The package log shows `linux-image-6.8.0-1078-qcom` reinstalled at the same
version, 6.8.0-1078.83, during the 2026-12-19 updates, and
`linux-modules-6.8.0-1078-qcom` left as it was; Ubuntu's archive is now the
only source listed for either. This kernel refuses a module whose type
information does not match its own (`MODULE_ALLOW_BTF_MISMATCH` is not
set). That the stock image's 1078 kernel was a different build of the same
version is inferred from this, not shown.

## 2026-12-19, Phases 3, 4 and 6 again on kernel 1093

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom` (package 6.8.0-1093.98),
`boot_id` `be8d6f9c…`, no Linux restart during the runs; the MCU on its own
image 0.5.5 (SHA-256 `8e1d0664…416e`), the router units disabled, sleep
disabled. The Phase 3, 4 and 6 entries below ran on `6.8.0-1078-qcom`.
Since then the board has also taken the 2026-12-18 package updates, an
Ethernet link and Rusticl, and Phase 4 ran on image 0.3.3, not 0.5.5.
**Tools:** `tools/usblink.py`, `canloop.py`, `acqstream.py`,
`mcuwhoami.py` and `pageproxy.py` on the board, each identical by SHA-256
to the committed file, run as the login user except where noted. For the
link, deep idle was held off by a wrapper that held `/dev/cpu_dma_latency`
open at 0 around one command, as root; for the converter, by
`acqstream.py --idle-off`.

**Phase 4, the link: the same results.** `usblink.py lengths`: every
argument length 0 to 1014, 1014 intact, 0 errors, and the one too long for
a reply refused, as before. `canloop.py --count 200`, as root: 200 of 200
frames on each of `can0` to `can2`, none missing, damaged or extra.

Latency, `usblink.py latency --iters 1000`, deep idle held off, three
runs; medians in microseconds, every echo intact:

| Size | Run 1 | Run 2 | Run 3 | Phase 4, kernel 1078 |
|---|---|---|---|---|
| 1 B | 155.6 | 125.2 | 156.0 | 131.8 |
| 16 B | 167.1 | 164.6 | 167.6 | 159.6 |
| 64 B | 174.2 | 174.1 | 174.8 | 165.5 |
| 128 B | 178.2 | 177.1 | 177.2 | 171.2 |
| 192 B | 248.2 | 248.1 | 248.6 | 248.9 |
| 224 B | 248.5 | 248.5 | 257.1 | 248.7 |
| 512 B | 391.6 | 373.2 | 495.8 | 373.6 |
| 1000 B | 498.6 | 498.4 | 498.8 | 498.9 |

Between runs the 1-byte median moved between 125 and 156 µs and the
512-byte median between 373 and 496 µs; the kernel-1078 values fall inside
those spreads. One stock run, deep idle not held off, gave medians of 128.0
to 1030.6 µs, varying by size as unevenly as the stock runs on 1078 did.

Streams of 20000 chunks, `usblink.py stream` and `sink`, in megabytes (MB)
per second of chunk data; each cell is one run, and no run lost, delayed or
damaged a chunk:

| Direction | Chunk data | Stock | Deep idle off | Phase 4, kernel 1078: stock / deep idle off |
|---|---|---|---|---|
| MCU to Linux | 1011 B | 0.728 | 3.156 | 0.719 / 3.332 |
| MCU to Linux | 507 B | 0.887 | 2.518 | 0.386 / 2.839 |
| MCU to Linux | 64 B | 0.153 | 0.478 | 0.103 / 0.548 |
| Linux to MCU | 1011 B | 1.686 | 3.220 | 1.281 / 2.935 |
| Linux to MCU | 507 B | 1.003 | 2.644 | 0.701 / 2.712 |
| Linux to MCU | 64 B | 0.393 | 0.708 | 0.822 / 1.033 |

`--no-wait`: 5207 sent, 14793 dropped and numbered, 5207 received, 14791
gaps, 0 late; the 2 drops after the last chunk received leave no gap.

**Phase 6, the converter: with Linux as shipped, loss now starts at
120 kHz.** `acqstream.py run` and `sweep`, judged as in the Phase 6 entry:

| Linux idle states | Rate | Runs | Result | Kernel 1078 |
|---|---|---|---|---|
| as shipped | 100 kHz | 1 of 60 s, then 3 of 30 s | LOSSLESS each; queue peak 17 of 64 | LOSSLESS, 1 of 60 s |
| as shipped | 110 kHz | 3 of 30 s | LOSSLESS each; queue peak 27, 38 and 51 | not run |
| as shipped | 120 kHz | 3 of 30 s, twice | **loss in all six:** 159, 258 and 90, then 825, 251 and 516 of about 75000 blocks dropped, the queue full | LOSSLESS three times; queue peak 26 to 33 |
| as shipped | 140 kHz | 1 of 10 s | 806 of 29176 dropped | 1425 of 29183 dropped |
| as shipped | 160 to 800 kHz | 1 of 10 s each | dropped, queue full; 145685, 154872, 162659, 191049 and 145288 samples/s arrived at 160, 180, 200, 400 and 800 kHz | dropped; 138177, 147833, 165268, 282767 and 250530 samples/s |
| as shipped | 1.2 MHz | 1 | refused at start, status 3 | the same |
| deep idle held off | 100, 120 kHz | 1 of 10 s each | LOSSLESS | LOSSLESS |
| deep idle held off | 140 kHz | 1 of 10 s | 25 of 29173 dropped | LOSSLESS |
| deep idle held off | 160, 180, 200, 400 kHz | 1 of 10 s each | LOSSLESS | 20 dropped at 160 kHz in one burst; the rest LOSSLESS |
| deep idle held off | 160 kHz | 3 of 30 s | LOSSLESS each, 100001 blocks | LOSSLESS each |
| deep idle held off | 400 kHz | 3 of 30 s | 1 block refused by the MCU on its interval in the first; LOSSLESS in the second; 3 of 250003 dropped in the third | 42 of 250005 dropped in one of three |
| deep idle held off | 600, 800 kHz | 1 of 10 s each | dropped, queue full; 544115 and 390856 samples/s arrived | dropped; 455084 and 397912 samples/s |

Every run reported 0 direct memory access (DMA) or converter overruns, 0
send failures, 0 blocks with values off the triangle, and a median interval
equal to the expected one. A0 read 1532 to 1537 with the
digital-to-analog converter (DAC) held at 1536. The one interval refusal is
the first on this image: every run on 1078 reported none.

So, on the board as it is now: with Linux as shipped, 110 kHz is lossless
and loss starts at 120 kHz, which was lossless on 1078; at 110 kHz the
queue already peaks at 27 to 51 of 64. With deep idle held off, 160 kHz
still holds for 90 s.

**What was ruled out, and what was not.** The CPU idle states read the same
as on 1078: wait for interrupt at 1 µs, then `cpu-sleep` states with exit
latencies of 1250 to 1763 µs, under the `menu` governor. Arduino's
distribution-terms screen, which keeps the login manager in
`activating (start-pre)` and keeps restarting a client that fails, ran in
both boots: its journal lines came at 1.76 a second on 1078 and 1.79 now.
Not traced: which of the kernel, the package updates and the Ethernet link
moved the onset.

**Phase 3: the same results.** `mcuwhoami.py --count 20`: 20 of 20 parsed
cleanly with token `ventunoq-mcu-whoami`. `pageproxy.py --count 20`,
twice: 20 of 20 each, renders 1 to 40, 0 stale restarts. The page is 2536
to 2538 bytes on 0.5.5, against 1576 to 1579 on 0.2.0, and each fetch took
4.6 to 8.4 ms, with no step to about 29 ms as on 0.2.0. Over Hypertext
Transfer Protocol (HTTP), as before: `GET /` 200 with 2538 bytes in 6.4 ms,
`/index` and `/index?x=1` 200, `/absent` 404 "no such page: absent",
`/a/b` 404, `HEAD /` 200 with `Cache-Control: no-store` and `X-Render`, and
10 `GET /` at once all 200.

**Result:** Phases 3 and 4 give the same results on kernel 1093 and image
0.5.5, within their run-to-run spread. Phase 6's "lossless at 120 kHz with
Linux as shipped" does not hold on the board as it is now: 110 kHz is
lossless, and 120 kHz lost blocks in all six runs.

## 2026-12-19, the ledger's kernel row on kernel 1093

**Board:** Ventuno Q. **What was done:** the kernel row of `LEDGER.md`
named Ubuntu's `linux-qcom` 6.8.0-1078.83, which the 2026-12-18 updates
replaced, so the row was checked again on the running kernel, over adb:
the package version with `dpkg-query`, the kernel's taint value from
`/proc/sys/kernel/tainted`, every loaded module's `taint` file under
`/sys/module`, and this boot's kernel log with `journalctl -k -b`.

- **Kernel:** `6.8.0-1093-qcom`, from the package
  `linux-image-6.8.0-1093-qcom` 6.8.0-1093.98.
- **Modules:** 195 loaded, and every one's `taint` file is empty, so none
  carries the out-of-tree or proprietary taint.
- **The kernel's taint value is 4.** The boot log has no line naming a
  taint. It has 12 lines whose message begins
  `CPU features: SANITY CHECK: Unexpected variation in`, naming the feature
  registers `SYS_ID_AA64ISAR0_EL1`, `SYS_ID_AA64ISAR1_EL1` and
  `SYS_ID_AA64MMFR2_EL1`, each reported once for each of CPUs 4 to 7 as
  differing from the boot CPU's value.

**Result:** the row's module claim holds on 1093, and the row now names
6.8.0-1093.98.

## 2026-12-19, asking Qualcomm for the two headers

**Board:** none. **What was done:** the Hexagon matrix extensions (HMX)
cannot be used without the request that powers HMX up, so Qualcomm was
asked, in its open FastRPC repository, to publish the two
headers HMX needs.

- **The earlier request.**
  [`qualcomm/fastrpc#193`](https://github.com/qualcomm/fastrpc/issues/193),
  "Open sourcing of DSP headers", was closed on 2026-02-18 by a Qualcomm
  contributor: "Closing the issue as there are no plans to open source DSP
  headers as of now." On 2026-03-30
  [the same contributor](https://github.com/qualcomm/fastrpc/issues/193#issuecomment-4152321740)
  listed what basic offload to the digital signal processor (DSP) needs,
  said Qualcomm's interface definition language (IDL) compiler had just been
  published as `qualcomm/QAIC`, so that offload needs no proprietary DSP
  headers, and named the Hexagon software development kit (SDK), including a
  Community Edition with no login, as the supported way to get the headers.
- **What that leaves.** The IDL compiler generates skels and stubs, which
  this project writes by hand. HMX needs two calls into the DSP runtime that
  are neither: `HAP_compute_res.h`, which reserves tightly-coupled vector
  memory (VTCM) and locks HMX, and `HAP_power.h`, which carries the power
  request. No public page found states the Community Edition's license: the
  Software Center catalog pages render only with JavaScript, and the copy
  republished on GitHub carries no license.
- **The request.**
  [`qualcomm/fastrpc#451`](https://github.com/qualcomm/fastrpc/issues/451),
  filed 2026-12-19, asks Qualcomm to publish the two headers under
  BSD-3-Clause in that repository, beside the `HAP_farf.h`, `HAP_debug.h`
  and `HAP_pls.h` it already publishes, or to state whether open projects
  may use the Community Edition's headers. It links #193, so readers there
  see it.
- **Not done: reading the layout out of the board's binaries.** The DSP
  firmware and libraries come from Ubuntu's `linux-firmware-dragonwing`
  20260612, whose copyright file gives the Qualcomm files no license: "All
  Rights Reserved. Confidential and Proprietary - Qualcomm Technologies,
  Inc." A layout read from them could not be listed in
  [`PROVENANCE.md`](PROVENANCE.md) under an open license.

**Result:** HMX waits on that request. If Qualcomm publishes the headers, or
says open projects may use the Community Edition's, HMX can be measured
here with the power request in place.

## 2026-12-19, an open route to the matrix extensions

**Board:** none. **What was checked:** whether code for the Hexagon matrix
extensions (HMX) of the Ventuno Q's compute digital signal processor (DSP)
can be built with open tools. It was prompted by an open project that runs
Hexagon vector extensions (HVX) code on this board's DSP without Qualcomm's
Hexagon software development kit (SDK).

**LLVM's main branch has HMX; no release does.** The HMX instructions,
intrinsics, builtins and the header `hmx_hexagon_protos.h` landed on LLVM's
main branch in commits `96b0a96f1a` (2026-11-19) and `72a04b85b2`
(2026-12-15). Release `llvmorg-23.1.8` has neither, and Qualcomm's open
`toolchain_for_hexagon` follows LLVM releases, newest 23.1.6. Ubuntu's clang
21.1.8, which builds this project's HVX kernels, refuses
`bias = mxmem2(...)` as an unrecognized instruction and has no `-mhmx`
option.

**A clang built from main assembles them.** clang and lld were built from
LLVM commit `f55a4524915`, for the Hexagon target only, in Windows Subsystem
for Linux (WSL) on the bench personal computer (PC): 27 minutes from
download to finish with 16 compile jobs, and a 2.1 GiB build tree. The
configuration, with CMake from PyPI in a virtual environment and nothing
installed system-wide:

```
cmake -G Ninja -S llvm -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DLLVM_USE_LINKER=lld \
  -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=Hexagon \
  -DLLVM_ENABLE_ASSERTIONS=OFF -DLLVM_PARALLEL_COMPILE_JOBS=16 -DLLVM_PARALLEL_LINK_JOBS=2 \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF \
  -DLLVM_INCLUDE_DOCS=OFF -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_ENABLE_ARCMT=OFF
ninja -C build clang lld llvm-objdump llvm-nm llvm-readelf
```

With it, `--target=hexagon -mv75 -mhvx -mhmx` defines `__HMX__` and
`__HMX_ARCH__` 75. A test file using the four HMX instruction forms of the
project below compiles, and `llvm-objdump --mcpu=hexagonv75 --mattr=+hmx`
decodes it back to the same four instructions; without `--mattr=+hmx` it
prints them as unknown. Without `-mhmx` the file is refused. Whether these
encodings run correctly on the DSP is not measured.

```
9203c3fe { bias = mxmem2(r3) }
920044e2 { activation.hf = mxmem(r0,r4):deep
9201e4ef   weight.hf = mxmem(r1,r4) }
a6e2e504 { mxmem(r2,r5):after.hf = acc }
```

**Powering HMX up.** Qualcomm's open `hexagon-mlir` (BSD-3-Clause) powers
HMX up with an HMX request to the DSP runtime's `HAP_power_set`, after a
core clock vote, because an HMX-only vote drops the core clock on v75. It
takes the request's layout from the SDK's `HAP_power.h` instead of defining
it, and Qualcomm's open stand-in for that header in `QcNode` has no HMX
request. No open definition of the request was found.

**Unsigned code.** A port of `afsozer/hexagon-qwen4` to this board,
`zenodante/hexagon-qwen4-v75`, published under the MIT License, reports HMX
results from a DSP session opened in unsigned mode, the way this project's
benchmark opens it. Its HMX build uses Qualcomm's `hexagon-clang` 19.0.07
and the Hexagon SDK 6.6 headers. This is that project's report, not a
measurement here.

**Correction to the 2026-12-18 entry.** It said no open toolchain targets
HMX; that holds for LLVM's releases, and LLVM's main branch was not checked.
It also said a benchmark built with the SDK could not be published here.
That refers to the program: results measured under Qualcomm's agreement can
still be recorded here as results.

**Result:** HMX is still not measured. Next is a minimal check on the board,
built with this clang and using only the calls that reserve and lock HMX, to
find out whether unsigned code can use HMX here and whether the power
request is needed.

## 2026-12-18, Phase 8 closed without the matrix extensions

**Corrected 2026-12-19:** LLVM's main branch has HMX support, and the
publication point below refers to programs, not results; see [the 2026-12-19
entry](#2026-12-19-an-open-route-to-the-matrix-extensions).

**Board:** none. **What was checked:** which toolchains can build code for
the Hexagon matrix extensions (HMX) of the Ventuno Q's compute digital
signal processor (DSP), Hexagon v75.

**No open toolchain does.** Upstream clang, which builds this project's
Hexagon vector extensions (HVX) kernels, has no HMX target. The llama.cpp
`ggml-hexagon` backend that `PLAN.md` named is built with Qualcomm's Hexagon
software development kit (SDK), not with open tools.

**Qualcomm's Hexagon SDK is the only route found.** Version 6.7.0.1 was
installed on the bench personal computer (PC) through Qualcomm Software
Center, under Qualcomm's license agreement for it. Under that agreement, the
SDK and everything in it is Qualcomm's confidential material. So a benchmark
built with it could not be published here, and a reader could not rebuild or
check it without entering the same agreement. This project publishes only
what any reader can rebuild from what is in the repository and open
toolchains.

**The work on this project is done with an artificial intelligence (AI)
assistant whose processing location could not be confirmed.** Reading the
SDK's contents through it was stopped once that was found, and no HMX code
was written. Nothing from the SDK is in this repository.

**Result:** HMX is not measured. Phase 8 is closed on the central processing
unit (CPU), the DSP's scalar core and HVX, and the graphics processing unit
(GPU), all measured in the Phase 8 entry below. HMX numbers can still be
added, measured by someone working under Qualcomm's agreement and recorded
as results only.

## 2026-12-18, Phase 5 on kernel 1093: the ready line through the key device

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, the MCU on its own image
0.5.5, the router units disabled, sleep disabled as in the entry below.
**Tools:** `tools/handshake.py`, run on the board as the login user;
`tools/mcuflash.py`.

**The ready line.** General-purpose input/output (GPIO) 69 belongs to the
kernel's key driver on this kernel, so `handshake.py` now reads it through
that driver's input device when it cannot request the line, and prints
`ready_via=key device /dev/input/event0`. Why this way, and what it needs,
is in [`notes/mcu/handshake.md`](notes/mcu/handshake.md), "Ready through the
key device". Every Phase 5 check passed:

| Check | Result |
|---|---|
| `levels` | ready 1, attention 0, wake 0, read through the key device |
| `ready`, twice | ready fell once and rose once, 0.55 s after each reset; no extra edge; the MCU counted one change |
| `idle --sec 60` | no attention event or interrupt, one MCU main-loop wake, 10 ms of the tool's own CPU time |
| `blocks --count 1000` | 1000 received, none lost, late or damaged; 1000 rising edges and 1000 interrupts |
| `burst --count 20` | 20 received in one edge and one `take` call |
| `wakegate` | no edge while nobody listened; 5 queued; one edge after wake rose; 5 received |

Each reset reached `systemd-logind` as "Suspend key pressed short", and the
board stayed up.

**BOOT0 was floating.** The first `ready` run left the MCU in
STMicroelectronics' bootloader, `0483:df11`, not on its own image. The stock
router's start-up is what drove line 47 (BOOT0) low, and with the router
disabled since Phase 3, nothing drove it after a reboot. With line 47 driven
low, one more reset brought the own image back, answering `whoami` 5 of 5.
`mcuflash.py` now drives BOOT0 before every reset, and `resync`, which the
boot unit runs, drives it low first. After a reboot, the boot unit logged
`resync: line 47 (BOOT0) driven low`, line 47 read back as an output, and
`ready` passed again with the own image back after the reset. See
[`notes/mcu/flash.md`](notes/mcu/flash.md), "BOOT0".

## 2026-12-18, Phase 8: the reference kernels on each compute engine

**Board:** Ventuno Q, kernel `6.8.0-1093-qcom`, after the board changes in
the next entry, with the login manager stopped. **Tool:**
`tools/enginebench.py --cpus 0,2,4 --repeat 3 --hold 10`, which builds every
program from this repository, copies it to the board and runs it as the login
user, without root. The report, with the compilers, flags, package versions
and a hash of every file it ran, is kept with the board's backups.

Every output of every kernel on every engine was compared with `dspref` on
the central processing unit (CPU) before anything was timed, and **all 36
comparisons were bit-exact**: the finite impulse response (FIR) filter,
decimate-by-16, the 4096-point fast Fourier transform (FFT) and 24-bit to
float, on the compute digital signal processor (DSP) as scalar code and with
the Hexagon vector extensions (HVX), and on the graphics processing unit
(GPU) through OpenCL, three runs each. Why exact equality is possible is in
[`notes/bench/hvx.md`](notes/bench/hvx.md), "Why the outputs can match
exactly".

**Throughput,** million samples per second. CPU rows are one run each; DSP
and GPU cells give the lowest and highest of three runs.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 19.6 | 299 | 41.1 | 925 |
| CPU core 2 | 21.9 | 333 | 45.9 | 1021 |
| CPU core 4 | 3.31 | 53.8 | 7.34 | 130 |
| DSP, scalar | 4.68–5.26 | 79.5–85.0 | 5.86–6.01 | 242–371 |
| DSP, HVX | 103–111 | 190–273 | 9.02–11.5 | 594–1477 |
| GPU, OpenCL | 4.30–7.62 | 4.60–8.95 | 0.37–0.64 | 8.53–9.94 |

**Latency,** the median time in microseconds for one 4096-sample block, from
the calling program on Linux: a function call on the CPU, one FastRPC call on
the DSP, and copy in, run and copy out on the GPU.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 209 | 13.7 | 99.7 | 4.43 |
| CPU core 2 | 187 | 12.3 | 89.2 | 4.01 |
| CPU core 4 | 1236 | 76.2 | 558 | 31.5 |
| DSP, scalar | 961–1684 | 209–221 | 857–865 | 145–651 |
| DSP, HVX | 221–697 | 173–692 | 542–1420 | 143–692 |
| GPU, OpenCL | 2989–3130 | 1295–3112 | 6910–16300 | 1432–2856 |

**DSP cycles per block,** from the DSP's own counter, which varied by under
0.2% across the three runs: scalar 1,162,653 / 71,215 / 1,016,014 / 15,525,
HVX 42,225 / 21,536 / 524,220 / 2,863, in the column order above. So HVX does
the FIR filter in 27.5 times fewer cycles, decimation in 3.3, the FFT in 1.9
and the conversion in 5.4. The wall times move between runs while the cycle
counts do not, so the variation is on the Linux side of the call.

**Power,** the rise in the board's input power over idle, in watts, while the
kernel ran back to back for 10 s. Idle was 8.82 to 8.96 W.

| Engine | FIR | Decimate-by-16 | FFT | 24-bit to float |
|---|---|---|---|---|
| CPU core 0 | 1.21 | 1.19 | 1.91 | 1.29 |
| CPU core 2 | 1.63 | 1.70 | 2.07 | 2.02 |
| CPU core 4 | 0.38 | 0.37 | 0.42 | 0.38 |
| DSP, scalar | 0.63–0.92 | 0.61–0.68 | 0.63–1.40 | 0.37–0.61 |
| DSP, HVX | 1.13–2.60 | 0.92–1.15 | 0.61–0.67 | 0.56–2.15 |
| GPU, OpenCL | 1.43–1.93 | 1.08–1.13 | 1.36–1.85 | 1.02–1.12 |

The DSP and GPU figures include the CPU core that keeps issuing the calls.
What the reading covers is in [`notes/bench/power.md`](notes/bench/power.md).

**Closed parts each engine needed:**

| Engine | Closed parts |
|---|---|
| CPU | none |
| DSP, scalar and HVX | the DSP firmware `qcom/qcs8300/cdsp0.mbn`, and the DSP-side process image `fastrpc_shell_unsigned_3` in `/usr/lib/dsp/cdsp`, both as in Phase 1. The module itself was built with upstream clang and is unsigned |
| GPU | the Adreno microcode `qcom/a650_sqe.fw` and `qcom/a623_gmu.bin`, from Ubuntu's `linux-firmware`; `qcom/qcs8300/a623_zap.mbn` is present too, and whether it was loaded was not checked. The driver, Mesa 25.2.8 with Rusticl, is open |
| Hexagon matrix extensions (HMX) | not measured: no open toolchain targets it; see below |

**What it shows:**

- **HVX is the fastest engine for the FIR filter,** 103–111 million samples
  per second against 21.9 on the fastest CPU core, and for 24-bit to float
  when its calls run at their faster level. For the FFT, the fastest CPU core
  beats it: only the seven widest FFT stages are vectorized.
- **At 4096 samples, a GPU launch costs more than the work.** 24-bit to float
  took 258–321 us of GPU time per block, by the GPU's own timestamps, for work
  the fastest CPU core does in 4 us. Most of each launch's cost is on the CPU,
  in the OpenCL driver, so this block size measures that cost, not the GPU's
  arithmetic.
- **The DSP's call cost sets its latency.** One FastRPC call took 143 us at
  best, more than the HVX FIR filter's own 42,225 cycles, which is about 30 us
  at the measured clock.

**Not shown:** HMX, because nothing open targets it:
upstream clang 21 has no HMX target feature, and llama.cpp's Hexagon backend
builds its DSP code only with Qualcomm's Hexagon software development kit
(SDK). The GPU at block sizes large enough to hide the launch cost. Why the
DSP's call time moves between about 150 us and 690 us.

## 2026-12-18, board changes before Phase 8

**Board:** Ventuno Q. **Tools:** `apt-get`, `systemctl`, `journalctl` and the
board's device tree under `/proc/device-tree`, as root over Android Debug
Bridge (adb).

Connecting the board to Ethernet let it install updates, and from here on
every entry is on the updated board:

- **Updates.** The board's own unattended upgrades, then one
  `apt-get upgrade` for the rest, installed about 510 Ubuntu 24.04 updates
  from `noble`, `noble-updates` and `noble-security`, with no release
  upgrade. They brought kernel `6.8.0-1093-qcom` (from `1078`), and five
  Arduino packages: `arduino-router` 0.11.0, `arduino-app-cli` 0.15.0,
  `arduino-app-lab` 0.13.0, `arduino-cli` 1.6.0 and
  `arduino-ventunoq-config` 0.4.1. `linux-firmware-dragonwing` stayed held.
  `dpkg --audit` was clean after each step.
- **Rusticl.** `mesa-opencl-icd` and `clinfo` were installed, with Mesa
  25.2.8-0ubuntu0.24.04.5. The earlier Mesa 25.2.8-0ubuntu0.24.04.1 packages
  were saved on the board first, checked against the installed files'
  checksums, for a rollback.
- **The router came back.** The `arduino-router` upgrade enabled and started
  the four units Phase 3 had disabled. They were disabled again, as in
  [`QUICKSTART.md`](../QUICKSTART.md), and stayed down across a reboot. The
  microcontroller's (MCU's) own image, 0.5.5, was intact: 20 of 20 `whoami`
  replies parsed.
- **General-purpose input/output (GPIO) 69 is now a Sleep button.** On kernel
  1093, the device tree has a `gpio-keys` node, `sleep-button`, on GPIO 69
  with key code `0x8e` (Sleep) and `wakeup-source`. GPIO 69 is the MCU's ready
  line from Phase 5, so Linux now holds it, and requesting it fails with
  `EBUSY`. An MCU reset held the line long enough for `systemd-logind` to log
  "Suspend key pressed long" and suspend the board into deep sleep, from which
  nothing reachable woke it: it took a power cycle.
- **Sleep is now off.** `/etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf`
  sets `HandleSuspendKey`, `HandleSuspendKeyLongPress`, `HandleHibernateKey`
  and `HandleHibernateKeyLongPress` to `ignore`, and `sleep.target`,
  `suspend.target`, `hibernate.target`, `hybrid-sleep.target` and
  `suspend-then-hibernate.target` are masked. `systemd-logind` answers
  `CanSuspend` with `no`. Undo: delete the file, and `systemctl unmask` the
  five targets.
- **The login manager never starts without a monitor.** Arduino's drop-in
  `show_distribution_terms.conf` runs a terms screen before `gdm`. With no
  display it fails and retries every few seconds, and it used 5 min 25 s of
  CPU time in its first 19 minutes. It ran through the earlier phases too,
  and it ends when the terms are accepted on a screen. For Phase 8, `gdm` was
  stopped before measuring, which ends the loop until the next boot.
- **A bootloader burn waits on a flag.** `arduino-ventunoq-config` installs
  `arduino-burn-bootloader-ventunoq.service`, which writes Arduino's
  bootloader to the MCU through `arduino-cli burn-bootloader -P jlink` unless
  `/var/lib/arduino-ventunoq-config/bootloader_burned.flag` exists. The flag
  exists, and the unit was skipped on both boots since. Deleting the flag
  would replace this project's MCU image at the next boot.

## 2026-12-18, Phase 7: no Serial Peripheral Interface on PG9 to PG14

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`). **Tools:** the board's own pin controller tables, read as root
from `/sys/kernel/debug/pinctrl/f100000.pinctrl/pinmux-functions` and
`pinmux-pins`; STMicroelectronics' pin data for the board's package,
`stm32h5f5ljhxq-pinctrl.dtsi`; the schematic, V1.0. Nothing was written to
either processor.

Phase 7's condition is that both processors allow a Serial Peripheral
Interface (SPI) on these six lines. The microcontroller (MCU) side allows
part of one; the Qualcomm side allows none.

| MCU pin | Linux line | SPI on the STM32H5F5 | Functions on the QCS8275, besides general-purpose input/output (GPIO) |
|---|---|---|---|
| `PG9` | 69 | SPI1 master in, slave out (MISO) | `cam_mclk`, `ddr_pxi0` |
| `PG10` | 92 | SPI1 chip select | `qup1_se6`, a serial engine shared with GPIO 89, 90 and 91 |
| `PG11` | 42 | SPI1 clock | `qup1_se3`, a serial engine shared with GPIO 41 |
| `PG12` | 63 | SPI6 MISO | none |
| `PG13` | 95 | SPI6 clock | none |
| `PG14` | 96 | SPI6 master out, slave in (MOSI) | none |

The pairs are as measured in Phase 5. All six lines were unclaimed on Linux
at the time, neither muxed nor held as GPIO.

- **On the MCU,** SPI1 has no MOSI in this range, and SPI6 has no chip
  select. SPI6 on `PG12` to `PG14`, with a GPIO as its chip select, is the
  only complete SPI the six lines allow on that side.
- **On Linux,** an SPI needs its clock and data lines from one Qualcomm
  serial engine. Only two of the six lines belong to any serial engine, and
  each belongs to a different one. GPIO 63, 95 and 96, the lines SPI6
  would need, offer nothing but GPIO.
- **The engines' other pins do not reach the MCU.** In the schematic's text,
  GPIO 41 and 91 appear only on the module's pages (1 to 3). GPIO 89 and 90
  also run through a level translator to the 40-pin header (page 27). None
  of the four appears on the MCU's page (11).

So Linux cannot run a hardware SPI over these lines, and **Phase 7 is
closed as not possible on this board.** Driving SPI from Linux by toggling
GPIO was not attempted; the plan asks for an SPI the hardware provides. The
lines stay as Phase 5 uses them.

The record of the pin tables is `pinmux-functions.txt` in the phase's
folder of records, kept outside the repository.

## 2026-12-18, Phase 6: the converter through the acq seam

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.5.0 to 0.5.5, each
flashed by `mcuflash.py`, health-checked and kept with the Linux session
unbroken; `tools/acqstream.py` on the board as `arduino` through group
`plugdev`, or as root for `--idle-off`; the board's OpenOCD over Serial
Wire Debug (SWD) for register reads, as root, with the MCU running and never halted. 0.5.5 is on
the board: 80956 bytes, SHA-256 `8e1d0664…416e`, and a rebuild from the
committed tree is identical to it byte for byte. How it works:
[`docs/notes/mcu/acq_run.md`](notes/mcu/acq_run.md).

**The gate, on 0.5.5.** `acqstream.py run` and `sweep`. LOSSLESS means every
block the MCU numbered arrived, in order, with a measured interval within a
quarter of the expected one and values within the bounds of the predicted
triangle, and the MCU counted no drop, interval refusal, direct memory
access (DMA) or converter overrun, send failure or DMA error. Samples per second is what arrived,
over the run's wall-clock time.

| Linux idle states | Rate | Runs | Result |
|---|---|---|---|
| as shipped | 100 kHz | 1 of 60 s | LOSSLESS: 125005 blocks, 6.0 million samples |
| as shipped | 120 kHz | 3 of 30 s | LOSSLESS each: 75002, 75007 and 75018 blocks; queue peak 26 to 33 of 64 |
| as shipped | 140 kHz | 1 of 10 s | **loss starts:** 1425 of 29183 blocks dropped with the queue full; 129192 samples/s arrived |
| as shipped | 160 to 800 kHz | 1 of 10 s each | dropped, queue full; 138177, 147833, 165268, 282767 and 250530 samples/s arrived at 160, 180, 200, 400 and 800 kHz |
| deep idle held off | 100 to 140 kHz | 1 of 10 s each | LOSSLESS |
| deep idle held off | 160 kHz | 1 of 10 s, then 3 of 30 s | 20 of 33336 dropped in the first, in one burst that filled the queue; then LOSSLESS three times, 100000 to 100002 blocks each |
| deep idle held off | 180, 200 kHz | 1 of 10 s each | LOSSLESS |
| deep idle held off | 400 kHz | 1 of 10 s, then 3 of 30 s | LOSSLESS, then 42 of 250005 dropped in one of three; the queue peaked at 55 to 64 of 64 in all four |
| deep idle held off | 600, 800 kHz | 1 of 10 s each | dropped, queue full; 455084 and 397912 samples/s arrived |
| either | 1.2 MHz | 1 each | refused at start, status 3 |

Every run above reported 0 interval refusals, 0 DMA or converter overruns, 0
send failures, 0 blocks with values off the triangle, and a measured median
interval equal to the expected one to the microsecond. A0 read 1533 to 1536
with the digital-to-analog converter (DAC) held at 1536. Deep idle was held off by holding
`/dev/cpu_dma_latency` open at 0, as in the Phase 4 entry.

So, with Linux as shipped: **lossless at 120 kHz, and loss starts at
140 kHz**, where fewer samples arrive each second than are made and the
queue fills. With deep
idle held off, 160 kHz held for 90 s, but a single pause long enough to fill
the queue was seen once at 160 kHz and once at 400 kHz.

**How the image got there.** Each fault below was found from a counter, an
SWD register read or Zephyr's source, then fixed in the next image:

| Image | What was seen | Why |
|---|---|---|
| 0.5.0 | `acq` start returned status 5 | Over SWD, ADC1 was enabled and its data register held 1537 with the DAC at 1536, so the converter and the loopback worked. Zephyr's general-purpose direct memory access (GPDMA) driver refuses a burst length that is not a whole number of data items, and it counts burst length in bytes; 1 was given for 2-byte items. |
| 0.5.1 | 1 block in 3 s, refused on its interval | Over SWD during a run: GPDMA1 channel 7 idle (`CSR` 0x201: idle, half-transfer flag set and never serviced), linked-list register 0, block count 0, destination at the end of the buffer: one pass and stop. The driver builds its circular list and enables the half-transfer interrupt only when the block's `source_reload_en` is set; `cyclic` is read only on its hardware abstraction layer (HAL) path. A second run's loopback read 1987, not 1536: with the triangle on, the DAC adds a counter that only a timer trigger moves. |
| 0.5.2 | 625 of 625 blocks at 10 kHz, every interval 4800 µs, no overrun; every block failed the first values check | The check assumed neighbors differ by about a code. Captured at 1 and 10 kHz (688 blocks): values 1528 to 2569, slope ±1.0 code per sample in 97% of blocks and a turn in the rest, and every eighth code about 20 low, the same at both rates. The check now fits the triangle once and predicts each block by its number: nine in ten samples within 20 codes, all within 33; every captured block passes, and every one fails when numbered one off. |
| 0.5.2 | 5 of 1042 blocks lost at 10 kHz; about 800 blocks/s arrived at any higher rate | All losses were overwrites of the depth-one slot, which loses a block whenever the reader pauses for more than one block (4.8 ms here). The reader spent 46 µs a block on the board, so it was not the limit. `usblink.py stream` on the same image: 251-byte frames at 3660 a second, 1011-byte frames at 1.28 megabytes (MB) per second. |
| 0.5.3 | 64-block queue, up to 4096 bytes per transfer: 10 kHz LOSSLESS; 7, 62 and 194 dropped at 50, 100 and 200 kHz; at 400 kHz the stop request got no reply and the MCU answered nothing | The sender looped until the queue was empty, which never happens when blocks come faster than USB takes them, so the main loop never read the stop. `mcuflash.py resync` reset it. |
| 0.5.4 | One transfer per main-loop pass, and a reader fit of 6.7 ms on the board where it had tried all 2046 phases: 10, 50 and 100 kHz LOSSLESS; stop answered up to 1.2 MHz | At 1.2 MHz, 2 DMA overruns and every received block off the triangle, median interval 42 µs against 40; why the values broke was not traced. At 2.4 MHz the stop was never answered and the next request timed out on Linux: a callback every 20 µs left the main thread no time. Reset again by `resync`. |
| 0.5.5 | The rate capped at 800 kHz, the fastest with neither fault | the gate, above |

Both 0.5.4 changes landed in one image, so which of them ended the 50 kHz
drops is not known.

**The gates were seen to fire:** the values check failed every block on
0.5.2 against the real signal, before it was understood. In the reader's
selftest, each planted fault failed by name and the file was restored byte
for byte: a values check that always passes (5 checks failed), the fit
without its smallest-offset rule (1 failed), and a first block that no
longer counts the numbers before it as lost (1 failed). The phase-fit case
caught that ambiguity in the fit before it reached the board.

**Not shown:** why every eighth code reads low; why the values broke at
1.2 MHz; whether a reader in C, or the analog switch on `PI8` the board's
Arduino core names for the voltage reference, VREF+, changes any of this.

## 2026-12-18, Phase 5: the handshake lines

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.4.0 and 0.4.1;
`tools/handshake.py` on the board as `arduino` through groups `gpiod` and
`plugdev`; the board's OpenOCD over SWD for the wiring tests, as root, with
the MCU running and never halted. How it works:
[`docs/notes/mcu/handshake.md`](notes/mcu/handshake.md).

**Which MCU pin reaches which Linux GPIO.** Every Linux line made an input
first: line 95 had been left an output by the stock router unit. Then over
SWD each of `PG9` to `PG14` was driven high and low while Linux read all six
lines, and Linux drove each line while SWD read the port's input register.
Both directions, the same pairing, and every other line stayed low:

| MCU drives high | Linux reads 42 63 69 92 95 96 | Linux drives high | MCU reads PG9..PG14 |
|---|---|---|---|
| `PG9` | 0 0 1 0 0 0 | 69 | 1 0 0 0 0 0 |
| `PG10` | 0 0 0 1 0 0 | 92 | 0 1 0 0 0 0 |
| `PG11` | 1 0 0 0 0 0 | 42 | 0 0 1 0 0 0 |
| `PG12` | 0 1 0 0 0 0 | 63 | 0 0 0 1 0 0 |
| `PG13` | 0 0 0 0 1 0 | 95 | 0 0 0 0 1 0 |
| `PG14` | 0 0 0 0 0 1 | 96 | 0 0 0 0 0 1 |

With the MCU's own pull-up, `PG9` to `PG11` still read low on both sides and
`PG12` to `PG14` read high; driven, all six followed. The port was put back
to its reset state afterward and read back as `0xffffffff`. The first run's
MCU-side readings were wrong, through the test script's own fault: it read
OpenOCD's register words, printed without `0x`, as octal. The second run
fixed that; the table is from it, and from the first run's Linux side.

**Only 69 and 92 interrupt Linux.** Image 0.4.0 put ready on `PG12` (63) and
attention on `PG14` (96). Linux read both lines' levels change, but blocks
were never taken: line 96's row in `/proc/interrupts`,
`msmgpio 96 Edge cov-handshake`, stayed at 0 while the MCU counted one
attention raise, and line 63 showed no edge across an MCU reset. Toggling
`PG14` over SWD three times gave Linux level changes and 0 interrupts. Then
edge requests on 42, 63, 69, 92 and 96, and each `PG` pin pulsed over SWD:

| Line | Interrupts for one pulse |
|---|---|
| 42 | 0 |
| 63 | 0 |
| 69 | 2 |
| 92 | 2 |
| 96 | 0 |

Interrupts on this pin controller do work: other `msmgpio` rows had counted
(lines 3 and 16). Why three lines do not was not found. Image 0.4.1 moved
ready to `PG9` (69) and attention to `PG10` (92); wake stays on 95 to `PG13`,
an MCU input, which counted its edges on both images.

**Flashes:** 0.4.0 (75716 bytes, SHA-256 `0ad108f8…3ca3`) and 0.4.1 (75716
bytes, `497d02ec…88de`), each through the signed path, read back matching,
health-checked and kept, the Linux session unbroken. 0.4.1 is on the board.

**The gate on 0.4.1, `handshake.py`:**

| Run | Result |
|---|---|
| `idle --sec 60`, listening, nothing pending | 0 attention events, 0 interrupts on line 92, MCU main loop woke once (for the closing `hsstat` request), the tool used 0.0 ms of processor time and was switched in once |
| `blocks --count 1000 --interval-ms 20 --size 64`, twice | 1000 received, 0 lost, late or damaged; **1000 rising edges, 1000 interrupts, 1000 MCU raises**, 1000 `take` calls; edge to blocks in hand 584 and 583 µs median, 2662 and 3730 µs p99 |
| `blocks --count 200 --interval-ms 5 --size 1011` | 200 received intact; 200 edges, 200 interrupts, 200 raises; 1798 µs median |
| `burst --count 20 --size 64`, queued at once | 1 edge, 1 raise, one `take`, all 20 received |
| `burst --count 40 --size 64`, three times | the queue holds 32: 32 received intact, 8 dropped after them, 1 edge, 1 raise |
| `wakegate` | 5 blocks queued with wake low: 0 edges in 1 s; wake raised: exactly 1 edge, all 5 received; MCU counted 1 wake rise and 1 fall |
| `ready` | an MCU reset gave 1 falling edge and 1 rising edge 0.52 s later, no others |

The first run of `burst --count 40` reported `FAIL`: its check wanted the gap
count to equal the drops, and drops after the last block kept leave no gap.
The check now asks what `usblink.py stream` asks; the same run then passed.

**The gates were seen to fire:** the `blocks` check failed on 0.4.0, on the
real fault above. An attention pulse planted over SWD 4 s into a 10 s
`idle` run failed it with 1 event and 1 interrupt. A wrong ioctl number
planted in `handshake.py` failed its selftest by name, and the file was
restored byte for byte.

**Not shown:** what limits 42, 63 and 96; an I2C bus between the two
processors, whose net name appears on the schematic.

## 2026-12-18, Phase 4: the USB bulk link and CAN

**Board:** Ventuno Q, the same session as the entries below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.3.0 to 0.3.3, built
as before with CANnectivity v1.5.0 added to `west.yml`;
`tools/mcuflash.py`, `tools/usblink.py`, `tools/canloop.py`,
`tools/pageproxy.py` and `board/udev/60-cov-mcu.rules` on the board.
`usblink.py` ran as `arduino` through group `plugdev` (`sg plugdev`), except
where deep idle was held off, which needs root; `canloop.py` ran as root,
since setting a CAN link's mode needs it. How it works:
[`docs/notes/mcu/usb_link.md`](notes/mcu/usb_link.md).

**Flashes:** four images through the signed path, each read back matching,
health-checked by `whoami` over the serial port and kept: 0.3.0 (the bulk
link and CAN), 0.3.1 (CAN and link counters on the status page; a fatal
error restarts the MCU and reports itself), 0.3.2 (CAN registered first),
0.3.3 (one transfer in flight). The Linux session was unbroken throughout.
0.3.3 is on the board: 72980 bytes, SHA-256 `39a0a24b…d500`.

**Enumeration:** high speed, `speed` 480, on every image. On 0.3.3:
interface 0 vendor class bound to `gs_usb`; 1 and 2 CDC-ACM bound to
`cdc_acm`; 3 vendor class, subclass 0xC0, protocol 0x01, endpoints 0x04 and
0x84, 512 bytes, no driver. The udev rule made the device node
`root:plugdev 0660`.

**CAN was not there on 0.3.0, and why.** `can0` to `can2` did not appear.
The kernel log:

```
gs_usb 3-1:1.3: Configuring for 3 interfaces
gs_usb 3-1:1.3: Couldn't get bit timing const for channel 0 (-EPIPE)
```

0.3.1's status page then read registration `0`, the transceiver and all
three controllers ready, each at 48000000 Hz, so the devices were not the
cause. The bit-timing request for channels 0 to 2 sent from user space
through usbfs, addressed to interface 3, was answered, 40 bytes each:
feature `0x00002503`, clock 48000000, phase segment 1 2 to 256, phase
segment 2 2 to 128, jump width up to 128, prescaler 1 to 512. Addressed to
interface 2 or 0, it was refused. 0.3.2 registers CAN first, as interface
0, and `can0` to `can2` appeared.

**CAN loopback, `sudo python3 canloop.py --count 200`,** each channel in
the controller's internal loopback at 500 kbit/s with a 2 Mbit/s data
phase, 100 classic and 100 FD frames per channel, both identifier kinds,
every FD length:

| Channel | Sent | Missing | Damaged | Extra |
|---|---|---|---|---|
| `can0` | 200 | 0 | 0 | 0 |
| `can1` | 200 | 0 | 0 | 0 |
| `can2` | 200 | 0 | 0 | 0 |

Run eight times in all on 0.3.2 and 0.3.3, with the same result each
time. This stops at the controllers' pins; see `vq-can-transceiver` in
`tools/linkgaps.py`.

**Every frame length, `usblink.py lengths`, 0.3.3:** `echo` with every
argument length 0 to 1014, so every request frame length from 8 to 1024
bytes and every reply frame length from 9 to 1024 that the format can
produce crossed the link, including 512 and 1024, which take a zero-length
packet. 1014 answered intact, 0 errors; the one argument length whose
reply cannot fit a frame, 1014, was refused with status 4 as specified.

**Latency, `usblink.py latency --iters 1000`, 0.3.3,** Phase 1's method:
round trip timed on Linux, once stock and once with `/dev/cpu_dma_latency`
held at 0. Times in microseconds; every echo came back intact:

| Size | min | median | p99 | calls/s | median, deep idle off | p99, deep idle off | Phase 1 Bridge median, stock / deep idle off |
|---|---|---|---|---|---|---|---|
| 1 B | 103.1 | 156.0 | 2284.3 | 1651 | 131.8 | 166.9 | 2757.6 / 1515.2 |
| 16 B | 104.8 | 140.5 | 1647.4 | 4586 | 159.6 | 196.6 | 3188.8 / 1736.4 |
| 64 B | 117.9 | 505.2 | 3859.9 | 1159 | 165.5 | 188.9 | 3258.6 / 2047.1 |
| 128 B | 321.2 | 2733.4 | 5170.1 | 364 | 171.2 | 229.2 | 3609.9 / 2536.9 |
| 192 B | 220.7 | 598.6 | 3587.5 | 1029 | 248.9 | 253.6 | 4782.6 / 3028.2 |
| 224 B | 345.8 | 2879.4 | 5162.7 | 351 | 248.7 | 275.2 | 4479.7 / 3376.2 |
| 512 B | 311.9 | 861.4 | 3210.2 | 990 | 373.6 | 414.8 | Bridge refuses above 232 |
| 1000 B | 494.7 | 1820.9 | 2499.8 | 554 | 498.9 | 796.2 | Bridge refuses above 232 |

Stock medians vary from run to run: an earlier stock run on 0.3.2 gave
132.6, 157.7, 163.0, 203.3, 248.5, 248.5, 914.9 and 1817.8 for the same
sizes. With deep idle held off they repeat to within a few microseconds,
and sit near multiples of 125 µs, the USB high-speed microframe: about 160
up to 128 bytes, 249 at 192 and 224, 374 at 512, 499 at 1000. That pattern
is observed; its cause was not traced.

**The first latency run measured Python, not USB.** Before the change,
latency grew about 3.3 µs a byte with deep idle held off (1000 bytes:
3438.9 µs median). `tools/linkframe.py` computed the frame check one bit at
a time in Python and parsed one byte per call. It now uses
`binascii.crc_hqx`, the same check computed in C, and parses a whole
transfer at once; `tools/test_linkframe.py` compares the two checks and
whole against byte-at-a-time parsing, and each was seen to fail with a
planted defect.

**Streams, 20000 chunks each, `usblink.py stream` and `sink`, 0.3.3.**
Megabytes (MB) per second of chunk data, timed on Linux:

| Direction | Chunk data | Stock | Deep idle off | Lost, late or damaged |
|---|---|---|---|---|
| MCU to Linux | 1011 B | 0.719 | 3.332 | 0 |
| MCU to Linux | 507 B | 0.386 | 2.839 | 0 |
| MCU to Linux | 64 B | 0.103 | 0.548 | 0 |
| Linux to MCU | 1011 B | 1.281 | 2.935 | 0 |
| Linux to MCU | 507 B | 0.701 | 2.712 | 0 |
| Linux to MCU | 64 B | 0.822 | 1.033 | 0 |

Phase 1's best was 0.94 MB/s, Bridge notifications from the MCU at 224
bytes; a burst of notifications from Linux stopped the MCU's Bridge. Here
the MCU counted all 20000 chunks from Linux at each size with 0 frame check
errors. `--no-wait`, where the MCU drops a chunk it has no room for: 2054
sent, 17946 dropped and numbered, 2054 received, 17934 gaps, 0 late; the
12 drops after the last chunk received leave no gap. The host reads one
transfer per system call in Python, which may be what bounds these rates;
that was not tested.

**Streams stopped on 0.3.0 to 0.3.2, with eight transfers in flight.** The
first 20000-chunk stream of 1011 bytes got no chunk and no reply. Read over
SWD with the MCU halted and resumed (`halt`, `mdw`, `resume`, each wrapped
in `capture`, since OpenOCD prints nothing from a script otherwise):

| Read | Value | Meaning |
|---|---|---|
| verb requests | 33018 | the stream request arrived |
| IN transfers completed | 33017 | every reply before it went out; none of its chunks did |
| `in_slots` | count 0 of 8, main thread waiting on it | eight chunks queued, none completed |
| sends that found no slot | 762 | the stream waiting one second per chunk |
| receive buffers queued | 0 | so every later write timed out |

It happened in two of eleven streams of 1011-byte chunks, which make
1024-byte frames and so take a zero-length packet, and in none of the
smaller ones. The mechanism read in Zephyr's driver is in
[`docs/notes/mcu/usb_link.md`](notes/mcu/usb_link.md), "One transfer in
flight". 0.3.3 keeps one transfer in flight and ends a waiting stream at its
first send that times out; then five rounds of `canloop.py` followed by a
20000-chunk stream of 1011 bytes passed, 100000 chunks, none lost, late or
damaged.

**Linux drivers.** With the dynamic ID, `gs_usb` probed the link interface
too and logged `Couldn't send data format (err=-32)` and
`probe of 3-1:1.3 failed with error -32`; the interface stayed free and
`usblink.py` claimed it.

**Corrections to this session's own notes.** An earlier OpenOCD attach was
first read as having reset the MCU; it had not, since the uptime it was
judged by counted from the flash. Its reads printed nothing because they
were not wrapped in `capture`. And `mcuflash.py resync` run under `sudo`
reads root's state directory, finds no image recorded and does nothing;
run as `arduino`, as the service does, it reset the stuck MCU once and it
answered.

**The status page on 0.3.3 after the gate:** frames refused for their check
field 0 on both transports; transfers in 221552, out 239094; failed sends
0; replies dropped 0; buffer pool empty 0; receive queue full 0. The 17946
sends that found no free slot are the `--no-wait` run's drops.

**Not shown:** a frame on a real CAN bus; which controller the schematic
routes to the transceiver; throughput with a host reader in C.

## 2026-12-18, the page verb: the MCU's page, served over HTTP

**Board:** Ventuno Q, the same session as the entry below (`boot_id`
`5e92d936…`; no Linux restart). **Tools:** `mcu/` at 0.2.0, built as
before; `tools/mcuflash.py`, `tools/mcuwhoami.py` and `tools/pageproxy.py`
on the board, run as `arduino`; for the refusals, a script asking the
device directly through `mcuwhoami.Port`. How it works:
[`docs/notes/mcu/page.md`](notes/mcu/page.md) and
[`docs/notes/shared/linkpage.md`](notes/shared/linkpage.md).

**Flash:** image 0.2.0, 57484 bytes, SHA-256 `804bd04a…377c`, over the
0.1.0 image. Rollback 65536 bytes from 0x08000000; read back matches;
`whoami` answered with the token after 0.6 s; KEPT, exit 0.

**Gate, on 0.2.0:** `mcuwhoami.py --count 20`, 20 of 20 parsed cleanly
with token `ventunoq-mcu-whoami`, reporting `fw 0.2.0`.

**Pages:** `pageproxy.py --count 20`, twice. Each fetch was required to be
a whole page, fully rendered, with a later uptime than the one before.

| Run | Result | Page | Time per fetch |
|---|---|---|---|
| 1 | 20 of 20; renders 1 to 20; 0 stale restarts | 1576 to 1577 bytes, 2 chunks | 5.5 to 9.9 ms for fetches 1 to 10, 16.6 to 29.5 ms for 11 to 20 |
| 2 | 20 of 20; renders 24 to 43; 0 stale restarts | 1577 to 1579 bytes | 6.2 to 9.3 ms for fetches 1 to 4, 18.0 to 30.0 ms for 5 to 20 |

The time is measured on Linux around one whole fetch, both chunks and the
50 ms pause between fetches excluded. **Not explained:** the step from
about 9 ms to about 29 ms. In run 1 it came with the page growing by one
byte; in run 2 it came between two fetches of the same size, so the size
is not the cause.

**Refusals,** asked of the device directly:

| Request | Answer |
|---|---|
| render 0, `index` | status 0: render 21, total 1577, offset 0, 1000 bytes |
| chunk at 1000 of render 21 | status 0: 577 bytes |
| render 0 again | status 0: render 22 |
| chunk at 1000 naming render 21 | status 5, "stale render; ask again with render 0" |
| chunk at 1000 naming render 22 | status 0: 577 bytes |
| offset 1578 | status 3, "offset past the end" |
| offset 1577, the total | status 0: no bytes |
| render 0 with offset 5 | status 3, "render 0 needs offset 0" |
| page `absent` | status 3, "no such page" |
| page `../x` | status 3, "bad page name" |
| verb 0x7E | status 1, "no such verb on this build" |

**HTTP,** `pageproxy.py` on 127.0.0.1:8080, asked with curl on the board:

| Request | Answer |
|---|---|
| `GET /` | 200, 1579 bytes, `text/html; charset=utf-8`, 11.9 ms |
| `GET /index` | 200, 1579 bytes, 7.3 ms |
| `GET /index?x=1` | 200, 1579 bytes |
| `GET /absent` | 404, "no such page: absent" |
| `GET /a/b` | 404, without asking the device |
| `HEAD /` | 200, `Cache-Control: no-store`, `X-Render: 47` |
| 10 `GET /` at once | all 200 |

The rendered page showed `fw` 0.2.0, the board and link text `whoami`
reports, uptime, 240 MHz, restart "reset pin", and the counters: 74
requests, 1 unknown verb, 74 frames, 0 check-field errors, 0 abandoned
frames, 22 renders, 1 stale request. No variable rendered as `(none)`.

**Not shown:** the server reached from another machine (`--bind`); the
image across a Linux reboot.

## 2026-12-18, the MCU's own image: whoami over USB

**Board:** Ventuno Q, the same session as the entry below (`boot_id`
`5e92d936…` throughout; no Linux restart). **Tools:** `mcu/` built with
west against the pinned workspace and Zephyr SDK 1.0.1 on the bench PC;
`tools/mcuimg.py sign --target app`; on the board, `tools/mcuflash.py`,
`tools/mcuwhoami.py`, `tools/linkframe.py` and the specification's
reference parser, run as `arduino`. How the image works is in
[`docs/notes/mcu/whoami.md`](notes/mcu/whoami.md); how it is flashed, in
[`docs/notes/mcu/flash.md`](notes/mcu/flash.md), "Own images".

**Images**, each `build/zephyr/zephyr.bin` in a signed `.covimg` for
`ventunoq-mcu-app` at 0x08000000:

| Image | Bytes | SHA-256 | Health |
|---|---|---|---|
| whoami 0.1.0, first build | 53332 | `89c6d1fe…5fb8` | `whoami:ventunoq-mcu-whoami` |
| whoami 0.1.0, first build with debug kept alive in sleep | 53332 | `ca9a48ac…5888` | the same |
| whoami 0.1.0, fixed | 53336 | `f5e0197a…d365` | the same |
| the fixed image, forced bad | 53336 | `f5e0197a…d365` | `whoami:not-this-token` |
| the fixed image past its vector table XORed with 0x5A, forced bad | 53336 | `e06deeb0…154c` | `whoami:ventunoq-mcu-whoami` |

**Line 95 of GPIO chip 2,** which the router unit drives high after
starting and low after stopping. With the four router units stopped, a
script polled `lsusb` every 0.5 s:

| Line 95 | Seen |
|---|---|
| left low after the router's stop (which also pulses the reset line) | no MCU USB device for 45 s |
| set high by hand, router still stopped | 1209:ca01 appeared 10.9 s later |
| set low again | 1209:ca01 still present 20 s later |

**The router must be held down by four units.** `systemctl stop
arduino-router` alone was cancelled: the unit is `Restart=always`,
`arduino-app-cli` wants it, and `arduino-router-serial.path` restarts the
serial proxy, which requires it. A runtime mask had no effect, because all
four unit files are in `/etc/systemd/system`. Stopping all four held.

**Refusal:** with the router running, `mcuflash.py flash` of the whoami
image exited 2, `router-running`, nothing written.

**First flash, and two faults found.** With the router units disabled:

1. The first build was written and read back (`9436b12c…`, the image
   padded to the 303104-byte rollback, matches). It enumerated as
   1209:0001, but no whoami reply came in 20 s.
2. The automatic revert then failed: OpenOCD reported `timeout waiting for
   algorithm` writing at 0x08000000. Its connect sequence was `reset` then
   `halt`, so the own image ran first and turned on the memory protection unit (MPU), and
   OpenOCD's flash routine runs from static random-access memory (SRAM). With `reset halt` instead,
   `mcuflash.py revert` wrote Arduino's bootloader back and read it back
   matching (`bf7fd478…`, equal to the first 303104 bytes of the
   2026-12-17 flash backup).
3. The debug build was flashed through the flasher, which again reverted
   by itself after 10 s with no reply. On a further flash, Linux attached
   over SWD without a reset 25 s into the health window and read:

   | Read | Value | Meaning |
   |---|---|---|
   | program counter | 0x0800ac78 | `arch_system_halt`, from `k_sys_fatal_error_handler` |
   | `r0` | 0x19 | Zephyr's `K_ERR_ARM_BUS_PRECISE_DATA_BUS` |
   | verb counters | requests 1, replies 1 | the request arrived and a reply was built |
   | transmit ring | 339 bytes written, 0 read | the reply never left |
   | exception frame | `r0` 0, stacked PC in `memcpy`, called from `ring_buf_get`, called from `mcu/src/main.c` line 149 | a copy to address 0 |

   Line 149 was `ring_buf_get(&tx_ring, NULL, sent)`. In this Zephyr that
   discards only with `CONFIG_RING_BUFFER`, which the build had dropped as
   deprecated. The fix passes the buffer that already holds those bytes.

**The gate,** fixed image, uptime in seconds:

| Step | Result | Uptime start to end |
|---|---|---|
| flash whoami 0.1.0 | rollback Arduino's bootloader, 303104 bytes; read back matches; whoami answered with the token after 0.6 s; KEPT, exit 0 | 3893.4 to 3930.3 |
| `mcuwhoami.py --count 20` | **20 of 20 parsed cleanly** by the reference parser with token `ventunoq-mcu-whoami`, 1.4 to 2.5 ms each | |
| flash, wrong token | rollback the whoami image, 57344 bytes; read back matches; 20 s of replies naming the wrong token; reverted, rollback read back matching and answering after 0.6 s; REVERTED, exit 1 | 3930.6 to 3965.6 |
| flash, scrambled | no USB device for 20 s; reverted the same way; REVERTED, exit 1 | 3965.8 to 4000.5 |
| `mcuwhoami.py --count 20` | 20 of 20 | |
| `mcuflash.py resync` | answered at once; 0 resets | |

The times are measured on Linux around a Python call, port I/O included.
The first report, as the board returned it:

```
schema     1.0005
speaks     1
appid      ventunoq-mcu-whoami fw 0.1.0
project    cloudless-open-ventuno
board      Arduino Ventuno Q, STM32H5F5 microcontroller
built      Dec 18 2026 05:21:34
uptime     0d 00:00:01
attest     none
link       USB CDC-ACM 1209:0001 to the Linux processor
core clock 240 MHz
restart    reset pin
```

**Not shown:** the own image across a Linux reboot; the health of Arduino's
bootloader after a revert to it, which goes through the router and was
checked only by read-back; the `page` verb.

## 2026-12-18, signed MCU flash from Linux: keep, revert, resync, BOOT0

**Board:** Ventuno Q, MCU bootloader as shipped. **Tools:**
`tools/mcuflash.py` with `tools/mcuimg.py`, `tools/bridgebench.py` and
`keys/mcu-sketch-p256.pub.pem`, copied to the board and run there as
`arduino`; images signed on the bench PC with this project's key. How it
works is in [`docs/notes/mcu/flash.md`](notes/mcu/flash.md).

**Images**, each the `.elf-zsk.bin` the core builds, in a signed
`.covimg`:

| Image | Bytes | SHA-256 | Health method |
|---|---|---|---|
| `bench/bridge_echo` | 86436 | `8a61dd52…a525` | `cov_bench_echo` |
| factory sketch, from the 2026-12-17 backup, forced bad | 86856 | `eecd5a71…ad07` | `cov_bench_echo`, which it does not provide |
| echo sketch header with a scrambled body, forced bad | 86436 | `65dc69cf…b17c` | `cov_bench_echo` |
| factory sketch, stock restore | 86856 | `eecd5a71…ad07` | none |

**Refusals,** `mcuflash.py flash`, every one exit 2 with nothing written:

| Given | Refused as |
|---|---|
| the echo image with one bit flipped | `bad-signature` |
| the echo image signed with a throwaway key | `bad-signature` |
| a good image, with the UNO Q's bootloader named as the one to require | `bootloader-differs`, after reading the chip |

**Flashes,** in this order (uptime in seconds, from `/proc/uptime`; the
`boot_id` was the same at the start and end of every run):

| Image | Rollback saved | Read back | Health | Result | Uptime start to end |
|---|---|---|---|---|---|
| echo | factory sketch, `eecd5a71…` | matches | echoed after 1.0 s | KEPT, exit 0, 13.7 s | 25962.0 to 25975.5 |
| factory, forced bad | echo | matches | `method cov_bench_echo not available` for 20 s | REVERTED, exit 1; echo read back, echoed after 1.0 s | 25983.5 to 26024.5 |
| scrambled, forced bad | echo | matches | the same, 20 s | REVERTED, exit 1; echo read back, echoed after 1.0 s | 26024.8 to 26066.1 |
| factory, stock restore | echo | matches | none named; read-back is the gate | KEPT, exit 0 | 26195.4 to 26207.7 |

After the stock restore, `tools/mcuread.py` read the whole flash: the
bank's SHA-256 was `e57e9acf…7eda4b`, the same as the 2026-12-17 backup.

**Resync,** `mcuflash.py --health-timeout 5 resync`, with the echo
sketch on the chip:

| State | What it did |
|---|---|
| answering | echoed at once; no reset; exit 0 |
| silenced by 5 notifications of 224 bytes (the stall in the Bridge entry below) | no echo in 5 s; one reset; echoed after 1.0 s; exit 0 |
| `current.json` pointed at a method nothing provides | no echo, three resets, no echo after each; `STILL SILENT`, exit 1 |

**BOOT0,** `mcuflash.py boot0`: line 47 of GPIO chip 2 set, the reset
line pulsed, the USB device read with `lsusb` 3 s later:

| Line 47 | The MCU presented |
|---|---|
| 0 | `1209:ca01` Generic Arduino |
| 1 | `0483:df11` STMicroelectronics STM Device in DFU Mode |
| 0 | `1209:ca01` Generic Arduino |

So line 47 is the MCU's BOOT0: high, the part starts ST's bootloader
from system memory, which presents a USB device firmware upgrade (DFU)
device. Attaching over SWD without a reset did not read the program
counter in any of the three states.

**The resync unit across a reboot.** `board/systemd/cov-mcu-resync.service`
installed and enabled; the echo sketch flashed and kept; the MCU silenced
with the same 5-notification burst; then, after `sync`, a forced reboot
(`systemctl reboot --force --force`), which skips stopping services. That
matters: the stock router unit resets the MCU when it is stopped, so after
a clean reboot the MCU comes back answering whatever this unit does. A
forced reboot is the case of a crash or power cut. From that boot's
journal (seconds since boot):

| Time | Event |
|---|---|
| 19.5 | the unit starts, after `arduino-router` |
| 39.7 | check 0: `method cov_bench_echo not available` for 20 s; reset 1 of 3 |
| 40.6 | the router reopens `/dev/ttyACM0` |
| 40.8 | check 1: echoed after 1.0 s; in step after 1 reset |
| 40.9 | the unit exits, status 0 |

The `boot_id` changed across the reboot, as it must. The root file
system's journal was replayed at mount (`recovery complete`), with no
errors logged. The stock factory sketch was then written back the same way
and kept, and the unit left enabled: with no health method recorded for
the stock sketch, it does nothing at boot.

**Not shown:** writing over the bootloader, which no tool here does.

## 2026-12-18, stock Bridge calls to the MCU, both directions

**Board:** Ventuno Q, `arduino-router` 0.9.0, MCU bootloader as shipped.
**MCU side:** `bench/bridge_echo` in place of the factory sketch, built with
the board's own core and Bridge libraries (`Arduino_RouterBridge` 0.4.3)
and written to the sketch region only; image SHA-256 `8a61dd52…a525`. How,
and how the factory sketch was put back, is in
[`docs/notes/bench/bridge.md`](notes/bench/bridge.md).

**Commands,** run on the board:

```
python3 tools/bridgebench.py --method cov_bench_echo --sizes 1,16,64,128,192,224 --iters 1000 --notifies 0
python3 tools/bridgebench.py --mcu-calls --sizes 1,16,64,128,192,224 --iters 500 --notifies 0
python3 tools/bridgebench.py --method cov_bench_echo --sink cov_bench_sink --count cov_bench_count --sizes S --iters 1 --notifies N
python3 tools/bridgebench.py --mcu-calls --sizes S --iters 1 --notifies N
```

each call set once on the stock image and once with deep idle held off
(`/dev/cpu_dma_latency` held at 0, as in the latency entry below). A call
from Linux is timed by Linux; a call from the MCU is timed by the MCU's own
microsecond clock and read back afterwards.

**Linux calls the MCU** (times in microseconds; every echo came back
intact):

| Size | min | median | p99 | calls/s | median, deep idle off | calls/s, deep idle off |
|---|---|---|---|---|---|---|
| 1 B | 1093.3 | 2757.6 | 4334.5 | 355 | 1515.2 | 645 |
| 16 B | 1241.2 | 3188.8 | 4840.4 | 310 | 1736.4 | 577 |
| 64 B | 1661.8 | 3258.6 | 5021.5 | 293 | 2047.1 | 476 |
| 128 B | 2225.6 | 3609.9 | 5647.3 | 268 | 2536.9 | 384 |
| 192 B | 2687.9 | 4782.6 | 6431.8 | 217 | 3028.2 | 309 |
| 224 B | 2835.9 | 4479.7 | 6576.7 | 209 | 3376.2 | 279 |

**The MCU calls Linux** (500 calls per size, no errors):

| Size | min | median | p99 | median, deep idle off |
|---|---|---|---|---|
| 1 B | 1273 | 2400 | 4599 | 1297 |
| 16 B | 1198 | 2500 | 4694 | 1397 |
| 64 B | 1515 | 3493 | 4836 | 1788 |
| 128 B | 1891 | 3293 | 4435 | 2205 |
| 192 B | 3664 | 4789 | 5960 | 2613 |
| 224 B | 2773 | 4984 | 6263 | 2814 |

**The largest payload is 232 bytes.** A 232-byte echo was answered; at 234
bytes the router refused the call with `message size exceeds the limit`
and logged `Request exceeded buffer limit`. The Bridge library tells the
router its buffer size, 256 bytes, when it starts.

**MCU to Linux notifications:** 1000 in a burst, every one received:
16-byte payloads in 100.8 ms of sending on the MCU, 224-byte payloads in
237.7 ms, which is 0.94 megabytes (MB) per second of payload.

**Linux to MCU notifications stop the MCU's Bridge.** A burst of
notifications sent back to back, followed by a call, either arrived whole
or left the MCU answering nothing at all, calls included, until it was
reset. Restarting `arduino-router` resets it, and it answered again.

| Payload | largest burst that arrived whole | smallest burst that stopped it |
|---|---|---|
| 1 B | 100 | 300 |
| 16 B | 50 | 60 |
| 64 B | 10 | 15 |
| 128 B | 6 | 8 |
| 224 B | 3 | 5 |

The bytes in the burst do not predict it: 1776 bytes of 128-byte
notifications stopped it while 2100 bytes of 1-byte ones did not. The
cause was not established.

**Afterwards** the factory sketch was written back and the whole MCU flash
read again: the bank's SHA-256 was `e57e9acf…7eda4b`, the same as the
2026-12-17 backup.

**Not shown:** payloads above 232 bytes, which the stock router refuses;
sustained Linux-to-MCU notification throughput, which the stall above
prevents measuring.

## 2026-12-18, the compute DSP runs unsigned user code

**Board:** Ventuno Q, kernel 6.8.0-1078-qcom, `qcom-fastrpc1`
1.0.15+repack2. **Built on:** the PC, in Windows Subsystem for Linux (WSL):
the module with Ubuntu clang 21.1.8 for Hexagon v75, the probe with
aarch64-linux-gnu-gcc 11.4.0.

**Command:**

```
python tools/dspcheck.py --wsl Ubuntu-22.04 --hexagon-wsl Ubuntu
```

**Result:** run as `arduino` (uid 1000, in group `fastrpc`), no root.

```
libcovdsp_skel.so sha256 437ee0eb4cd78f3feef1c4fb238980f26c482a5921df72e9c053deeaec6e7adf

mode default
open rc=0x80000406
result REFUSED
log: Successfully opened /usr/lib/dsp/cdsp/fastrpc_shell_3, domain 3
log: Created user PD on domain 3, ... Unsigned:N, Signed:Y, ...
log: ... dynamic loading failed for file:///libcovdsp_skel.so?... (dlerror signature verify start failed for libcovdsp_skel.so)

mode unsigned
session_control unsigned rc=0x0
open rc=0x0
invoke rc=0x0 sum=0x616a5909 expect=0x616a5909 mix=0xdd0e4eab expect=0xdd0e4eab magic=0x434f5644 dsp_cycles=12604
close rc=0x0
result PASS
log: remote_session_control Unsigned PD enable 1 request for domain 3
log: Successfully opened /usr/lib/dsp/cdsp/fastrpc_shell_unsigned_3, domain 3
log: Created user PD on domain 3, ... Unsigned:Y, Signed:N, ...

answer YES: unsigned user code runs on the compute DSP
```

**What it shows:** the Phase 1 DSP answer is **yes**. A module built with
upstream clang, never signed, loads in an unsigned DSP process opened by the
login user and returns the right sum and checksum. The same module is
refused with a signature error when the unsigned request is left out, so
the check tells the two apart. The stock image ships the unsigned process
image (`fastrpc_shell_unsigned_3` in `/usr/lib/dsp/cdsp`), and the DSP
firmware is `qcom/qcs8300/cdsp0.mbn`. The reasoning, and the link layout the
DSP loader required, are in
[`docs/notes/bench/dsp.md`](notes/bench/dsp.md).

**Not shown:** Hexagon vector extensions (HVX), the matrix unit, or speed.
The call times printed (139 to 345 microseconds mean for a 16 KiB call
across three runs) vary too much to be a baseline.

## 2026-12-18, Bridge link survey and the call latency spread

**Board:** Ventuno Q. **Command:** read-only shell commands over adb
(`systemctl cat`, `/proc/<pid>/fd`, `stty -a`, `/sys/bus/usb/devices`,
`lsusb -v -t`, `dmesg`), then `tools/bridgebench.py` run on the board under
six conditions, 500 calls and 200 notifications per size.

**The link:**

- `arduino-router` opens `/dev/ttyACM0` (and its socket
  `/var/run/arduino-router.sock`). It is started by a generated drop-in with
  `--serial-port /dev/ttyACM0 --serial-baudrate 115200`, and the drop-in
  also drives general-purpose input/output (GPIO) chip 2: line 47 low
  before start, line 95 high after
  start, and on stop line 95 low then line 78 low and high again.
- `/dev/ttyACM0` is the MCU as a USB device on the board's own bus 3:
  `1209:ca01`, "Arduino Generic board", **480 Mbit/s (high speed)**, USB
  2.00, `bcdDevice` 4.04. Three interfaces: a vendor-class interface bound
  to `gs_usb` (Controller Area Network, CAN) with bulk endpoints 0x01, 0x02
  and 0x81; the USB communications device class, abstract control model
  (CDC-ACM) control interface with interrupt endpoint 0x82; and its data
  interface with bulk endpoints 0x03 and 0x83, 512 bytes each.
- The 115200 baud setting is carried to a CDC-ACM port, which has no baud
  rate on the wire; the link runs at the USB bulk rate.
- `arduino-router-serial` is `socat` between the USB gadget port
  `/dev/ttyGS0` (9600 baud) and Transmission Control Protocol (TCP) port
  7500 on the board.

**How the stock image flashes the MCU** (read, not run):

- `arduino-burn-bootloader-ventunoq.service` runs once, at first boot, until
  `/var/lib/arduino-ventunoq-config/bootloader_burned.flag` exists:
  `arduino-cli burn-bootloader -b arduino:zephyr:ventunoq -P jlink`.
- The board's Arduino core (`0.56.3-0.head.monza-1.0.1.62+fcf3e1ab`) uploads
  with `remoteocd`, which runs `/opt/openocd/bin/openocd` with
  `/opt/openocd/openocd_gpiod.cfg` (Serial Wire Debug, SWD, bit-banged on
  GPIO chip 2: clock 71, data 70, reset 78) and the variant's
  `flash_sketch.cfg`. That script rewrites the bootloader only when
  `flash verify_image` finds it different, writes the sketch at
  **0x8100000**, resets, and writes 0xCAFFEEEE to 0x40036400.
- `boards.txt` says `upload.address=0x80F0000`, but only the non-default
  upload tools (OpenOCD direct, dfu-util, bossac) read it. The default tool
  writes 0x8100000, which is where the read-back of 2026-12-17 found the
  sketch.
- The board carries no MCU compiler (`arm-zephyr-eabi` is not installed),
  so sketches are built elsewhere.

**The call latency spread**, 16-byte call median and 99th percentile in
microseconds, from the same run:

| Condition | 16 B median | 16 B p99 | 4 KiB median | 64 KiB median |
|---|---|---|---|---|
| A: stock | 1570.9 | 2558.1 | 2428.5 | 4347.0 |
| B: both processes on cores 2-3 | 937.0 | 1592.2 | 973.5 | 2453.9 |
| C: both on cores 4-7 | 2442.0 | 3565.5 | 2630.2 | 4726.1 |
| D: deep idle held off | 351.2 | 472.4 | 441.6 | 2469.9 |
| E: deep idle held off, cores 2-3 | 701.4 | 868.6 | 809.8 | 1621.9 |
| F: stock again | 910.9 | 2445.4 | 1533.2 | 3204.4 |

Deep idle was held off by holding `/dev/cpu_dma_latency` open with a value
of 0 for the length of runs D and E; it ends when the file closes, so
nothing outlived the script. The cores' idle states, from `cpuidle`: wait
for interrupt (WFI, 1 microsecond exit), then `cpu-sleep` states with exit
latencies of 1250 to 1763 microseconds.

**What it shows:** the spread between fastest and median calls on the stock
image is the cost of the cores waking from deep idle between messages of a
call. Holding deep idle off cuts the 16-byte median by a factor of 2.6 to 4.5
and the 99th percentile from about 2.5 ms to 0.47 ms. The stock numbers in
the 2026-12-17 entry are what the stock image does, and they are kept as the
baseline, with this as their explanation. Run E being slower than D was not
investigated.

The journal during these runs carried a graphical program on the board
restarting in a loop (`Error 71 (Protocol error) dispatching to Wayland
display`); its effect on these numbers, if any, was not measured.

## 2026-12-17, Bridge loopback on the stock router

**Board:** Ventuno Q, `arduino-router` 0.9.0. **Command,** run on the board
as `arduino`:

```
python3 tools/bridgebench.py --iters 1000 --notifies 1000
```

It registers its own methods with the router and calls them through it, so
every call crosses the router twice and never reaches the MCU. The provider
runs as a separate process.

**Result** (times in microseconds; notification throughput in megabytes,
MB, per second, payload only):

| Size | call min | call median | call p99 | calls/s | notify MB/s |
|---|---|---|---|---|---|
| 1 B | 706.9 | 1360.2 | 2562.1 | 666 | 0.013 |
| 16 B | 257.4 | 857.0 | 1610.0 | 1111 | 0.223 |
| 256 B | 785.3 | 1921.3 | 2860.2 | 557 | 4.285 |
| 1 KiB | 262.6 | 961.7 | 1630.3 | 1142 | 16.329 |
| 4 KiB | 485.9 | 2238.5 | 3151.7 | 471 | 31.583 |
| 16 KiB | 454.0 | 2062.7 | 3591.2 | 487 | 73.645 |
| 64 KiB | 977.9 | 4630.5 | 6477.1 | 226 | 126.685 |

All 1000 notifications arrived at every size.

**What it shows:** the router's own cost, Linux to Linux: about 0.9 to 4.6 ms
per call at the median and up to 127 MB/s of one-way notifications. Why
the median sits far above the minimum is in the 2026-12-18 entry.

**Not shown:** anything over the USB link to the MCU; that is the
2026-12-18 entry on Bridge calls to the MCU.

## 2026-12-17, CPU reference kernels on each core

**Board:** Ventuno Q, kernel 6.8.0-1078-qcom. **Built on:** the PC, WSL
Ubuntu 22.04, aarch64-linux-gnu-gcc 11.4.0, one static binary,
`-std=c11 -Wall -Wextra -Werror -static -O2`.

**Command:**

```
python tools/kernelbench.py --wsl Ubuntu-22.04 --out <report file>
```

**Cores**, as the run recorded them:

```
core 0-1 part=0xd4b (Cortex-A78C) max_khz=2112000 governor=schedutil
core 2-3 part=0xd4b (Cortex-A78C) max_khz=2361600 governor=ondemand
core 4-7 part=0xd05 (Cortex-A55)  max_khz=1958400 governor=schedutil
```

**Result:** the selftest passed on every core before timing. Median
throughput in millions of samples per second; the cores within each group
agreed to within 2%.

| Kernel | cores 0-1 | cores 2-3 | cores 4-7 |
|---|---|---|---|
| 64-tap finite impulse response (FIR) filter | 18.6 | 20.8 | 3.30 |
| decimate-by-16 (input samples) | 298 | 334 | 53.8 |
| 4096-point fast Fourier transform (FFT) | 41.3 | 46.2 | 7.38 |
| 24-bit to 32-bit float | 925 | 1030 | 130 |

**What it shows:** the CPU numbers every Phase 8 engine is compared against,
for this compiler and these flags, with the stock governors. The kernels
are written for correctness, not speed
([`docs/notes/shared/dspref.md`](notes/shared/dspref.md)), so these are a
floor for the CPU, not its best.

**Not shown:** any other board; the project covers the Ventuno Q only.

## 2026-12-17, MCU flash read back over SWD

**Board:** Ventuno Q. **Command:**

```
python tools/mcuread.py --out <backup folder>/mcu
```

It runs the board's own `/opt/openocd/bin/openocd` with the board's own
`/opt/openocd/openocd_gpiod.cfg` as `arduino`, halts the MCU, reads every
flash bank with `flash read_bank`, and resets it. Nothing was written to the
MCU. Run twice, with identical results.

**Result:**

```
device idcode = 0x1001647a (STM32HE5/H5F5X - Rev Z : 0x1001)
TZEN = 0xC3 : TrustZone disabled by option bytes
Product State = 0xED : 'Open'
flash size = 4096kbytes
bank0.bin  e57e9acf245cb26edd94f4d443439f51425836c422569e1a4cd38f908c7eda4b
```

OpenOCD lists two banks, at 0x08000000 and at the secure alias
0x0C000000; both read back the same 4 MiB, with the same hash.

- 0x08000000 to 0x0804A000 holds the bootloader. It matches the core's
  shipped `zephyr-arduino_ventuno_q_stm32h5f5xx.bin` except two 4-byte
  words, at 0x080247F4 and 0x08025CD4, which are 0x00000000 on the chip and
  0xFFFFFFFF in the file. Both lie in alignment gaps between sections of the
  matching `.elf`. That they come from writing the `.elf`, not the `.bin`, is
  likely and was not verified.
- 0x08100000 to 0x08116000 holds the sketch, an 86,856-byte loadable module
  built with core `0.55.3-0.head.monza-1.0.1.62+fcf3e1ab`. Its strings
  name light-emitting diodes (LEDs) and test steps (`FINGER`,
  `STOP_FINGER`, `EndOfTest`), so it is likely a factory test.
- Everything else, 90.8% of the flash, reads 0xFF.
- The MCU came back up after each read: its USB device enumerated again and
  the router reopened `/dev/ttyACM0`.

**What it shows:** the MCU is not read-protected, the stock image can read
and write it from Linux over SWD without a probe, and its whole stock
content is now backed up. The images are kept off the repository.

## 2026-12-17, stock storage backup

**Board:** Ventuno Q, embedded MultiMediaCard (eMMC) of 63,652,757,504
bytes with 71 partitions. **Command:**

```
python tools/boardbackup.py --out <backup folder>
```

It stops `arduino-app-cli`, `arduino-router-serial` and `arduino-router`,
syncs, and streams each device through `dd`, `sha256sum` and `zstd` on the
board, over adb, into this PC, where the stream is hashed while it arrives
and hashed again by reading the saved file back.

**Result:** 21:40 to 22:10 PC time.

| Device | Bytes | Compressed | SHA-256 (board = stream = read-back) |
|---|---|---|---|
| `mmcblk0boot0` | 33,030,144 | 1,450 | `c6b2fc3b…dc1fb` |
| `mmcblk0boot1` | 33,030,144 | 1,450 | `81c6dc06…f1de8` |
| `mmcblk0` | 63,652,757,504 | 7,838,727,329 | `bd69c76b…7895e` |

The whole device took 1737 seconds. The partition table (`sgdisk -p`,
`sfdisk -d`) and package versions were saved beside the images.

**What it shows:** a full, verified copy of the stock storage exists before
anything on the board was changed. The three hashes agreeing show the file
on the PC holds exactly the bytes the board read.

**Not shown:** that the image is consistent as a filesystem. The router and
its serial proxy restarted on their own within a second of being stopped,
so only `arduino-app-cli` stayed stopped, and the image was taken from a
running system: as consistent as after a power cut. It has not been restored
to a board.

## 2026-12-11, Phase 0 gate in continuous integration

**Board:** none. **Where:** GitHub Actions, run 48740883744, commit
`2a04928`, Ubuntu 24.04, gcc 13.3.0.

**Result:** all three jobs succeeded.

```
host selftests, Python 3.13: success     12 run, 0 failed
host selftests, Python 3.14: success     12 run, 0 failed
                                         buildpins: every pin agrees with QUICKSTART.md
                                         ledger: 23 row(s), 11 with an unverified cell, 0 problem(s)
Zephyr workspace resolves to the pinned revisions: success
  ok    west list zephyr: zephyr 41d10b59730406bbab4ca9f1fbbe9e96aafb4966
  ok    west list hal_stm32: hal_stm32 c9550199186236d610092f4005f8c9bae2a6bfcf
  ok    west list cmsis: cmsis 512cc7e895e8491696b61f7ba8066b4a182569b8
```

**What it shows:** the 2026-12-10 host results below reproduce on a second
compiler and operating system, and the Zephyr workspace resolves to the
revisions `QUICKSTART.md` names. With `LEDGER.md` seeded, this passes the
Phase 0 gate.

## 2026-12-10, host selftests

**Board:** none. **Machine:** Windows 11, Python 3.14.6, gcc 16.2.0 (MSYS2
UCRT64, via `CC`).

**Command:**

```
python tools/selftests.py
python tools/buildpins.py
python tools/ledgercheck.py
python tools/whoami_vendor_check.py --upstream <whoami-spec checkout at 240a6d6>
```

**Result:**

```
pass  acrocheck.py --selftest
pass  aphorismcheck.py --selftest
pass  buildpins.py --selftest
pass  commentcheck.py --selftest
pass  ledgercheck.py --selftest
pass  linkgaps.py --selftest
pass  test_acq.py
pass  test_linkframe.py
pass  test_shared_c.py
pass  whoami_vendor_check.py --selftest
pass  whoami_vendor_check.py
pass  ledgercheck.py
linkgaps: 7 claim(s) NOT EXERCISED: vq-usb-high-speed, vq-bridge-node,
  vq-mcu-flash-path, vq-pg9-pg14-spi, uq-spi3-clock-ceiling, uq-spidev,
  whoami-tokens
12 run, 0 failed

buildpins: every pin agrees with QUICKSTART.md
ledger: 23 row(s), 11 with an unverified cell, 0 problem(s)
whoami-vendor: ok, 46 file(s) match commit 240a6d6a391872c014f8258f4ed1c5d4e2634877
  and the upstream checkout
```

`test_shared_c.py` on its own:

```
pass  shared selftests
pass  C vectors match tests/linkframe/
pass  whoami corpus, C
pass  whoami emitter, C
pass  whoami corpus, Python
0 of 5 failed
```

**What it shows:**

- The five shared libraries' selftests pass when built for the host with
  `-std=c11 -Wall -Wextra -Werror`.
- The frame and block encodings the host build emits are byte-identical to
  `tests/linkframe/vectors.txt` and `blocks.txt`. Those two files were
  copied from the source repository, where they were captured from a Zephyr
  build of the same C on an emulated Cortex-M3. So moving the section tags
  into `shared/linkframe_port.h` changed no byte on the wire.
- The Python mirrors (`tools/linkframe.py`, `tools/acq.py`) agree with those
  vectors.
- The vendored whoami parser and emitter pass the specification's corpus in
  C and in Python, and every vendored file matches the pinned commit.

**The gates were seen to fire** before this run was taken as a pass:

- A planted wrong expectation in `shared/whoami_app_selftest.c` made
  `test_shared_c.py` print `RESULT fail` and exit 1, naming the case; the
  file was restored byte for byte. The first time, the failing case printed
  as `(not recorded)`, because C left the argument order to the compiler;
  `tests/host/main.c` now runs each selftest before reading its pointer.
- `CC` set to a compiler that does not exist: `test_shared_c.py` exits 1
  with "Nothing was compiled, so nothing was proved".
- The bench's line-ending normalizer rewrote the vendored `crlf.report`
  fixture to LF, and `whoami_vendor_check.py` failed on the drifted hash.
  The cause was outside this repository and was fixed there; the fixture was
  restored from upstream with its 8 carriage returns.

**Not shown:** anything on either board. Continuous integration (CI) is the
2026-12-11 entry above.

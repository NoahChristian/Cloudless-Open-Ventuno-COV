<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Quickstart

## Host tools and selftests (no board)

Python 3.13 or newer, a C compiler, and one package from the Python Package
Index (PyPI), `cryptography`, at the version in the table below: the
signed microcontroller images of `tools/mcuimg.py` need it, and its
selftest fails without it.

```
python -m pip install cryptography==50.0.2
python tools/selftests.py       every selftest, one line each, then the gaps
python tools/buildpins.py       this file's versions against west.yml and CI
python tools/ledgercheck.py     every LEDGER.md row has a license and a date
```

`tools/test_shared_c.py`, one of the selftests, compiles the shared libraries
with `$CC`, or the first of `gcc`, `cc`, `clang` on `PATH`. No compiler is a
failure, not a skip. On Windows, point `CC` at MSYS2's gcc, for example:

```
$env:CC = "C:\msys64\ucrt64\bin\gcc.exe"
```

`tools/test_host_c.py` builds `host/covlink`, which needs Linux's headers,
with `$CC` or the first Linux compiler it finds; on Windows it compiles
inside Windows Subsystem for Linux (WSL) (`--wsl DISTRO` to pick one). No
compiler is a failure here too.

## Versions

These are the versions the firmware is built with, here and in continuous
integration (CI). `tools/buildpins.py` fails CI when this
table, `west.yml` and `.github/workflows/ci.yml` disagree.

| | |
|---|---|
| Zephyr | **v4.5.0**, `41d10b59730406bbab4ca9f1fbbe9e96aafb4966` |
| `hal_stm32` / `cmsis` modules | `c9550199186236d610092f4005f8c9bae2a6bfcf` / `512cc7e895e8491696b61f7ba8066b4a182569b8` |
| CANnectivity module | **v1.5.0**, `fe5e83019ec5b256c9310ff3396b4a6fea1a027a` |
| Zephyr software development kit (SDK) | **1.0.1** |
| Python | **3.13** or newer |
| Python `cryptography` package | **50.0.2** |

Zephyr v4.5.0 is the first pin because it already carries the STM32H5F5 with
its high-speed Universal Serial Bus (USB) controller. The evidence is
in [`docs/PROVENANCE.md`](docs/PROVENANCE.md).

## Boards

Five tools reach a Ventuno Q from your computer over Android Debug Bridge
(adb), named by `--adb` or the `ADB` environment variable: `boardbackup.py`,
`mcuread.py`, `kernelbench.py`, `dspcheck.py` and `enginebench.py`. Each
works in a temporary folder on the board, removes it
when done, and records what it ran. `mcuimg.py sign` needs no board. The
tools that talk to the microcontroller from Linux are one Python package,
`cov`, installed on the board as below. The rest run on the board from a
folder you copy there, as ["Tool reference"](#tool-reference) at the end
says. The flasher keeps its rollback image in `~/.local/state/cov-mcu`,
and its boot-time check is a systemd unit,
`board/systemd/cov-mcu-resync.service`, installed in step 4 below.
Measured results are in [`docs/MEASURED.md`](docs/MEASURED.md).

### The `cov` package

Built on your computer with nothing but Python and the aarch64 gcc, and
installed on the board with no network. The wheel carries the package, the
whoami specification's reference parser, and `covlink`, the link reader in
C, linked against the board's own C library:

```
python tools/covlinkbuild.py --dynamic          add --wsl DISTRO on Windows
python python/covwheel.py wheel --covlink build/covlink-dynamic
adb push build/dist/cloudless_open_ventuno-0.2.7-py3-none-linux_aarch64.whl /tmp/
```

On the board, once, `sudo apt install python3-pip`; then

```
python3 -m pip install --user --break-system-packages /tmp/cloudless_open_ventuno-0.2.7-py3-none-linux_aarch64.whl
cov                  the tools, one line each
cov mcuwhoami        one whoami, parsed
```

`--user` puts it in the `arduino` user's home, and `cov` in
`~/.local/bin`, which Ubuntu adds to `PATH` at the next login.
`--break-system-packages` overrides Ubuntu's refusal to let pip install
beside its own Python packages; this package needs none of theirs and adds
none to the system's. `python3 -m pip uninstall --break-system-packages
cloudless-open-ventuno` removes it. In a checkout, `tools/<tool>.py` runs
the same tool as `cov <tool>`. See
[`docs/notes/python/cov.md`](docs/notes/python/cov.md).

## The microcontroller's own image: back up, flash, go back

`mcu/` is a Zephyr application for the board defined in
`boards/cov/ventunoq_mcu/`. It replaces Arduino's bootloader at
0x08000000, so while it is on the chip, Arduino sketches, Bridge and App
Lab do not run. The steps below take a board from stock to this image and
back. How the flasher works is in
[`docs/notes/mcu/flash.md`](docs/notes/mcu/flash.md).

### From a release: no toolchain and no key

Each release on GitHub carries the image signed with this project's key,
the `cov` wheel, `THIRD-PARTY-NOTICES.txt` and `SHA256SUMS`. The flasher,
its helpers, the public key and the board's unit files are not among them:
they come from the repository at the release's tag. So in an empty folder,
instead of steps 1 and 2:

```sh
git clone --branch v0.6.16 https://github.com/NoahChristian/Cloudless-Open-Ventuno-COV cloudless-open-ventuno
gh release download v0.6.16 -R NoahChristian/Cloudless-Open-Ventuno-COV
sha256sum -c SHA256SUMS
cp cov-mcu-0.6.16.covimg cov-mcu.covimg
```

Then steps 3 to 5 as written, with the wheel from the release in place of
one built here. Keep `keys/mcu-sketch-p256.pub.pem` as the tag ships it:
it is the half of the key the release image was signed with.

**To check a release image against its source,** build it as step 1 does,
from the tag, with `SOURCE_DATE_EPOCH` set to the time the release notes
give. That value is what the image's whoami `built` field reports, and the
only part of the build the source does not fix:

```sh
west init -m https://github.com/NoahChristian/Cloudless-Open-Ventuno-COV --mr v0.6.16 .
west update && west packages pip --install && west patch apply
SOURCE_DATE_EPOCH=1798509666 west build -b ventunoq_mcu -d build/mcu cloudless-open-ventuno/mcu
sha256sum build/mcu/zephyr/zephyr.bin
python cloudless-open-ventuno/tools/mcuimg.py verify \
    --pub cloudless-open-ventuno/keys/mcu-sketch-p256.pub.pem cov-mcu-0.6.16.covimg
```

The two SHA-256 values match when the build is the same: `verify` prints
the hash of the image the signature covers. The signature itself differs
on every signing, so compare that hash, not the `.covimg` file's. Two
clean builds of v0.6.16 on the computer that made it matched. v0.6.14 was
also rebuilt on a second computer, with the same SDK, and matched
([`docs/MEASURED.md`](docs/MEASURED.md), 2026-12-27). The wheel
needs no epoch: `python/covwheel.py` fixes every time stamp in it. The
`covlink` inside it depends on the aarch64 gcc that builds it, so a wheel
built with another version can differ there.

### 1. Build the image

In an empty folder, with Python, `west` (`pip install west`) and the
`arm-zephyr-eabi` toolchain of the Zephyr SDK at the version above,
installed as Zephyr's Getting Started Guide describes:

```sh
west init -m https://github.com/NoahChristian/Cloudless-Open-Ventuno-COV .
west update
west packages pip --install
west patch apply
west build -b ventunoq_mcu -d build/mcu cloudless-open-ventuno/mcu
```

`west update` fetches Zephyr and its modules at the revisions `west.yml`
pins, and puts this repository in `cloudless-open-ventuno/`. `west patch
apply` applies this repository's four patches to Zephyr's USB driver
([`zephyr/patches.yml`](zephyr/patches.yml); see
[`docs/notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md)); without them
the build stops on two Kconfig options it does not know. CI runs the same
build on every push. The image is `build/mcu/zephyr/zephyr.bin`.

### 2. Sign it with your own key

The flasher on the board writes only images signed by the key whose public
half it carries, `keys/mcu-sketch-p256.pub.pem`. That file holds this
project's key, so make your own pair once. `keygen` refuses to put the
private half inside the repository, and refuses to overwrite a key:

```sh
python cloudless-open-ventuno/tools/mcuimg.py keygen --key cov-key.pem \
    --pub cloudless-open-ventuno/keys/mcu-sketch-p256.pub.pem
python cloudless-open-ventuno/tools/mcuimg.py sign --key cov-key.pem \
    --name cov-mcu --target app --health whoami:ventunoq-mcu-whoami \
    build/mcu/zephyr/zephyr.bin cov-mcu.covimg
```

### 3. Back up the board

From your computer, over adb, into a folder outside the repository. The
first is the board's whole storage, credentials and all; the second, the
microcontroller's whole flash, Arduino's bootloader and factory sketch
included:

```sh
python cloudless-open-ventuno/tools/boardbackup.py --out BACKUP/storage
python cloudless-open-ventuno/tools/mcuread.py --out BACKUP/mcu
```

### 4. Prepare the board, once

Install the `cov` package on the board
(["The `cov` package"](#the-cov-package)). Then copy the flasher, its
helpers, your public key and the board's three unit files to the board,
with the image:

```sh
cd cloudless-open-ventuno
adb shell mkdir -p /home/arduino/cov/images
adb push tools/mcuflash.py tools/mcuimg.py tools/bridgebench.py \
    keys/mcu-sketch-p256.pub.pem board/systemd/cov-mcu-resync.service \
    board/udev/60-cov-mcu.rules board/logind/60-cov-ignore-sleep-key.conf \
    /home/arduino/cov/
adb push ../cov-mcu.covimg /home/arduino/cov/images/
adb shell chmod 666 /home/arduino/cov/images/cov-mcu.covimg
```

The rest of this step is on the board, in `/home/arduino/cov`.

**The boot-time check.** With the router disabled, as below, nothing else
drives the microcontroller's BOOT0 line, and a later reset of the
microcontroller can start ST's bootloader instead of this image: that
happened on 2026-12-18 ([`docs/notes/mcu/flash.md`](docs/notes/mcu/flash.md),
"BOOT0"). This unit drives BOOT0 low at every boot, asks the image on the
chip `whoami`, and resets it, at most three times, only if it is silent:

```sh
sudo install -m 644 cov-mcu-resync.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable cov-mcu-resync.service
```

**The bulk link and CAN** need a udev rule, and the user in `plugdev`:

```sh
sudo install -m 0644 60-cov-mcu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG plugdev arduino
```

Then log out and back in, or reboot, before using the bulk link.

See [`docs/notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md).

**Suspend.** On kernel `6.8.0-1093-qcom` and later, the power button can
suspend the board, with nothing on it to wake it; with microcontroller
images before 0.6.1, so can a reset of the microcontroller:

```sh
sudo install -D -m 0644 60-cov-ignore-sleep-key.conf \
    /etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf
sudo systemctl kill -s HUP systemd-logind
sudo systemctl mask sleep.target suspend.target hibernate.target \
    hybrid-sleep.target suspend-then-hibernate.target
```

See [`docs/MEASURED.md`](docs/MEASURED.md), "2026-12-18, board changes
before Phase 8".

**The router.** It opens the serial port this image takes, so stop and
disable it, with App Lab and the two units that start it again:

```sh
sudo systemctl disable --now arduino-router-serial.path arduino-app-cli \
    arduino-router-serial arduino-router
```

A package upgrade of `arduino-router` enables and starts those four again,
so check them after every update.

### 5. Flash

On the board, as `arduino`:

```sh
cd /home/arduino/cov && python3 mcuflash.py flash images/cov-mcu.covimg
```

Exit 0: written, read back and answering `whoami`; kept. Exit 1: it did not
answer, and the flasher put back what was there and read it back. Exit 2:
refused, nothing written; the line before says why. Exit 3: the revert's
read-back failed too, and the chip holds neither image; run `python3
mcuflash.py revert`.

**Then, after the first flash only, keep the way back.** The flasher keeps
one rollback, what it found on the chip, and each flash replaces it. After
the first flash that is Arduino's bootloader; after a second, it is the
first of this project's images. So copy it aside now, and off the board:

```sh
cp -a ~/.local/state/cov-mcu ~/cov-mcu-arduino-bootloader
```

```sh
adb pull /home/arduino/cov-mcu-arduino-bootloader BACKUP/
```

### 6. Go back to Arduino

Put the saved rollback back in place and revert to it; then start the
router and App Lab again:

```sh
cp ~/cov-mcu-arduino-bootloader/rollback.bin \
   ~/cov-mcu-arduino-bootloader/rollback.json ~/.local/state/cov-mcu/
cd /home/arduino/cov && python3 mcuflash.py revert
sudo systemctl enable --now arduino-router-serial.path arduino-app-cli \
    arduino-router-serial arduino-router
```

`revert` checks the saved file against the hash recorded beside it, writes
it at 0x08000000, and reads it back; it says `REVERTED` and exits 0. It
cannot ask Arduino's bootloader whether it is healthy, because that goes
through the router, which was stopped, so the read-back is the evidence.
The factory sketch at 0x08100000 was never touched: this project's image
must end below it. With the router running, the bootloader presents USB
device `1209:ca01` about 11 s later (`lsusb`), and
`tools/mcuread.py --out DIR` from your computer reads the flash again to
compare with the backup's `SHA256SUMS`.

`revert` writing Arduino's bootloader back and reading it back matching was
run on the board: [`docs/MEASURED.md`](docs/MEASURED.md), the 2026-12-18
entry on the microcontroller's own image answering `whoami` over USB.
Copying a saved rollback back into place first has not been run there.

**If the saved copy is lost,** the bootloader is still in step 3's backup:
the first 303104 bytes of `bank0.bin`, the same bytes the first rollback
held (the same entry). No tool writes it from there yet: `revert` would
take it as `rollback.bin` with a `rollback.json` beside it giving its
`sha256`, `"size": 303104`, `"address": 134217728` (0x08000000) and
`"health": null`. That route has not been run on the board.

The boot-time unit from step 4 can stay: with Arduino's bootloader back,
no health check is recorded for the image on the chip, so at boot it
drives BOOT0 low, as the router also does, and stops. `sudo systemctl
disable cov-mcu-resync.service` removes it from boot.

### Running this image

Kernel `6.8.0-1078-qcom` stays installed after the 2026-12-19 updates but
no longer loads its modules, so it comes up with no USB device port and no
network: do not boot it. See `docs/MEASURED.md`, "2026-12-19, why the
converter loses blocks at 120 kHz on kernel 1093".

For converter rates above 110 kHz, read with `covlink acq`, and check the
recording afterwards with `cov acqstream check`; or with `cov blocks run`,
which checks every block in Python as `covlink` hands it over. Both are
lossless to 2 MHz on one channel or two with microcontroller image 0.6.6,
and to 550 kHz with images before it. `cov acqstream run` loses blocks at
those rates on images before 0.6.6 unless pinned to a fast core with
`taskset -c 2`. With image 0.6.14 it also loses blocks from 100 kHz on a
pin carrying the test signal it checks, and at 3 MHz on any pin even
pinned, so use `cov blocks run` there, and `--dump` only for a look at the
samples. See `docs/MEASURED.md`, "2026-12-21, image 0.6.14: a 1 MHz sine on
A3", "2026-12-21, image 0.6.14: A0 and A1 undriven with the test signal
stopped", "2026-12-19, the link read in C",
"2026-12-20, the converter's blocks in Python, read in C" and "2026-12-20,
image 0.6.6: 16-bit samples written straight into frames, and a second
channel".

**A converter run reads A0 and drives nothing, from `cov` 0.2.6.** `cov
acqstream run`, `cov blocks run` and `covlink acq` read A0, and A1 with
`--channels 2`, or the pins `--pins` names. They never start, stop or
change the digital-to-analog converter (DAC); the test signal is `cov dac
start`, and `cov dac status` says whether it is on. They need image 0.6.14.

**`--drive-a0` drives A0, and so does `cov` 0.2.5 without `--pins`,** which
is the wheel in release v0.6.14. The image then draws its test triangle on
A0, and on A1 with two channels, and when the run ends the DAC keeps
driving its last value there until

```sh
cov acqstream release
```

turns it off. So connect nothing to A0 or A1 for those runs, and release
before connecting anything. An image before 0.6.14 has only that start.

## Tool reference

Every tool in one table; the steps above use some of them.

| Tool | Does | Needs |
|---|---|---|
| `tools/boardbackup.py --out DIR` | Images the whole storage, verified by hash | root on the board: `BOARD_SUDO_PASSWORD`, or passwordless sudo |
| `tools/mcuread.py --out DIR` | Reads the microcontroller's whole flash with the board's own OpenOCD; writes nothing | nothing beyond adb |
| `tools/kernelbench.py` | Times the reference kernels on each core | an aarch64 Linux gcc (`--cc`; `--wsl DISTRO` on Windows) |
| `tools/bridgebench.py` | Times Bridge calls and notifications through the router | Python 3 on the board; copy it there and run it |
| `tools/qaicbuild.sh DIR` | Builds QAIC, Qualcomm's open interface compiler for DSP calls, from source at the commit `vendor/qaic/VENDORED` pins, into `DIR/build/qaic` | git, and the Glasgow Haskell Compiler (GHC) with the `syb` library: `apt install ghc libghc-syb-dev` on Ubuntu 22.04 |
| `tools/dspcheck.py` | Answers whether unsigned code runs on the compute digital signal processor | the aarch64 gcc, a clang listing the Hexagon target (`--hexagon-cc`, `--hexagon-wsl`), and QAIC (`--qaic`, `--qaic-wsl`) |
| `tools/enginebench.py` | Runs the four reference kernels on central processing unit (CPU) cores, the compute DSP (scalar and Hexagon vector extensions (HVX)) and the graphics processing unit (GPU) through OpenCL, checks every output bit-exact, times them and, with `--hold`, reads board power | as `dspcheck.py`, plus Khronos's OpenCL headers (`--cl-include`); on the board, `mesa-opencl-icd` |
| `tools/mcuimg.py sign` | Signs a sketch (default) or this project's own image (`--target app`) with this project's key | the private key, kept outside the repository; `cryptography` |
| `tools/mcuflash.py flash` | Writes a signed image to the microcontroller, reads it back, health-gates it, keeps or reverts | copy it, `mcuimg.py`, `bridgebench.py` and `keys/mcu-sketch-p256.pub.pem` to the board, with the `cov` package installed there; the board's own `cryptography` and OpenOCD |
| `cov mcuwhoami --count 20` | Asks the own image `whoami` over its USB port and parses each reply with the specification's reference parser | the `cov` package on the board |
| `cov pageproxy` | Serves the own image's pages over HTTP on 127.0.0.1:8080 (`--bind` to widen); `--count 20` checks the index page | the `cov` package on the board |
| `cov usblink` | Talks to the own image's bulk link from user space: `whoami`, `lengths`, `latency`, `stream`, `sink` | the `cov` package on the board; the udev rule below, and group `plugdev` |
| `tools/canloop.py` | Sends classic and FD frames through each CAN channel in the controller's internal loopback | copied to the board; root, to set the links' mode |
| `cov handshake` | Waits on the handshake lines and checks them: `idle`, `blocks`, `burst`, `wakegate`, `ready` | the `cov` package on the board; groups `gpiod` and `plugdev`, and `input` where the kernel holds general-purpose input/output (GPIO) 69, the power button, as a key |
| `cov acqstream` | Streams the converter on A0, or with `--channels 2` on A0 and A1 from microcontroller image 0.6.6, and checks every block: `run --rate HZ --seconds S`, `sweep --rates A,B,...`; `--idle-off` holds deep idle off; `check FILE` judges a `covlink` recording, on any machine; from image 0.6.14 `--pins A3` (or two, such as `--pins A0,D2`) collects from other pins and leaves the test signal to `cov dac` | the `cov` package on the board; group `plugdev`, or root for `--idle-off`; nothing connected to A0, or to A1 with two channels |
| `cov blocks` | The converter's blocks in Python as `covlink` reads them in C: `run --rate HZ --seconds S`, or `--rates A,B,...`, and `--channels 2` or, from image 0.6.14, `--pins A3`; checks every sample unless `--no-shape`, and prints the delay from C to Python. As a library, `cov.blocks.Reader` | the `cov` package on the board, from the wheel that carries `covlink`; group `plugdev`; nothing connected to A0, or to A1 with two channels |
| `cov dac` | From image 0.6.14, the test signal on its own: `start --pins A0 --rate HZ` draws the digital-to-analog converter's (DAC) triangle on A0, A1 or both, `stop`, `status`; a collect never changes it | the `cov` package on the board; group `plugdev`; nothing else driving A0 or A1 |
| `cov gpio` | From image 0.6.14, the header pins: `list`, `mode D25 output --level 1`, `read A2`, `write D25 0`; refuses a pin a live collect samples | the `cov` package on the board; group `plugdev`; check what a pin is connected to before making it an output |
| `cov board` | From image 0.6.16, the fan's speed, counted from its pulses and not yet checked with a tachometer, its drive, and what each light shows; `--watch`, `--json`. Changes nothing | the `cov` package on the board; group `plugdev` |
| `tools/covlinkbuild.py --push` | Builds `host/covlink`, the link's reader in C, as one static aarch64 binary, copies it to `/tmp/cov-host/covlink` on the board and checks its SHA-256 there; `--dynamic` builds the one the `cov` wheel carries instead, linked against the board's C library | the aarch64 gcc (`--cc`; `--wsl DISTRO` on Windows) and adb |
| `python/covwheel.py wheel` | Builds the `cov` package's wheel; with `--covlink FILE`, for the board, carrying that reader. `pip wheel .` does the same through pip, with `-C covlink=FILE` | Python alone |
| `cov covlink`, or `/tmp/cov-host/covlink` after `covlinkbuild.py --push` | `whoami`, `stream`, `sink`, and `acq --rate HZ` or `--rates A,B,...`, with `--channels 2` for A0 and A1, or from image 0.6.14 `--pins A3` for a collect; `--record FILE` keeps every transfer for `cov acqstream check` and `cov linkcap summary`, written through a buffer `--record-kib` long (1024 unless set); `--blocks FILE` or `-` hands each block to another process as it arrives | the `cov` package on the board, or `covlinkbuild.py --push`; group `plugdev`, or root for `--idle-off`; [`docs/notes/host/covlink.md`](docs/notes/host/covlink.md) |

Keep `--out` folders outside the repository: a backup is the board's whole
storage, credentials and all.

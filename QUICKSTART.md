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
folder you copy there, as the table says. The flasher keeps its rollback
image in `~/.local/state/cov-mcu`, and its boot-time check is a systemd
unit, `board/systemd/cov-mcu-resync.service`. Measured results are in
[`docs/MEASURED.md`](docs/MEASURED.md).

### The `cov` package

Built on your computer with nothing but Python and the aarch64 gcc, and
installed on the board with no network. The wheel carries the package, the
whoami specification's reference parser, and `covlink`, the link reader in
C, linked against the board's own C library:

```
python tools/covlinkbuild.py --dynamic          add --wsl DISTRO on Windows
python python/covwheel.py wheel --covlink build/covlink-dynamic
adb push build/dist/cloudless_open_ventuno-0.2.4-py3-none-linux_aarch64.whl /tmp/
```

On the board, once, `sudo apt install python3-pip`; then

```
python3 -m pip install --user --break-system-packages /tmp/cloudless_open_ventuno-0.2.4-py3-none-linux_aarch64.whl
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
| `cov acqstream` | Streams the converter on A0, or with `--channels 2` on A0 and A1 from microcontroller image 0.6.6, and checks every block: `run --rate HZ --seconds S`, `sweep --rates A,B,...`; `--idle-off` holds deep idle off; `check FILE` judges a `covlink` recording, on any machine | the `cov` package on the board; group `plugdev`, or root for `--idle-off`; nothing connected to A0, or to A1 with two channels |
| `cov blocks` | The converter's blocks in Python as `covlink` reads them in C: `run --rate HZ --seconds S`, or `--rates A,B,...`, and `--channels 2`; checks every sample unless `--no-shape`, and prints the delay from C to Python. As a library, `cov.blocks.Reader` | the `cov` package on the board, from the wheel that carries `covlink`; group `plugdev`; nothing connected to A0, or to A1 with two channels |
| `tools/covlinkbuild.py --push` | Builds `host/covlink`, the link's reader in C, as one static aarch64 binary, copies it to `/tmp/cov-host/covlink` on the board and checks its SHA-256 there; `--dynamic` builds the one the `cov` wheel carries instead, linked against the board's C library | the aarch64 gcc (`--cc`; `--wsl DISTRO` on Windows) and adb |
| `python/covwheel.py wheel` | Builds the `cov` package's wheel; with `--covlink FILE`, for the board, carrying that reader. `pip wheel .` does the same through pip, with `-C covlink=FILE` | Python alone |
| `cov covlink`, or `covlink` | `whoami`, `stream`, `sink`, and `acq --rate HZ` or `--rates A,B,...`, with `--channels 2` for A0 and A1; `--record FILE` keeps every transfer for `cov acqstream check` and `cov linkcap summary`, written through a buffer `--record-kib` long (1024 unless set); `--blocks FILE` or `-` hands each block to another process as it arrives | the `cov` package on the board, or `covlinkbuild.py --push`; group `plugdev`, or root for `--idle-off`; [`docs/notes/host/covlink.md`](docs/notes/host/covlink.md) |

Keep `--out` folders outside the repository: a backup is the board's whole
storage, credentials and all.

## The microcontroller's own image

`mcu/` is a Zephyr application for the board defined in
`boards/cov/ventunoq_mcu/`. In a west workspace made from this repository's
`west.yml`, with the SDK above, apply this repository's four patches to
Zephyr's USB driver first ([`zephyr/patches.yml`](zephyr/patches.yml); see
[`docs/notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md)). Without them
the build stops on two Kconfig options it does not know:

```sh
west patch apply
west build -b ventunoq_mcu mcu
python tools/mcuimg.py sign --key PRIVATE.pem --name NAME --target app \
    --health whoami:ventunoq-mcu-whoami build/zephyr/zephyr.bin OUT.covimg
```

It replaces Arduino's bootloader at 0x08000000, so while it is on the chip
the Arduino router and App Lab are stopped and disabled: the router opens
the same serial port. On the board, before the first own-image flash:

```sh
sudo systemctl disable --now arduino-router-serial.path arduino-app-cli \
    arduino-router-serial arduino-router
```

and after reverting to Arduino's bootloader, `enable --now` the same four.
See [`docs/notes/mcu/flash.md`](docs/notes/mcu/flash.md).

A package upgrade of `arduino-router` enables and starts those four again,
so check them after every update.

On kernel `6.8.0-1093-qcom` and later, the power button can suspend the
board, with nothing on it to wake it; with microcontroller images before
0.6.1, so can a reset of the microcontroller. Once per board:

```sh
sudo install -D -m 0644 board/logind/60-cov-ignore-sleep-key.conf \
    /etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf
sudo systemctl kill -s HUP systemd-logind
sudo systemctl mask sleep.target suspend.target hibernate.target \
    hybrid-sleep.target suspend-then-hibernate.target
```

See [`docs/MEASURED.md`](docs/MEASURED.md), "2026-12-18, board changes
before Phase 8".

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
`taskset -c 2`. See `docs/MEASURED.md`, "2026-12-19, the link read in C",
"2026-12-20, the converter's blocks in Python, read in C" and "2026-12-20,
image 0.6.6: 16-bit samples written straight into frames, and a second
channel".

For the bulk link and CAN, once per board:

```sh
sudo install -m 0644 board/udev/60-cov-mcu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG plugdev arduino
```

See [`docs/notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md).

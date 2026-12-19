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

The Phase 1 tools reach a Ventuno Q over Android Debug Bridge (adb), named
by `--adb` or the `ADB` environment variable. Each records what it ran and
leaves nothing installed on the board. The Phase 2 flasher is the
exception: it runs on the board from a folder you copy there, keeps its
rollback image in `~/.local/state/cov-mcu`, and its boot-time check is a
systemd unit, `board/systemd/cov-mcu-resync.service`. Measured results are
in [`docs/MEASURED.md`](docs/MEASURED.md).

| Tool | Does | Needs |
|---|---|---|
| `tools/boardbackup.py --out DIR` | Images the whole storage, verified by hash | root on the board: `BOARD_SUDO_PASSWORD`, or passwordless sudo |
| `tools/mcuread.py --out DIR` | Reads the microcontroller's whole flash with the board's own OpenOCD; writes nothing | nothing beyond adb |
| `tools/kernelbench.py` | Times the reference kernels on each core | an aarch64 Linux gcc (`--cc`; `--wsl DISTRO` on Windows) |
| `tools/bridgebench.py` | Times Bridge calls and notifications through the router | Python 3 on the board; copy it there and run it |
| `tools/dspcheck.py` | Answers whether unsigned code runs on the compute digital signal processor | the aarch64 gcc, and a clang listing the Hexagon target (`--hexagon-cc`, `--hexagon-wsl`) |
| `tools/enginebench.py` | Runs the four reference kernels on central processing unit (CPU) cores, the compute DSP (scalar and Hexagon vector extensions (HVX)) and the graphics processing unit (GPU) through OpenCL, checks every output bit-exact, times them and, with `--hold`, reads board power | as `dspcheck.py`, plus Khronos's OpenCL headers (`--cl-include`); on the board, `mesa-opencl-icd` |
| `tools/mcuimg.py sign` | Signs a sketch (default) or this project's own image (`--target app`) with this project's key | the private key, kept outside the repository; `cryptography` |
| `tools/mcuflash.py flash` | Writes a signed image to the microcontroller, reads it back, health-gates it, keeps or reverts | copy it, `mcuimg.py`, `bridgebench.py`, `mcuwhoami.py`, `linkframe.py`, `vendor/whoami-spec/ref/python/whoami.py` and `keys/mcu-sketch-p256.pub.pem` to the board; the board's own `cryptography` and OpenOCD |
| `tools/mcuwhoami.py --count 20` | Asks the own image `whoami` over its USB port and parses each reply with the specification's reference parser | copied to the board with the files above |
| `tools/pageproxy.py` | Serves the own image's pages over HTTP on 127.0.0.1:8080 (`--bind` to widen); `--count 20` checks the index page | copied to the board beside `mcuwhoami.py` |
| `tools/usblink.py` | Talks to the own image's bulk link from user space: `whoami`, `lengths`, `latency`, `stream`, `sink` | copied to the board beside `linkframe.py`; the udev rule below, and group `plugdev` |
| `tools/canloop.py` | Sends classic and FD frames through each CAN channel in the controller's internal loopback | copied to the board; root, to set the links' mode |
| `tools/handshake.py` | Waits on the handshake lines and checks them: `idle`, `blocks`, `burst`, `wakegate`, `ready` | copied to the board beside `usblink.py` and `mcuflash.py`; groups `gpiod` and `plugdev`, and `input` where the kernel holds the ready line as a key |
| `tools/acqstream.py` | Streams the converter on A0 and checks every block: `run --rate HZ --seconds S`, `sweep --rates A,B,...`; `--idle-off` holds deep idle off | copied to the board beside `usblink.py` and `acq.py`; group `plugdev`, or root for `--idle-off`; nothing connected to A0 |

Keep `--out` folders outside the repository: a backup is the board's whole
storage, credentials and all.

## The microcontroller's own image

`mcu/` is a Zephyr application for the board defined in
`boards/cov/ventunoq_mcu/`. In a west workspace made from this repository's
`west.yml`, with the SDK above:

```sh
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

On kernel `6.8.0-1093-qcom` and later, a reset of the microcontroller can
suspend the board, with nothing on it to wake it. Once per board:

```sh
sudo install -D -m 0644 board/logind/60-cov-ignore-sleep-key.conf \
    /etc/systemd/logind.conf.d/60-cov-ignore-sleep-key.conf
sudo systemctl kill -s HUP systemd-logind
sudo systemctl mask sleep.target suspend.target hibernate.target \
    hybrid-sleep.target suspend-then-hibernate.target
```

See [`docs/MEASURED.md`](docs/MEASURED.md), "2026-12-18, board changes
before Phase 8".

For the bulk link and CAN, once per board:

```sh
sudo install -m 0644 board/udev/60-cov-mcu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG plugdev arduino
```

See [`docs/notes/mcu/usb_link.md`](docs/notes/mcu/usb_link.md).

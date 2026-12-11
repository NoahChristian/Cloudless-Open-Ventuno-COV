# Quickstart

## Host tools and selftests (no board)

Python 3.13 or newer and a C compiler. Nothing to install from the Python
Package Index (PyPI).

```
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

The firmware does not exist yet (Phase 3). These are the versions continuous
integration (CI) will build it with. `tools/buildpins.py` fails CI when this
table, `west.yml` and `.github/workflows/ci.yml` disagree.

| | |
|---|---|
| Zephyr | **v4.5.0**, `41d10b59730406bbab4ca9f1fbbe9e96aafb4966` |
| `hal_stm32` / `cmsis` modules | `c9550199186236d610092f4005f8c9bae2a6bfcf` / `512cc7e895e8491696b61f7ba8066b4a182569b8` |
| Zephyr software development kit (SDK) | **1.0.1** |
| Python | **3.13** or newer |

Zephyr v4.5.0 is the first pin because it already carries the STM32H5F5 with
its high-speed Universal Serial Bus (USB) controller, and the `arduino_uno_q`
board. The evidence is
in [`docs/PROVENANCE.md`](docs/PROVENANCE.md).

## Boards

Nothing here touches a board yet. Phase 1 starts with a full backup of the
stock image; see [`docs/PLAN.md`](docs/PLAN.md).

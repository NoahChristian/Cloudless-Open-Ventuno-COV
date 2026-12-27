<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# cov: the link's Linux side as one Python package

`python/cov/` is the Linux end of the microcontroller unit's (MCU's) link
as one package under the MIT License, installed on the board with `pip`: no container, no
App Lab, and nothing from the Python Package Index (PyPI). The name is the
project's initials, Cloudless Open Ventuno, the prefix its programs and
files already share.

Measured on the board on 2026-12-20: [`MEASURED.md`](../../MEASURED.md),
"the `cov` package installed with pip" and "the converter's blocks in
Python, read in C".

## What is in it

| Module | Does |
|---|---|
| `cov.linkframe` | self-delimiting frames on a byte pipe, mirroring `shared/linkframe.h` |
| `cov.acq` | acquisition blocks, mirroring `shared/acq.h` |
| `cov.usblink` | the bulk link from user space, through usbfs |
| `cov.mcuwhoami` | `whoami` over the MCU's serial port, parsed by the specification's reference parser |
| `cov.acqstream` | the converter's blocks over the bulk link, and the check of a recording |
| `cov.blocks` | the same blocks as they arrive, read off the link by `covlink` and handed over a pipe |
| `cov.gpio` | the header pins, read and driven with the `gpio` verb, from image 0.6.14 |
| `cov.dac` | the test signal on A0 and A1, started and stopped with `acq` op 5, from image 0.6.14 |
| `cov.pageproxy` | the MCU's pages, served over Hypertext Transfer Protocol (HTTP) |
| `cov.handshake` | the handshake lines between the two processors |
| `cov.linkcap` | the recordings `covlink` writes |
| `cov.covlink` | runs `covlink`, the link reader in C, which the board's wheel carries |

Each tool runs as `cov NAME ARGS`, `python3 -m cov NAME ARGS` or
`python3 -m cov.NAME ARGS`, with the arguments, output and exit status it
had as a script. `cov` alone lists them. In a checkout, `tools/NAME.py`
still runs the same tool: it is now a launcher that puts `python/` on the
path, so every command written down before the move still works.

`linkframe` and `acq` moved without a change. The rest changed only in
their import lines, from a sibling script found by path to
`from . import`, and in the usage lines of their docstrings.

## Building and installing

`pyproject.toml` names `python/covwheel.py` as the build backend, through
`backend-path`, and requires nothing. So `pip install .`, `pip wheel .`
and `pip install -e .` work offline, and the wheel builder is code this
repository can read and test rather than a dependency. It implements the
build hooks of Python Enhancement Proposal (PEP) 517, the editable hook of
PEP 660, and the wheel format of PEP 427, and nothing else: one package,
no compiled extension, no dependencies.

The wheel for the board is built on the bench personal computer (PC):

```
python tools/covlinkbuild.py --dynamic --wsl Ubuntu-22.04
python python/covwheel.py wheel --covlink build/covlink-dynamic
```

and installed on the board, with Ubuntu's `pip`, for the `arduino` user:

```
python3 -m pip install --user --break-system-packages /tmp/<the wheel>
```

`--break-system-packages` overrides Ubuntu's refusal to let `pip` install
beside the packages apt manages. That refusal protects packages apt
installed from being replaced; this package depends on none of them and
replaces none, and `--user` keeps it in the user's home, so the system's
Python is not touched. A virtual environment was the alternative and was
not chosen: it needed one more package, `python3-venv`, and an activation
step for every shell.

Without `--covlink`, the wheel is pure Python, tagged `py3-none-any`, and
installs anywhere Python 3.10 or newer runs: the checks of a recording
(`cov acqstream check`, `cov linkcap summary`) work on any computer.

## What the wheel holds

- `cov/`, the package, byte for byte.
- `cov/_vendor/whoami.py`: the whoami specification's reference parser,
  copied unchanged from `vendor/whoami-spec/ref/python/`. Installed,
  `cov.mcuwhoami` imports it from there; in a checkout it reads the one in
  `vendor/`, so the repository keeps one copy.
- `cov/bin/covlink`, with `--covlink`: executable, and the wheel is then
  tagged `py3-none-linux_aarch64` and installs to platlib, as a wheel with
  a binary in it must.
- The license files of this project and of the whoami specification, and
  the console script entry for `cov`.

Two builds of the same tree are byte-identical: entries sorted, every
timestamp 1980-01-01, every mode 0644 except `covlink`'s 0755. The
selftest checks that, checks the `RECORD` file's hash and size for every
entry, unpacks the wheel and runs `cov` and `cov.mcuwhoami`'s selftest
from it, and builds the same wheel again from the source archive.

## Why `covlink` is linked dynamically in the wheel

`tools/covlinkbuild.py` built `covlink` statically, so one file copied to
`/tmp` ran with no other setup. A static build contains the GNU C Library
(glibc), under the GNU Lesser General Public License (LGPL) 2.1 or later,
and a wheel that carries it would be distributing glibc inside an MIT
package. `--dynamic` links it against the board's own glibc instead:
60008 bytes against 723048, needing glibc 2.34 or later, where the board
has 2.39. `covwheel.py` reads the file's Executable and Linkable Format
(ELF) header and refuses anything but a dynamically linked aarch64
executable.

Dynamic linking could have cost speed on the path that matters, so the two
were alternated at 550 kHz, the highest lossless rate measured: both
lossless in all three rounds. The static build stays the default for
`covlinkbuild.py --push`, which copies one file with no package.

## The selftests

`tools/selftests.py` used to find tests only in `tools/`. It now also runs
`python/*.py --selftest` and, for every module in `python/cov/` that has
one, `python -m cov.NAME --selftest` with `python/` on the path. The
launchers do not mention the flag, so no test runs twice. The count rose
from 23 to 24: the six tools' selftests now run from the package, and the
wheel builder's is new. `cov.blocks` made it 25. `cov.gpio` and
`tools/gpiocheck.py`, for image 0.6.14, add two more, and `cov.dac` one.

## Blocks from C

`cov.blocks` gives Python code the converter's blocks as they arrive, read
off the link in C:

```python
from cov import blocks
with blocks.Reader(rate=100000, seconds=5) as r:
    for got in r:                   # Received(seq, t_ns, block), in order
        values = got.block.channel(0)
for line in r.lines():              # one verdict per run
    print(line)
```

`cov blocks run --rate HZ --seconds S` does the same, and prints covlink's
lines, the verdict, and what this side cost. `covlink acq --blocks -` does
the reading: it keeps the link fed, checks every frame, numbers every
block, and hands each block over a pipe
([`../host/covlink.md`](../host/covlink.md), "Blocks for another
process"). This side decodes each block, counts it by number, and checks
each sample against the test triangle where `cov dac start` or `--drive-a0`
has put it on the pin at the run's pace, unless told `--no-shape`. It judges
each run with `cov.acqstream`'s `verdict()`, the function that judges live
runs and recordings, so a run judged here reads like one judged there,
with `reader=pipe`. So the part that touches the hardware is C, and
everything after it is Python.

On the board this was lossless with every sample checked, from 10 kHz to
550 kHz, and the median delay from covlink seeing a block to Python taking
it was 0.30 to 0.71 ms. `t_ns` is when covlink saw the block, on the clock
`time.monotonic_ns()` reads, so a consumer can measure its own delay.

**A slow consumer falls behind and catches up.** covlink keeps blocks the
pipe cannot take in a queue of its own, 32 MiB unless `--queue-mib` says
otherwise. A consumer that spent 600 microseconds on each block at
100 kHz, where a block comes every 480, fell behind for 20 s, with up to
1362 KiB waiting in covlink's queue beyond the 1 MiB pipe. It then took
every block, the longest wait 5.5 s. Past the queue covlink drops blocks, and
the verdict counts them twice over: `missing=N`, as for any block not
received, and `queue_dropped=N`, the number covlink says it dropped. With
a 1 MiB queue the same consumer lost 5822 blocks in 30 s, the same number
in both, while covlink's verdict on the link was `LOSSLESS` and the MCU
dropped none. A slow consumer loses only its own blocks, and says how many.

covlink runs in a session of its own. A Ctrl-C at the terminal reaches
the Python process alone, which sends covlink the one interrupt that ends
the run; covlink still hands over what it has queued, the stop record
included. A second interrupt would make it give that up.

## Not yet

- The `call` / `notify` / `provide` compatibility shim in
  [`PLAN.md`](../../PLAN.md).

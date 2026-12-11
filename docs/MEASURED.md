# Measured

Dated entries, newest first. Each says what was run, on what, with which
command, and what came back. `STATUS.md` rows point here; a claim with no
entry here is not a claim this project makes.

Every entry names its board, or `none` for host-only work.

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

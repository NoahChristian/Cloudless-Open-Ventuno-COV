#!/usr/bin/env python3
"""Read the microcontroller's whole flash back over SWD, with the board's own OpenOCD.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/mcuread.py --out DIR

The Phase 1 backup of the MCU (microcontroller unit) on the Ventuno Q. The
stock image already drives Serial Wire Debug (SWD) from Linux: Arduino's
bootloader burn and sketch upload run `/opt/openocd/bin/openocd` with
`/opt/openocd/openocd_gpiod.cfg`, which bit-bangs SWD on GPIO chip 2 with
line 78 as the MCU reset. This uses that same OpenOCD and that same file,
with a read in place of a write, so it needs nothing installed and no root
(user `arduino` is in the `gpiod` group, as the stock burn service relies on).

What it does to the MCU: assert reset, connect, halt, read every flash bank
and the flash controller's registers, reset. Nothing is written. The MCU is
stopped for the duration and restarts from reset afterwards, the same reset
the stock router service applies whenever it stops.

The images are written to /dev/shm on the board, so the stock storage is not
touched, hashed there, copied here, hashed again, and deleted on the board.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
import tempfile
import time

OPENOCD = "/opt/openocd/bin/openocd"
CFG = "/opt/openocd/openocd_gpiod.cfg"
REMOTE = "/dev/shm/mcuread"

# The stock flash scripts' reset settings, then a read in place of the write.
# A command's output in a script file is its result, not printed, so each
# one whose output is the record is wrapped in `echo [capture ...]`.
READ_TCL = """\
reset_config srst_only srst_nogate srst_push_pull connect_assert_srst
init
reset halt
echo "== flash banks"
echo [capture {flash banks}]
set i 0
foreach b [flash list] {
    echo "== flash info $i"
    echo [capture "flash info $i"]
    flash read_bank $i %(remote)s/bank$i.bin
    incr i
}
echo "== FLASH registers at 0x40022000"
echo [capture {mdw 0x40022000 64}]
reset
shutdown
""" % {"remote": REMOTE}


def adb(base, *args, check=True):
    p = subprocess.run(base + list(args), capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    if check and p.returncode != 0:
        sys.exit("mcuread: adb %s failed (%d): %s"
                 % (args[0], p.returncode, (p.stdout + p.stderr).strip()))
    return p.stdout + p.stderr


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", required=True, help="folder for the images, outside the repo")
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial")
    a = ap.parse_args()
    base = [a.adb] + (["-s", a.serial] if a.serial else [])
    os.makedirs(a.out, exist_ok=True)

    tmp = tempfile.mkdtemp(prefix="mcuread-")
    script = os.path.join(tmp, "read.tcl")
    with open(script, "w", encoding="utf-8", newline="\n") as f:
        f.write(READ_TCL)
    adb(base, "shell", "rm -rf %s && mkdir -p %s" % (REMOTE, REMOTE))
    adb(base, "push", script, REMOTE + "/read.tcl")

    started = time.strftime("%Y-%m-%d %H:%M:%S%z")
    log = adb(base, "shell", "%s -f %s -f %s/read.tcl 2>&1; echo rc=$?"
              % (OPENOCD, CFG, REMOTE), check=False)
    with open(os.path.join(a.out, "openocd.log"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# %s\n# %s -f %s -f read.tcl\n%s" % (started, OPENOCD, CFG, log))
    with open(os.path.join(a.out, "read.tcl"), "w", encoding="utf-8", newline="\n") as f:
        f.write(READ_TCL)
    print(log.rstrip())
    if not log.strip().endswith("rc=0"):
        print("mcuread: OpenOCD failed; its log is in %s" % a.out, file=sys.stderr)
        return 1

    names = adb(base, "shell", "cd %s && ls bank*.bin" % REMOTE, check=False).split()
    if not names:
        print("mcuread: OpenOCD exited 0 but wrote no bank image", file=sys.stderr)
        return 1
    board_sums = dict(
        (n, h) for h, n in (line.split() for line in adb(
            base, "shell", "cd %s && sha256sum bank*.bin" % REMOTE).splitlines()))
    failed = False
    with open(os.path.join(a.out, "SHA256SUMS"), "w", encoding="utf-8", newline="\n") as sums:
        for n in names:
            dest = os.path.join(a.out, n)
            adb(base, "pull", "%s/%s" % (REMOTE, n), dest)
            with open(dest, "rb") as f:
                data = f.read()
            here = hashlib.sha256(data).hexdigest()
            ok = here == board_sums.get(n)
            failed |= not ok
            erased = data.count(0xFF) * 100.0 / max(len(data), 1)
            print("%s  %d bytes  %s  %s  %.1f%% erased (0xFF)"
                  % (n, len(data), here, "ok" if ok else "HASH DIFFERS FROM THE BOARD'S",
                     erased))
            sums.write("%s  %s\n" % (here, n))
    adb(base, "shell", "rm -rf %s" % REMOTE, check=False)
    if re.search(r"(?i)protect|rdp", log):
        print("mcuread: the log mentions protection; read it before trusting the images")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

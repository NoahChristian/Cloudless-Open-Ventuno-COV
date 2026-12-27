#!/usr/bin/env python3
"""Cross-compile bench/kernels.c and time it on each CPU core of a board.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/kernelbench.py                         every core, -O2
    python tools/kernelbench.py --wsl Ubuntu-22.04      compiler inside WSL
    python tools/kernelbench.py --cpus 0,4,7 --iters 2000 --out run.txt
    python tools/kernelbench.py --cflags "-O3 -mcpu=cortex-a78"

The Phase 1 CPU baseline in docs/PLAN.md. The stock Ventuno Q image has no
compiler, and installing one would make it no longer the stock image, so
the kernels are cross-compiled here into one static binary, copied to a
temporary folder on the board, run, and deleted. Nothing is installed and no
root is needed.

`--cc` is an aarch64 Linux gcc (default `aarch64-linux-gnu-gcc`). On
Windows, `--wsl DISTRO` runs it inside Windows Subsystem for Linux (WSL)
and translates the paths.

Before timing, it records what changes the answer: the compiler version, the
flags, each core's part number, frequency limits and governor. The cores
are not all the same type, so each is timed separately and no single "CPU"
number is reported.
"""
import argparse
import os
import subprocess
import sys
import tempfile
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = ["bench/kernels.c", "shared/dspref.c", "shared/dspref_selftest.c"]
REMOTE = "/tmp/cov-kernelbench"
BASE_FLAGS = "-std=c11 -Wall -Wextra -Werror -static"


def wsl_path(p):
    p = os.path.abspath(p)
    return "/mnt/%s%s" % (p[0].lower(), p[2:].replace("\\", "/"))


def adb(base, *args, check=True):
    p = subprocess.run(base + list(args), capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    if check and p.returncode != 0:
        sys.exit("kernelbench: adb %s failed (%d): %s"
                 % (args[0], p.returncode, (p.stdout + p.stderr).strip()))
    return p.stdout


def build(a, out):
    path = wsl_path if a.wsl else os.path.abspath
    flags = "%s %s" % (BASE_FLAGS, a.cflags)
    argv = ([a.cc] + flags.split() + ["-I" + path(os.path.join(REPO, "shared")),
            '-DBENCH_CFLAGS="%s"' % flags]
            + [path(os.path.join(REPO, s)) for s in SOURCES]
            + ["-lm", "-o", path(out)])
    if a.wsl:
        argv = ["wsl", "-d", a.wsl, "-e"] + argv
    p = subprocess.run(argv, capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if p.returncode != 0:
        sys.exit("kernelbench: build failed:\n%s\n%s" % (" ".join(argv), p.stdout + p.stderr))
    ver = subprocess.run((["wsl", "-d", a.wsl, "-e"] if a.wsl else []) + [a.cc, "--version"],
                         capture_output=True, text=True).stdout.splitlines()
    return flags, ver[0] if ver else "(unknown)"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial")
    ap.add_argument("--cc", default="aarch64-linux-gnu-gcc")
    ap.add_argument("--wsl", help="run --cc inside this WSL distribution")
    ap.add_argument("--cpus", help="comma-separated core numbers; default all online")
    ap.add_argument("--iters", type=int, default=1000)
    ap.add_argument("--cflags", default="-O2")
    ap.add_argument("--out", help="also write the report to this file")
    a = ap.parse_args()
    base = [a.adb] + (["-s", a.serial] if a.serial else [])
    lines = []

    def emit(s=""):
        print(s, flush=True)
        lines.append(s)

    tmp = tempfile.mkdtemp(prefix="kernelbench-")
    exe = os.path.join(tmp, "kernels")
    flags, cc_version = build(a, exe)
    adb(base, "shell", "rm -rf %s && mkdir -p %s" % (REMOTE, REMOTE))
    adb(base, "push", exe, REMOTE + "/kernels")
    adb(base, "shell", "chmod 755 %s/kernels" % REMOTE)

    emit("kernelbench %s" % time.strftime("%Y-%m-%d %H:%M:%S%z"))
    emit("board: " + adb(base, "shell", "cat /proc/device-tree/model").strip("\x00\n "))
    emit("kernel: " + adb(base, "shell", "uname -r").strip())
    emit("compiler: %s (cross, static)" % cc_version)
    emit("cflags: " + flags)
    online = adb(base, "shell", "cat /sys/devices/system/cpu/online").strip()
    emit("online cores: " + online)
    per_core = (
        "for c in /sys/devices/system/cpu/cpu[0-9]*; do n=${c##*cpu}; "
        "part=$(awk -v n=$n '/^processor/{p=$3} /^CPU part/{if(p==n)print $4}' /proc/cpuinfo); "
        "f=$c/cpufreq; echo \"core $n part=$part "
        "min_khz=$(cat $f/cpuinfo_min_freq 2>/dev/null) "
        "max_khz=$(cat $f/cpuinfo_max_freq 2>/dev/null) "
        "cur_khz=$(cat $f/scaling_cur_freq 2>/dev/null) "
        "governor=$(cat $f/scaling_governor 2>/dev/null)\"; done")
    for line in adb(base, "shell", per_core).splitlines():
        emit(line)

    if a.cpus:
        cpus = [int(c) for c in a.cpus.split(",")]
    else:
        cpus = []
        for part in online.split(","):
            lo, _, hi = part.partition("-")
            cpus += list(range(int(lo), int(hi or lo) + 1))

    failed = False
    for c in cpus:
        emit()
        out = adb(base, "shell", "%s/kernels --cpu %d --iters %d 2>&1; echo rc=$?"
                  % (REMOTE, c, a.iters), check=False)
        for line in out.splitlines():
            emit(line)
        if not out.strip().endswith("rc=0"):
            failed = True

    adb(base, "shell", "rm -rf %s" % REMOTE, check=False)
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(lines) + "\n")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

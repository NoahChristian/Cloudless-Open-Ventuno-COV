#!/usr/bin/env python3
"""Build host/covlink with a Linux C compiler, run its selftests, and read its
recording back with cov.linkcap and its blocks stream with cov.blocks.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/test_host_c.py
    python tools/test_host_c.py --wsl Ubuntu       on Windows, pick the distribution

Four runs, one line each:

    covlink builds      every host/ source and the shared/ ones it uses,
                        warnings as errors
    covlink selftest    the start reply of each image generation, linkhost
                        against a scripted transport, usbfs against a
                        made-up sysfs tree; must end RESULT pass
    recording, C to Py  the C side's scripted session (lh_selftest_capture),
                        read by cov.linkcap, must be exactly the transfers and
                        frames the script sent: the two ends of the recording
                        format checked against each other
    blocks, C to Py     the stream covlink --blocks writes, from a fixed set
                        of records (--selftest-blocks), read by cov.blocks:
                        the two ends of that format, checked the same way

covlink reads the link through Linux's usbfs, so it builds only for Linux.
On Linux the compiler is $CC, or the first of gcc, cc, clang on PATH. On
Windows it is built and run inside Windows Subsystem for Linux (WSL) with
`wsl -e gcc`. NO LINUX COMPILER IS A FAILURE, NOT A SKIP, as in
test_shared_c.py: a run that compiled nothing proved nothing about the C.
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "python"))
from cov import blocks  # noqa: E402
from cov import linkcap  # noqa: E402
from cov import linkframe  # noqa: E402

SOURCES = ["host/covlink.c", "host/linkhost.c", "host/linkhost_selftest.c", "host/usbfs.c",
           "shared/linkframe.c", "shared/linkstream.c", "shared/acq.c"]
CFLAGS = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-O2"]
TIMEOUT_S = 180


def wsl_path(p):
    p = os.path.abspath(p)
    return "/mnt/%s%s" % (p[0].lower(), p[2:].replace("\\", "/"))


class Runner(object):
    """Runs commands where a Linux compiler is: here, or inside WSL."""

    def __init__(self, wsl):
        self.wsl = wsl
        self.path = wsl_path if wsl is not None else os.path.abspath

    def argv(self, argv):
        if self.wsl is None:
            return argv
        return ["wsl"] + (["-d", self.wsl] if self.wsl else []) + ["-e"] + argv

    def run(self, argv):
        try:
            p = subprocess.run(self.argv(argv), stdin=subprocess.DEVNULL, capture_output=True,
                               text=True, timeout=TIMEOUT_S, cwd=REPO)
            return p.returncode, p.stdout + p.stderr
        except subprocess.TimeoutExpired:
            return "timeout", ""
        except OSError as e:
            return "could not start: %s" % e, ""


def find_runner(wsl):
    if sys.platform == "win32":
        if shutil.which("wsl") is None:
            return None, None
        r = Runner(wsl or "")
        rc, out = r.run(["sh", "-c", "command -v gcc || command -v cc || command -v clang"])
        return (r, out.strip().splitlines()[-1]) if rc == 0 and out.strip() else (None, None)
    cc = os.environ.get("CC")
    if cc:
        return (Runner(None), cc) if shutil.which(cc) or os.path.isfile(cc) else (None, None)
    for name in ("gcc", "cc", "clang"):
        if shutil.which(name):
            return Runner(None), shutil.which(name)
    return None, None


def show(out):
    for line in out.strip().splitlines()[-25:]:
        print("      | " + line)


def expected():
    """The transfers lh_selftest_capture() sends, as linkcap returns them."""
    req = linkframe.encode(0x83, b"\x03\x01abc")
    rep = linkframe.encode(0x04, b"\x03\x01\x00abc")
    c0 = linkframe.encode(0x05, b"\x03" + struct.pack("<I", 0) + b"zero")
    c1 = linkframe.encode(0x05, b"\x03" + struct.pack("<I", 1) + b"one")
    c3 = linkframe.encode(0x05, b"\x03" + struct.pack("<I", 3) + b"three")
    return [(True, req), (False, rep), (False, c0 + c1[:7]), (False, c1[7:]), (False, c3),
            (False, b"")]


def compare_recording(path):
    """Problems, one string each."""
    try:
        with open(path, "rb") as f:
            recs = list(linkcap.records(f.read()))
    except (OSError, linkcap.CapError) as e:
        return ["the recording could not be read: %s" % e]
    problems = []
    want = expected()
    got = [(o, d) for o, _t, d in recs]
    if got != want:
        problems.append("transfers differ: got %d, want %d; first difference at %s" % (
            len(got), len(want),
            next((i for i, (g, w) in enumerate(zip(got, want)) if g != w), min(len(got), len(want)))))
    times = [t for _o, t, _d in recs]
    if not times or times[0] != 1000000000 or any(b <= a for a, b in zip(times, times[1:])):
        problems.append("times are not the script's clock, strictly increasing: %r" % times)
    frames = [(o, ty, p) for o, _t, ty, p in linkcap.Frames(iter(recs))]
    if [ty for _o, ty, _p in frames] != [0x83, 0x04, 0x05, 0x05, 0x05]:
        problems.append("frames differ: %r" % [(o, hex(ty)) for o, ty, _p in frames])
    return problems


def expected_blocks():
    """The records blk_selftest() writes: 1000 blocks through a ring that
    holds about 5 of them, then a burst with nothing delivered, of which the
    ring keeps 5 and drops 6, and a stop record that says so."""
    u32 = lambda v: struct.pack("<I", v)  # noqa: E731
    want = [(blocks.BLOCK, 5, u32(6) + b"early"),
            (blocks.START, 6, u32(48000) + bytes(range(0x10, 0x10 + 18)))]
    want += [(blocks.BLOCK, 7 + i, u32(7 + i) + b"block") for i in range(1000)]
    want.append((blocks.BLOCK, 0x0102030405060708, u32(0xFFFFFFFF)))
    want += [(blocks.BLOCK, 5000 + i, u32(5000 + i) + b"x") for i in range(4)]
    want.append((blocks.STOP, 9, bytes(range(0x40, 0x40 + 49)) + u32(6)))
    return want


def compare_blocks(path):
    """Problems, one string each, against the records blk_selftest() writes."""
    want = expected_blocks()
    try:
        with open(path, "rb") as f:
            data = f.read()
        got = list(blocks.records(iter([data, b""]).__next__))
    except (OSError, blocks.BlocksError) as e:
        return ["the blocks stream could not be read: %s" % e]
    if got == want:
        return []
    return ["records differ: got %d, want %d; first difference at %s" % (
        len(got), len(want),
        next((i for i, (g, w) in enumerate(zip(got, want)) if g != w), min(len(got), len(want))))]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--wsl", help="WSL distribution on Windows (default: WSL's default)")
    a = ap.parse_args()
    runner, cc = find_runner(a.wsl)
    if runner is None:
        print("FAIL  no Linux C compiler: on Linux set CC or put gcc, cc or clang on PATH; "
              "on Windows install one in WSL. Nothing was compiled, so nothing was proved.")
        return 1
    print("using %s%s" % (cc, " (WSL)" if runner.wsl is not None else ""))
    failed = 0
    tmp = tempfile.mkdtemp(prefix="host-c-")
    try:
        exe = os.path.join(tmp, "covlink")
        rc, out = runner.run([cc] + CFLAGS + ["-I" + runner.path(os.path.join(REPO, "shared")),
                                              "-I" + runner.path(os.path.join(REPO, "host"))]
                             + [runner.path(os.path.join(REPO, s)) for s in SOURCES]
                             + ["-o", runner.path(exe)])
        print("%s  covlink builds" % ("pass" if rc == 0 else "FAIL"))
        if rc != 0:
            show(out)
            print("3 of 4 not run: nothing to run")
            return 1

        rc, out = runner.run([runner.path(exe), "--selftest"])
        lines = out.strip().splitlines()
        ok = rc == 0 and lines and lines[-1].strip() == "RESULT pass"
        print("%s  covlink selftest" % ("pass" if ok else "FAIL"))
        if not ok:
            show(out)
            failed += 1

        cap = os.path.join(tmp, "scripted.cap")
        rc, out = runner.run([runner.path(exe), "--selftest-capture", runner.path(cap)])
        problems = ["the scripted session did not run as scripted (exit %s)" % rc] if rc != 0 \
            else compare_recording(cap)
        print("%s  recording, C to Python" % ("pass" if not problems else "FAIL"))
        for p in problems:
            print("      | " + p)
        failed += bool(problems)

        blk = os.path.join(tmp, "selftest.blk")
        rc, out = runner.run([runner.path(exe), "--selftest-blocks", runner.path(blk)])
        problems = ["the blocks selftest did not run (exit %s)" % rc] if rc != 0 \
            else compare_blocks(blk)
        print("%s  blocks, C to Python" % ("pass" if not problems else "FAIL"))
        for p in problems:
            print("      | " + p)
        failed += bool(problems)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("%d of 4 failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

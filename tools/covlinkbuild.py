#!/usr/bin/env python3
"""Cross-compile host/covlink for the board and, with --push, copy it there.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/covlinkbuild.py --wsl Ubuntu-22.04             build only
    python tools/covlinkbuild.py --wsl Ubuntu-22.04 --push      and copy it over

One static aarch64 binary, built the way tools/kernelbench.py builds its
kernels: the board's image has no compiler, and one static file needs
nothing installed there. `--cc` is an aarch64 Linux gcc (default
`aarch64-linux-gnu-gcc`); on Windows, `--wsl DISTRO` runs it inside Windows
Subsystem for Linux (WSL).

--push copies it to /tmp/cov-host/covlink on the board, then compares the
board's SHA-256 of it with this machine's, so a run is never made with a
binary other than the one just built. Run it there as user arduino, who
reaches the link through the plugdev rule in board/udev (Phase 4):

    /tmp/cov-host/covlink acq --rate 400000 --seconds 5 --record /tmp/cov-host/run.cap

The binary goes to build/covlink in the repository (ignored), or --out.

--dynamic links glibc dynamically instead, into build/covlink-dynamic: the
form the `cov` wheel carries, so the wheel holds no part of glibc. The
board's glibc is newer than the cross-compiler's, which is the direction
glibc keeps compatible.
"""
import argparse
import hashlib
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = ["host/covlink.c", "host/linkhost.c", "host/linkhost_selftest.c", "host/usbfs.c",
           "shared/linkframe.c", "shared/linkstream.c", "shared/acq.c"]
FLAGS = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-static"]
REMOTE_DIR = "/tmp/cov-host"


def wsl_path(p):
    p = os.path.abspath(p)
    return "/mnt/%s%s" % (p[0].lower(), p[2:].replace("\\", "/"))


def run(argv):
    p = subprocess.run(argv, capture_output=True, text=True, stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout + p.stderr


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--cc", default="aarch64-linux-gnu-gcc")
    ap.add_argument("--wsl", help="run --cc inside this WSL distribution")
    ap.add_argument("--out", help="default build/covlink, or build/covlink-dynamic")
    ap.add_argument("--dynamic", action="store_true",
                    help="link glibc dynamically, as the wheel requires (python/covwheel.py)")
    ap.add_argument("--push", action="store_true", help="copy it to the board with adb")
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial")
    a = ap.parse_args()
    if a.out is None:
        a.out = os.path.join(REPO, "build", "covlink-dynamic" if a.dynamic else "covlink")
    flags = [f for f in FLAGS if not (a.dynamic and f == "-static")]

    path = wsl_path if a.wsl else os.path.abspath
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    argv = ([a.cc] + flags + ["-I" + path(os.path.join(REPO, "shared")),
                              "-I" + path(os.path.join(REPO, "host"))]
            + [path(os.path.join(REPO, s)) for s in SOURCES] + ["-o", path(a.out)])
    pre = ["wsl", "-d", a.wsl, "-e"] if a.wsl else []
    rc, out = run(pre + argv)
    if rc != 0:
        print("covlinkbuild: build failed:\n%s\n%s" % (" ".join(argv), out))
        return 1
    _, ver = run(pre + [a.cc, "--version"])
    with open(a.out, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    print("compiler: %s" % (ver.splitlines()[0] if ver.strip() else "(unknown)"))
    print("flags: %s" % " ".join(flags))
    print("built: %s sha256=%s" % (a.out, digest))
    if not a.push:
        return 0

    base = [a.adb] + (["-s", a.serial] if a.serial else [])
    remote = REMOTE_DIR + "/covlink"
    for step in (["shell", "mkdir -p %s" % REMOTE_DIR], ["push", a.out, remote],
                 ["shell", "chmod 755 %s" % remote]):
        rc, out = run(base + step)
        if rc != 0:
            print("covlinkbuild: adb %s failed: %s" % (step[0], out.strip()))
            return 1
    rc, out = run(base + ["shell", "sha256sum %s" % remote])
    board = out.split()[0] if rc == 0 and out.strip() else "(none)"
    if board != digest:
        print("covlinkbuild: the board's copy has sha256=%s, not the one built" % board)
        return 1
    print("pushed: %s on the board, sha256 matches" % remote)
    return 0


if __name__ == "__main__":
    sys.exit(main())

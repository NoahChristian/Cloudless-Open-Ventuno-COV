# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Run covlink, the link reader in C (host/covlink.c), from this package.

    cov covlink acq --rate 400000 --seconds 5 --record run.cap
    cov covlink stream --count 20000 --size 1011
    cov covlink --where             the program that would run, and exit

The wheel built for 64-bit Arm Linux carries it as cov/bin/covlink, linked
dynamically against the system's C library. The environment variable
COVLINK names another one; failing both, the first `covlink` on PATH runs.
Its arguments, output and exit status are covlink's own.
"""
import os
import shutil
import subprocess
import sys

BUNDLED = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bin", "covlink")


def path():
    """The covlink this package would run, or None."""
    env = os.environ.get("COVLINK")
    if env:
        return env if os.access(env, os.X_OK) else None
    if os.access(BUNDLED, os.X_OK):
        return BUNDLED
    return shutil.which("covlink")


def main():
    args = sys.argv[1:]
    exe = path()
    if args[:1] == ["--where"]:
        print(exe or "none")
        return 0 if exe else 1
    if exe is None:
        sys.stderr.write("cov covlink: no covlink here. The aarch64 wheel carries one; "
                         "elsewhere build it with tools/covlinkbuild.py and set COVLINK.\n")
        return 1
    if os.name == "posix":
        os.execv(exe, [exe] + args)     # covlink's own signals and exit status
    return subprocess.call([exe] + args)


if __name__ == "__main__":
    sys.exit(main())

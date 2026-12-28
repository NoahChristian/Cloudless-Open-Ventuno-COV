#!/usr/bin/env python3
"""Run the board duties' own selftest, then break the code and require it to fail.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/test_board_duties.py

Runs mcu/duties/tests/run.sh, which needs a POSIX shell and a C compiler named
`cc`. Where there is no shell, as on Windows, it says so and fails: a test that
could not run has not passed.
"""
import os
import shutil
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    missing = [t for t in ("sh", "cc") if shutil.which(t) is None]
    if missing:
        print("FAIL  not run: no %s on PATH" % " or ".join(missing))
        return 1
    return subprocess.run(["sh", os.path.join(REPO, "mcu", "duties", "tests", "run.sh")]).returncode


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Run every host test this tree has, and say which ran.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/selftests.py

No board, no toolchain, standard library only. Continuous integration runs
exactly this, so a local pass and a pass there are the same list.

THE LIST IS DISCOVERED, NOT WRITTEN DOWN. Every tools/*.py and python/*.py
that mentions `--selftest` is run with it, every module of the package in
python/cov that mentions it is run as `python -m cov.NAME --selftest`, and
every tools/test_*.py is run bare. A new tool with a selftest joins without
anyone editing this file. The commands in EXTRA are the ones QUICKSTART.md
lists that take a subcommand rather than the flag, and those have to be
named.

ONE LINE PER TEST, PASSES INCLUDED. The passes are what show a test ran.

A FLOOR ON THE COUNT. Discovery that quietly found fewer files - a renamed
flag, a moved directory - would report clean about less than it did before.
MIN_RUNS is the count on the day this was written, and a run below it fails.
Raise it when tests are added; lower it only by deleting a test on purpose.

Each test gets stdin closed. A command that reads stdin with nothing on it
blocks forever with no output, and in continuous integration that is a job
that hangs until the platform kills it.
"""

import glob
import os
import subprocess
import sys
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)
PYTHON = os.path.join(REPO, "python")
SELF = os.path.basename(__file__)

EXTRA = [
    ["vendorcheck.py"],
    ["ledgercheck.py"],
]

MIN_RUNS = 29
TIMEOUT_S = 300


def mentions_selftest(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return "--selftest" in f.read()


def discover():
    """(label, arguments after the interpreter) for every test found."""
    runs = []
    for path in sorted(glob.glob(os.path.join(TOOLS, "*.py"))):
        name = os.path.basename(path)
        if name == SELF:
            continue
        if name.startswith("test_"):
            runs.append((name, [path]))
        elif mentions_selftest(path):
            runs.append((name + " --selftest", [path, "--selftest"]))
    for path in sorted(glob.glob(os.path.join(PYTHON, "*.py"))):
        if mentions_selftest(path):
            runs.append((os.path.basename(path) + " --selftest", [path, "--selftest"]))
    for path in sorted(glob.glob(os.path.join(PYTHON, "cov", "*.py"))):
        module = "cov." + os.path.splitext(os.path.basename(path))[0]
        if mentions_selftest(path):
            runs.append((module + " --selftest", ["-m", module, "--selftest"]))
    for argv in EXTRA:
        runs.append((" ".join(argv), [os.path.join(TOOLS, argv[0])] + argv[1:]))
    return runs


def main():
    runs = discover()
    failed = []
    # The package's modules import each other as cov.NAME, from this checkout.
    env = dict(os.environ)
    env["PYTHONPATH"] = PYTHON + (os.pathsep + env["PYTHONPATH"] if env.get("PYTHONPATH") else "")
    for label, args in runs:
        start = time.monotonic()
        try:
            p = subprocess.run([sys.executable] + args, cwd=REPO, env=env,
                               stdin=subprocess.DEVNULL,
                               capture_output=True, text=True,
                               timeout=TIMEOUT_S)
            rc, out = p.returncode, p.stdout + p.stderr
        except subprocess.TimeoutExpired as e:
            rc = "timeout after %d s" % TIMEOUT_S
            out = (e.stdout or "") if isinstance(e.stdout, str) else ""
        took = time.monotonic() - start
        if rc == 0:
            print("pass  %-32s %5.1f s" % (label, took))
        else:
            print("FAIL  %-32s %5.1f s  exit %s" % (label, took, rc))
            for line in out.strip().splitlines()[-20:]:
                print("      | " + line)
            failed.append(label)
        sys.stdout.flush()

    # What is still believed rather than measured, on every run. Loud, never
    # a failure: see tools/linkgaps.py.
    print()
    subprocess.run([sys.executable, os.path.join(TOOLS, "linkgaps.py"),
                    "--quiet"], cwd=REPO, stdin=subprocess.DEVNULL)

    print()
    print("%d run, %d failed" % (len(runs), len(failed)))
    if len(runs) < MIN_RUNS:
        print("FAIL  %d run, below the floor of %d: a test went missing"
              % (len(runs), MIN_RUNS))
        return 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

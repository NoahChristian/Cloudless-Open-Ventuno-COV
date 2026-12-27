#!/usr/bin/env python3
"""Build and run the shared C libraries' selftests, and the whoami corpus.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/test_shared_c.py           build, run, compare
    python tools/test_shared_c.py --write   also rewrite the committed vectors
                                            from the C output, after a
                                            deliberate format change

Five runs, one line each:

    shared selftests   tests/host/main.c over every library in shared/,
                       built with the host C compiler, must print RESULT pass
    C vectors          the same binary's frame and block encodings must equal
                       tests/linkframe/vectors.txt and blocks.txt, which the
                       Python mirrors are tested against
    whoami corpus, C   the vendored reference parser against the corpus
    whoami emitter, C  the vendored emitter round-tripped through the parser
    whoami corpus, Py  the vendored Python reader against the same corpus

The compiler is $CC if set, otherwise the first of gcc, cc, clang on PATH.

NO COMPILER IS A FAILURE, NOT A SKIP. A run that compiled nothing has proved
nothing about the C, and reporting it as a pass is the false clean this tree
is built to refuse. On a Windows machine without a compiler on PATH, set CC
to one, for example an MSYS2 gcc.

Warnings are errors: the same sources are compiled for the microcontroller,
where a warning about a width or a sign is usually a real defect.
"""

import os
import shutil
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHARED = os.path.join(REPO, "shared")
SPEC = os.path.join(REPO, "vendor", "whoami-spec")
SPEC_C = os.path.join(SPEC, "ref", "c")

LIBS = ["linkframe", "linkverb", "linkpage", "linkstream", "linkstatus", "acq",
        "acqframe", "whoami_app", "dspref"]
EXTRA_SRC = [os.path.join(SHARED, "acq_synth.c"),
             os.path.join(SPEC_C, "whoami_core.c")]

CFLAGS = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-O1"]

# The host build supplies a placeholder that no firmware carries; the
# firmware's own token is defined by mcu/CMakeLists.txt (see
# shared/whoami_app.h).
TOKEN = '-DWHOAMI_APP_TOKEN="host-selftest"'

TIMEOUT_S = 120


def find_cc():
    cc = os.environ.get("CC")
    if cc:
        return cc if shutil.which(cc) or os.path.isfile(cc) else None
    for name in ("gcc", "cc", "clang"):
        path = shutil.which(name)
        if path:
            return path
    return None


def run(argv, cwd=None):
    try:
        p = subprocess.run(argv, cwd=cwd, stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, timeout=TIMEOUT_S)
        return p.returncode, p.stdout + p.stderr
    except subprocess.TimeoutExpired:
        return "timeout", ""
    except OSError as e:
        return "could not start: %s" % e, ""


def build(cc, sources, out, extra=(), libs=()):
    # Libraries after the sources: a linker that drops unreferenced
    # libraries, as Ubuntu's does by default, drops one named before them.
    argv = [cc] + CFLAGS + list(extra) + sources + list(libs) + ["-o", out]
    return run(argv)


def show(out):
    for line in out.strip().splitlines()[-25:]:
        print("      | " + line)


VECTOR_FILES = (("vectors", "vectors.txt"), ("blocks", "blocks.txt"))


def compare_vectors(exe, write):
    """Problems, one string each, comparing the C output to the committed
    files. With write, the committed files are replaced first."""
    if exe is None:
        return ["not compared: the selftest binary did not build or pass"]
    problems = []
    for arg, name in VECTOR_FILES:
        path = os.path.join(REPO, "tests", "linkframe", name)
        rc, out = run([exe, arg])
        if rc != 0 or not out.strip():
            problems.append("`%s` produced no output (exit %s)" % (arg, rc))
            continue
        if write:
            with open(path, "w", encoding="utf-8", newline="\n") as fh:
                fh.write(out)
        try:
            with open(path, encoding="utf-8", newline="") as fh:
                committed = fh.read()
        except OSError:
            problems.append("%s is missing" % name)
            continue
        if committed != out:
            problems.append("%s differs from what the C code emits now; "
                            "if the format changed on purpose, rerun with "
                            "--write" % name)
    return problems


def main():
    write = "--write" in sys.argv[1:]
    cc = find_cc()
    if cc is None:
        print("FAIL  no C compiler: set CC, or put gcc, cc or clang on PATH."
              " Nothing was compiled, so nothing was proved.")
        return 1
    print("using %s" % cc)

    failed = 0
    tmp = tempfile.mkdtemp(prefix="shared-c-")
    try:
        exe = os.path.join(tmp, "selftests.exe")
        sources = [os.path.join(REPO, "tests", "host", "main.c"),
                   os.path.join(REPO, "tests", "host", "vectors.c")]
        for lib in LIBS:
            sources.append(os.path.join(SHARED, lib + ".c"))
            sources.append(os.path.join(SHARED, lib + "_selftest.c"))
        sources += EXTRA_SRC
        rc, out = build(cc, sources, exe,
                        ["-I" + SHARED, "-I" + SPEC_C, TOKEN], ["-lm"])
        if rc == 0:
            rc, out = run([exe])
        lines = out.splitlines()
        ok = rc == 0 and lines and lines[-1].strip() == "RESULT pass"
        print("%s  shared selftests" % ("pass" if ok else "FAIL"))
        if not ok:
            show(out)
            failed += 1

        problems = compare_vectors(exe if ok else None, write)
        print("%s  C vectors match tests/linkframe/" %
              ("pass" if not problems else "FAIL"))
        for p in problems:
            print("      | " + p)
        failed += bool(problems)

        exe = os.path.join(tmp, "run_c.exe")
        rc, out = build(cc, [os.path.join(SPEC, "tests", "run_c.c"),
                             os.path.join(SPEC_C, "whoami_parse.c")], exe,
                        ["-Wno-error"])
        if rc == 0:
            rc, out = run([exe, os.path.join(SPEC, "tests", "corpus")])
        print("%s  whoami corpus, C" % ("pass" if rc == 0 else "FAIL"))
        if rc != 0:
            show(out)
            failed += 1

        exe = os.path.join(tmp, "run_c_emit.exe")
        rc, out = build(cc, [os.path.join(SPEC, "tests", "run_c_emit.c"),
                             os.path.join(SPEC_C, "whoami_core.c"),
                             os.path.join(SPEC_C, "whoami_parse.c")], exe)
        if rc == 0:
            rc, out = run([exe])
        print("%s  whoami emitter, C" % ("pass" if rc == 0 else "FAIL"))
        if rc != 0:
            show(out)
            failed += 1

        rc, out = run([sys.executable, "-I", "-B",
                       os.path.join(SPEC, "tests", "run_python.py")])
        print("%s  whoami corpus, Python" % ("pass" if rc == 0 else "FAIL"))
        if rc != 0:
            show(out)
            failed += 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print("%d of 5 failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

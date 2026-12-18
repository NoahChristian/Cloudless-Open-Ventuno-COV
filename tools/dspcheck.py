#!/usr/bin/env python3
"""Does the stock image run unsigned user code on the compute DSP?

SPDX-License-Identifier: MIT

    python tools/dspcheck.py --wsl Ubuntu-22.04 --hexagon-wsl Ubuntu
    python tools/dspcheck.py --out run.txt

The Phase 1 go or no-go in docs/PLAN.md for the Hexagon and neural
processing unit (NPU) work. It builds bench/dsp/covdsp_skel.c for the
compute digital signal processor (DSP) with upstream clang (`--hexagon-cc`,
which must list the Hexagon target) and bench/dsp/covdsp_probe.c with an
aarch64 Linux gcc (`--cc`). Neither is signed. On Windows, `--wsl` and
`--hexagon-wsl` run the two compilers inside Windows Subsystem for Linux
(WSL).

Both are copied to a temporary folder on the board and run twice as the
ordinary login user, with no root:

  * control: no unsigned request. The session is a signed one and the
    module must be refused, or the check is not testing what it claims;
  * unsigned: request an unsigned session, open the module, and compare its
    sum and checksum with the probe's own.

The answer is YES only when the control is refused and the unsigned run
passes. See docs/notes/bench/dsp.md, "What the check proves".
"""
import argparse
import os
import subprocess
import sys
import tempfile
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REMOTE = "/tmp/cov-dspcheck"
HEXAGON_ARCH = "-mv75"
HEXAGON_FLAGS = [
    "--target=hexagon", HEXAGON_ARCH, "-O2", "-fPIC", "-G0",
    "-fno-stack-protector", "-ffreestanding", "-nostdlib", "-shared",
    "-fuse-ld=lld", "-Wall", "-Wextra", "-Werror",
    "-Wl,--hash-style=sysv", "-Wl,-soname,libcovdsp_skel.so",
    # The DSP loader maps segments in 4 KiB pages and refused lld's default
    # layout with "Cannot protect segment 1".
    # See docs/notes/bench/dsp.md, "The segment layout the loader wants".
    "-Wl,-z,max-page-size=0x1000,-z,common-page-size=0x1000",
    "-Wl,--no-rosegment,-z,norelro,-z,separate-loadable-segments",
]
HOST_FLAGS = ["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"]
SEARCH = "%s;/usr/lib/dsp/cdsp;/usr/lib/dsp" % REMOTE


def wsl_path(p):
    p = os.path.abspath(p)
    return "/mnt/%s%s" % (p[0].lower(), p[2:].replace("\\", "/"))


def run(argv, what):
    p = subprocess.run(argv, capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if p.returncode != 0:
        sys.exit("dspcheck: %s failed:\n%s\n%s" % (what, " ".join(argv), p.stdout + p.stderr))
    return p.stdout


def compile_one(cc, distro, flags, source, out, libs=()):
    path = wsl_path if distro else os.path.abspath
    argv = [cc] + flags + [path(os.path.join(REPO, source)), "-o", path(out)] + list(libs)
    prefix = ["wsl", "-d", distro, "-e"] if distro else []
    run(prefix + argv, "build of " + source)
    ver = run(prefix + [cc, "--version"], cc + " --version").splitlines()
    return ver[0] if ver else "(unknown)"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial")
    ap.add_argument("--cc", default="aarch64-linux-gnu-gcc")
    ap.add_argument("--wsl", help="run --cc inside this WSL distribution")
    ap.add_argument("--hexagon-cc", default="clang")
    ap.add_argument("--hexagon-wsl", help="run --hexagon-cc inside this WSL distribution")
    ap.add_argument("--out", help="also write the report to this file")
    a = ap.parse_args()
    base = [a.adb] + (["-s", a.serial] if a.serial else [])
    lines = []

    def emit(s=""):
        print(s, flush=True)
        lines.append(s)

    def adb(*args, check=True):
        p = subprocess.run(base + list(args), capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        if check and p.returncode != 0:
            sys.exit("dspcheck: adb %s failed (%d): %s"
                     % (args[0], p.returncode, (p.stdout + p.stderr).strip()))
        return p.stdout

    tmp = tempfile.mkdtemp(prefix="dspcheck-")
    skel = os.path.join(tmp, "libcovdsp_skel.so")
    probe = os.path.join(tmp, "covdsp_probe")
    hex_ver = compile_one(a.hexagon_cc, a.hexagon_wsl, HEXAGON_FLAGS,
                          "bench/dsp/covdsp_skel.c", skel)
    host_ver = compile_one(a.cc, a.wsl, HOST_FLAGS, "bench/dsp/covdsp_probe.c", probe, ["-ldl"])

    adb("shell", "rm -rf %s && mkdir -p %s" % (REMOTE, REMOTE))
    adb("push", skel, REMOTE + "/libcovdsp_skel.so")
    adb("push", probe, REMOTE + "/covdsp_probe")
    adb("shell", "chmod 755 %s/covdsp_probe" % REMOTE)

    emit("dspcheck %s" % time.strftime("%Y-%m-%d %H:%M:%S%z"))
    emit("board: " + adb("shell", "cat /proc/device-tree/model").strip("\x00\n "))
    emit("kernel: " + adb("shell", "uname -r").strip())
    emit("user: " + adb("shell", "id").strip())
    emit("fastrpc package: " + adb("shell", "dpkg-query -W qcom-fastrpc1 2>&1").strip())
    emit("device: " + adb("shell", "ls -l /dev/fastrpc-cdsp").strip())
    emit("module compiler: %s, %s" % (hex_ver, " ".join(HEXAGON_FLAGS)))
    emit("probe compiler: %s, %s" % (host_ver, " ".join(HOST_FLAGS)))
    emit(adb("shell", "cd %s && sha256sum libcovdsp_skel.so covdsp_probe" % REMOTE).strip())

    results = {}
    for mode in ("default", "unsigned"):
        emit()
        since = adb("shell", "date '+%Y-%m-%d %H:%M:%S'").strip()
        out = adb("shell", "cd %s && DSP_LIBRARY_PATH='%s' ADSP_LIBRARY_PATH='%s' "
                  "./covdsp_probe %s 2>&1" % (REMOTE, SEARCH, SEARCH, mode), check=False)
        for line in out.splitlines():
            emit(line)
        # Why the library says it opened or refused: the session type it
        # created and any loader error. The login user reads the journal
        # through the adm group.
        log = adb("shell", "sleep 1; journalctl -t covdsp_probe --since '%s' --no-pager "
                  "-o cat 2>&1" % since, check=False)
        for line in log.splitlines():
            if any(k in line for k in ("Created user PD", "dynamic loading failed",
                                       "Unsigned PD enable", "fastrpc_shell")):
                emit("log: " + line.strip())
        results[mode] = next((l.split()[1] for l in out.splitlines()
                              if l.startswith("result ")), "ERROR")

    adb("shell", "rm -rf %s" % REMOTE, check=False)
    emit()
    if results["default"] != "REFUSED":
        verdict, rc = "INCONCLUSIVE: the control was not refused (%s)" % results["default"], 2
    elif results["unsigned"] == "PASS":
        verdict, rc = "YES: unsigned user code runs on the compute DSP", 0
    else:
        verdict, rc = "NO: the unsigned run ended %s" % results["unsigned"], 1
    emit("answer " + verdict)
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(lines) + "\n")
    return rc


if __name__ == "__main__":
    sys.exit(main())

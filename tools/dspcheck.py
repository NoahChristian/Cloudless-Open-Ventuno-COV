#!/usr/bin/env python3
"""Does the stock image run unsigned user code on the compute DSP?

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/dspcheck.py --wsl Ubuntu-22.04 --hexagon-wsl Ubuntu \\
        --qaic /home/USER/cov-qaic/build/qaic --qaic-wsl Ubuntu-22.04
    python tools/dspcheck.py --qaic QAIC --out run.txt

The Phase 1 go or no-go in docs/PLAN.md for the Hexagon and neural
processing unit (NPU) work. It generates the stub and skel of
bench/dsp/covdsp.idl with QAIC (`--qaic`, built by tools/qaicbuild.sh),
builds the module from the skel and bench/dsp/covdsp_imp.c for the compute
digital signal processor (DSP) with upstream clang (`--hexagon-cc`, which
must list the Hexagon target), and the probe from the stub and
bench/dsp/covdsp_probe.c with an aarch64 Linux gcc (`--cc`). Neither is
signed, and the module must import nothing. On Windows, `--wsl`,
`--hexagon-wsl` and `--qaic-wsl` run the three compilers inside Windows
Subsystem for Linux (WSL).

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

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import qaicgen  # noqa: E402  (QAIC generation and the two-step build)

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


def build(a, tmp):
    """Generate covdsp with QAIC and build both sides. Returns the paths of
    the module and the probe, and one report line per compiler."""
    qaic = qaicgen.Tool(a.qaic, a.qaic_wsl, "dspcheck")
    hexcc = qaicgen.Tool(a.hexagon_cc, a.hexagon_wsl, "dspcheck")
    cc = qaicgen.Tool(a.cc, a.wsl, "dspcheck")
    gen = os.path.join(tmp, "gen")
    qaic_ver, g = qaicgen.generate(qaic, os.path.join(REPO, "bench/dsp/covdsp.idl"), gen)
    skel = os.path.join(tmp, "libcovdsp_skel.so")
    probe = os.path.join(tmp, "covdsp_probe")
    qaicgen.build(hexcc, HEXAGON_FLAGS, [os.path.join(REPO, "bench/dsp/covdsp_imp.c")],
                  [g["skel"]], [gen, qaicgen.FASTRPC_INCLUDE, qaicgen.DSP_LIBC_INCLUDE],
                  qaicgen.SKEL_DEFINES, skel)
    imports = qaicgen.check_module(hexcc, skel, "covdsp", ())
    qaicgen.build(cc, HOST_FLAGS, [os.path.join(REPO, "bench/dsp/covdsp_probe.c"),
                                   qaicgen.REMOTE_DL],
                  [g["stub"]], [gen, qaicgen.FASTRPC_INCLUDE, qaicgen.COMMON],
                  qaicgen.HOST_DEFINES, probe, ["-ldl"])
    report = [
        "interface compiler: %s, commit %s" % (qaic_ver, qaicgen.pinned_commit()),
        "module compiler: %s, %s" % (hexcc.version(), " ".join(HEXAGON_FLAGS)),
        "module imports: %s" % (", ".join(sorted(imports)) or "none"),
        "probe compiler: %s, %s" % (cc.version(), " ".join(HOST_FLAGS)),
        "generated code: %s" % " ".join(qaicgen.GENERATED_FLAGS),
    ]
    return skel, probe, report


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial")
    ap.add_argument("--cc", default="aarch64-linux-gnu-gcc")
    ap.add_argument("--wsl", help="run --cc inside this WSL distribution")
    ap.add_argument("--hexagon-cc", default="clang")
    ap.add_argument("--hexagon-wsl", help="run --hexagon-cc inside this WSL distribution")
    ap.add_argument("--qaic", required=True, help="QAIC, built by tools/qaicbuild.sh")
    ap.add_argument("--qaic-wsl", help="run --qaic inside this WSL distribution")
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

    skel, probe, report = build(a, tempfile.mkdtemp(prefix="dspcheck-"))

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
    for line in report:
        emit(line)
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

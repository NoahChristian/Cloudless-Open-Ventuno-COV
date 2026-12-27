#!/usr/bin/env python3
"""Run the four reference kernels on each compute engine of the board.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/enginebench.py --wsl Ubuntu-22.04 --hexagon-wsl Ubuntu \\
        --cl-include <dir holding CL/cl.h> --hold 10 --out run.txt

Phase 8 in docs/PLAN.md. Builds, copies to the board and runs, as the login
user with no root:

  * cpu: bench/kernels.c, the Phase 1 reference, pinned to each --cpus core;
  * hvx: bench/hvx/, the compute digital signal processor (DSP), as dspref
    on its scalar core and as the Hexagon vector extensions (HVX) version,
    in an unsigned session;
  * gpu: bench/gpu/, the graphics processing unit (GPU) through OpenCL.

Every engine checks every output against dspref on the CPU before it times
anything, and prints bit_exact=yes or MISMATCH. With --hold, each kernel
also runs for that many seconds while the board's input power is read
(bench/power.h). See docs/notes/bench/engines.md, "Reading the report".

The DSP module is built with upstream clang (--hexagon-cc, listing the
Hexagon target), the Linux programs with an aarch64 gcc (--cc). The DSP
interface, bench/hvx/covhvx.idl, is generated with QAIC (--qaic, built by
tools/qaicbuild.sh; --qaic-wsl). The GPU program needs Khronos's OpenCL
headers at build time (--cl-include) and the board's libOpenCL.so.1 at run
time.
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

REMOTE = "/tmp/cov-engines"
SEARCH = "%s;/usr/lib/dsp/cdsp;/usr/lib/dsp" % REMOTE
ENGINES = ("cpu", "hvx", "gpu")

HEXAGON_FLAGS = [
    "--target=hexagon", "-mv75", "-mhvx", "-mhvx-length=128b",
    "-mhvx-ieee-fp", "-O2", "-fPIC", "-G0", "-fno-stack-protector",
    "-ffreestanding", "-fno-builtin", "-ffp-contract=off", "-nostdlib",
    "-nostdlibinc", "-ffunction-sections", "-fdata-sections",
    "-fvisibility=hidden", "-shared", "-fuse-ld=lld",
    "-Wall", "-Wextra", "-Werror",
    "-Wl,--hash-style=sysv", "-Wl,-soname,libcovhvx_skel.so",
    "-Wl,--gc-sections",
    # The layout the DSP loader accepts.
    # See docs/notes/bench/dsp.md, "The segment layout the loader wants".
    "-Wl,-z,max-page-size=0x1000,-z,common-page-size=0x1000",
    "-Wl,--no-rosegment,-z,norelro,-z,separate-loadable-segments",
]
# The only symbol the module may take from the DSP runtime: the compiler's
# unsigned division, which dspref's variable divisions call.
HEXAGON_IMPORTS_ALLOWED = {"__hexagon_udivsi3"}
# Contraction off on every build, so no compiler fuses the reference's
# multiply and add into one rounding.
HOST_FLAGS = ["-O2", "-Wall", "-Wextra", "-Werror", "-ffp-contract=off"]


def wsl_path(p):
    p = os.path.abspath(p)
    return "/mnt/%s%s" % (p[0].lower(), p[2:].replace("\\", "/"))


def run(argv, what):
    p = subprocess.run(argv, capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if p.returncode != 0:
        sys.exit("enginebench: %s failed:\n%s\n%s" % (what, " ".join(argv), p.stdout + p.stderr))
    return p.stdout


def compiler(cc, distro):
    """argv prefix, path mapper, and version line of a compiler."""
    prefix = ["wsl", "-d", distro, "-e"] if distro else []
    path = wsl_path if distro else os.path.abspath
    ver = run(prefix + [cc, "--version"], cc + " --version").splitlines()
    return prefix, path, ver[0] if ver else "(unknown)"


def build_hvx(a, tmp):
    """Generate covhvx with QAIC and build both sides. Returns the module,
    the Linux program, report lines, and the module's imports."""
    qaic = qaicgen.Tool(a.qaic, a.qaic_wsl, "enginebench")
    hexcc = qaicgen.Tool(a.hexagon_cc, a.hexagon_wsl, "enginebench")
    cc = qaicgen.Tool(a.cc, a.wsl, "enginebench")
    gen = os.path.join(tmp, "gen-hvx")
    qaic_ver, g = qaicgen.generate(qaic, os.path.join(REPO, "bench/hvx/covhvx.idl"), gen)
    dspref = os.path.join(REPO, "shared/dspref.c")
    skel = os.path.join(tmp, "libcovhvx_skel.so")
    qaicgen.build(hexcc, HEXAGON_FLAGS,
                  [os.path.join(REPO, "bench/hvx/covhvx_imp.c"), dspref], [g["skel"]],
                  [gen, os.path.join(REPO, "bench/hvx/include"), os.path.join(REPO, "shared"),
                   qaicgen.FASTRPC_INCLUDE, qaicgen.DSP_LIBC_INCLUDE],
                  qaicgen.SKEL_DEFINES, skel)
    imports = qaicgen.check_module(hexcc, skel, "covhvx", HEXAGON_IMPORTS_ALLOWED)
    exe = os.path.join(tmp, "covhvx_bench")
    qaicgen.build(cc, ["-std=c11", "-D_DEFAULT_SOURCE"] + HOST_FLAGS,
                  [os.path.join(REPO, "bench/hvx/covhvx_bench.c"), dspref, qaicgen.REMOTE_DL],
                  [g["stub"]],
                  [gen, os.path.join(REPO, "bench"), os.path.join(REPO, "shared"),
                   qaicgen.FASTRPC_INCLUDE, qaicgen.COMMON],
                  qaicgen.HOST_DEFINES, exe, ["-ldl", "-lm"])
    report = [
        "interface compiler: %s, commit %s" % (qaic_ver, qaicgen.pinned_commit()),
        "dsp compiler: %s, %s" % (hexcc.version(), " ".join(HEXAGON_FLAGS)),
        "generated code: %s" % " ".join(qaicgen.GENERATED_FLAGS),
    ]
    return skel, exe, report, imports


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial")
    ap.add_argument("--cc", default="aarch64-linux-gnu-gcc")
    ap.add_argument("--wsl", help="run --cc inside this WSL distribution")
    ap.add_argument("--hexagon-cc", default="clang")
    ap.add_argument("--hexagon-wsl", help="run --hexagon-cc inside this WSL distribution")
    ap.add_argument("--qaic", help="QAIC, built by tools/qaicbuild.sh (needed for hvx)")
    ap.add_argument("--qaic-wsl", help="run --qaic inside this WSL distribution")
    ap.add_argument("--cl-include", help="directory holding CL/cl.h (needed for gpu)")
    ap.add_argument("--engines", default=",".join(ENGINES))
    ap.add_argument("--cpus", default="2,4", help="cores for the cpu engine")
    ap.add_argument("--gpu-cpu", default="2",
                    help="core the gpu program is pinned to")
    ap.add_argument("--repeat", type=int, default=1,
                    help="run the dsp and gpu sections this many times")
    ap.add_argument("--iters", type=int, default=200)
    ap.add_argument("--reps", type=int, default=200)
    ap.add_argument("--hold", type=float, default=0.0,
                    help="seconds per kernel with power read; 0 skips power")
    ap.add_argument("--out", help="also write the report to this file")
    a = ap.parse_args()
    engines = [e for e in a.engines.split(",") if e]
    for e in engines:
        if e not in ENGINES:
            sys.exit("enginebench: unknown engine %r (have %s)" % (e, ", ".join(ENGINES)))
    if "gpu" in engines and not a.cl_include:
        sys.exit("enginebench: the gpu engine needs --cl-include")
    if "hvx" in engines and not a.qaic:
        sys.exit("enginebench: the hvx engine needs --qaic")
    base = [a.adb] + (["-s", a.serial] if a.serial else [])
    lines = []

    def emit(s=""):
        print(s, flush=True)
        lines.append(s)

    def adb(*args, check=True):
        p = subprocess.run(base + list(args), capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        if check and p.returncode != 0:
            sys.exit("enginebench: adb %s failed (%d): %s"
                     % (args[0], p.returncode, (p.stdout + p.stderr).strip()))
        return p.stdout

    tmp = tempfile.mkdtemp(prefix="enginebench-")
    host_pre, host_path, host_ver = compiler(a.cc, a.wsl)
    shared = ["-I" + host_path(os.path.join(REPO, d)) for d in ("bench", "shared")]
    dspref = host_path(os.path.join(REPO, "shared/dspref.c"))
    built = []

    if "cpu" in engines:
        exe = os.path.join(tmp, "kernels")
        flags = ["-std=c11", "-static"] + HOST_FLAGS
        run(host_pre + [a.cc] + flags + shared +
            ['-DBENCH_CFLAGS="%s"' % " ".join(flags),
             host_path(os.path.join(REPO, "bench/kernels.c")), dspref,
             host_path(os.path.join(REPO, "shared/dspref_selftest.c")),
             "-o", host_path(exe), "-lm"], "build of bench/kernels.c")
        built.append(exe)
    if "hvx" in engines:
        skel, exe, hvx_report, imports = build_hvx(a, tmp)
        built += [skel, exe]
    if "gpu" in engines:
        exe = os.path.join(tmp, "covcl_bench")
        run(host_pre + [a.cc, "-std=gnu11"] + HOST_FLAGS + shared +
            ["-I" + host_path(a.cl_include),
             host_path(os.path.join(REPO, "bench/gpu/covcl_bench.c")), dspref,
             "-o", host_path(exe), "-ldl", "-lm"], "build of bench/gpu/covcl_bench.c")
        built += [exe, os.path.join(REPO, "bench/gpu/covcl_kernels.cl")]

    adb("shell", "rm -rf %s && mkdir -p %s" % (REMOTE, REMOTE))
    for f in built:
        adb("push", f, REMOTE + "/" + os.path.basename(f))
    adb("shell", "chmod 755 %s/kernels %s/covhvx_bench %s/covcl_bench 2>/dev/null; true"
        % (REMOTE, REMOTE, REMOTE))

    emit("enginebench %s" % time.strftime("%Y-%m-%d %H:%M:%S%z"))
    emit("board: " + adb("shell", "cat /proc/device-tree/model").strip("\x00\n "))
    emit("kernel: " + adb("shell", "uname -r").strip())
    emit("user: " + adb("shell", "id -un").strip())
    emit("host compiler: %s, %s" % (host_ver, " ".join(HOST_FLAGS)))
    if "hvx" in engines:
        for line in hvx_report:
            emit(line)
        emit("dsp module imports: %s" % (", ".join(sorted(imports)) or "none"))
        emit("fastrpc package: " + adb("shell", "dpkg-query -W qcom-fastrpc1 2>&1").strip())
    if "gpu" in engines:
        emit("opencl packages: " + adb("shell", "dpkg-query -W mesa-opencl-icd "
                                       "ocl-icd-libopencl1 mesa-libgallium 2>&1").strip()
             .replace("\n", "; "))
    emit(adb("shell", "cd %s && sha256sum *" % REMOTE).strip())
    hold = ["--hold", str(a.hold)] if a.hold > 0 else []
    failed = False

    def bench(title, cmd):
        nonlocal failed
        emit()
        emit("== " + title)
        out = adb("shell", "cd %s && %s 2>&1; echo exit=$?" % (REMOTE, cmd), check=False)
        for line in out.splitlines():
            emit(line)
        if not out.rstrip().endswith("exit=0"):
            failed = True

    if "cpu" in engines:
        for core in a.cpus.split(","):
            bench("cpu core %s" % core, "./kernels --iters %d --cpu %s %s"
                  % (max(a.iters, 100), core, " ".join(hold)))
    # The GPU program spends its time in CPU-side driver calls between
    # launches, so the core it runs on sets its numbers. The DSP program
    # is left to the scheduler. See docs/notes/bench/engines.md,
    # "Pinning the host side".
    pin = "taskset -c %s " % a.gpu_cpu
    for r in range(1, a.repeat + 1):
        tag = " run %d of %d" % (r, a.repeat) if a.repeat > 1 else ""
        if "hvx" in engines:
            bench("dsp (scalar and hvx), host unpinned%s" % tag,
                  "DSP_LIBRARY_PATH='%s' ADSP_LIBRARY_PATH='%s' "
                  "./covhvx_bench --iters %d --reps %d %s"
                  % (SEARCH, SEARCH, a.iters, a.reps, " ".join(hold)))
        if "gpu" in engines:
            bench("gpu (opencl), host core %s%s" % (a.gpu_cpu, tag),
                  "%s./covcl_bench --kernels covcl_kernels.cl --iters %d --reps %d %s"
                  % (pin, a.iters, a.reps, " ".join(hold)))

    adb("shell", "rm -rf %s" % REMOTE, check=False)
    emit()
    emit("result %s" % ("FAIL" if failed else "PASS"))
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(lines) + "\n")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

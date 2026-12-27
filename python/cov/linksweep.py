# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Sweep the bulk link's transfer sizes and split each transfer's cost.

    cov linksweep stream --sizes 64,499,1011 --xfers 1024,2048,4096
                         --inflight 1,4 --bursts 4 --repeat 3 --out s.csv
    cov linksweep sink   --sizes 64,499,1011 --batches 1,4,16,64
                         --out-bytes 512,4096 --repeat 3 --out k.csv
    cov linksweep fit s.csv [k.csv ...]
    cov linksweep --selftest

Each point is one covlink run (host/covlink.c), which needs image 0.6.12 or
later on the microcontroller unit (MCU) for --xfer, --inflight, --burst
and --out-bytes. A point moves about --mbytes megabytes (MB), so small
transfers do not finish in milliseconds and large ones do not take
minutes. Every run's result line goes into the comma-separated values
(CSV) file whole, the columns this tool reads first.

`fit` takes the time a transfer took, from Linux's clock, and fits it as a
straight line against the bytes the transfer carried, within each group of
runs that share every other setting: the intercept is what a transfer
costs whatever it carries, the slope what each byte costs, and its inverse
the rate a transfer of unlimited size would approach. With more than one
transfer in flight the fixed cost of one overlaps the bytes of another, so
the intercept is what was left of it, not all of it. Why, and what was
found: docs/notes/mcu/usb_link.md, "Setup and transfer".

covlink is found as `cov covlink` finds it: COVLINK, then the one this
package carries, then PATH. A run that fails its own checks is kept, with
ok=0, and left out of every fit.
"""
import argparse
import csv
import math
import os
import subprocess
import sys

from . import covlink

FRAME_SHORT_MAX = 254   # shared/linkframe.h, LINKF_SHORT_MAX
STREAM_HDR = 5          # shared/linkstream.h, LINKST_HDR
FIRST = ["direction", "size", "frame", "xfer", "inflight", "burst", "batch", "out_bytes",
         "repeat", "ok", "transfers", "bytes_per_transfer", "host_ms", "us_per_transfer",
         "MB_per_s", "build_ms", "send_ms"]


def frame_bytes(size):
    """A test chunk of `size` data bytes, framed (shared/linkframe.c)."""
    payload = STREAM_HDR + size
    return payload + (6 if payload <= FRAME_SHORT_MAX else 8)


def parse_line(line):
    """covlink's result line as a dict of its key=value words."""
    out = {}
    for word in line.split():
        if "=" in word:
            k, v = word.split("=", 1)
            out[k] = v
    return out


def ints(text):
    return [int(x) for x in text.split(",") if x != ""]


def run_one(exe, args, timeout):
    p = subprocess.run([exe] + args, capture_output=True, text=True, timeout=timeout)
    lines = [ln for ln in p.stdout.splitlines() if ln.startswith(args[0] + " ")]
    return p.returncode, (lines[-1] if lines else p.stdout.strip().replace("\n", " "))


def stream_points(a):
    for size in ints(a.sizes):
        for xfer in ints(a.xfers):
            for inflight in ints(a.inflight):
                for burst in a.bursts.split(","):
                    for r in range(a.repeat):
                        yield dict(size=size, xfer=xfer, inflight=inflight, burst=burst,
                                   repeat=r)


def sink_points(a):
    for size in ints(a.sizes):
        for batch in ints(a.batches):
            for ob in ints(a.out_bytes):
                for r in range(a.repeat):
                    yield dict(size=size, batch=batch, out_bytes=ob, repeat=r)


def row_for(direction, pt, rc, line):
    kv = parse_line(line)
    row = dict(direction=direction, size=pt["size"], frame=frame_bytes(pt["size"]),
               xfer=pt.get("xfer", ""), inflight=pt.get("inflight", ""),
               burst=pt.get("burst", ""), batch=pt.get("batch", ""),
               out_bytes=pt.get("out_bytes", ""), repeat=pt["repeat"],
               ok=1 if rc == 0 and "FAIL" not in line else 0)
    host_ms = float(kv.get("host_ms", "nan"))
    if direction == "stream":
        transfers = int(kv.get("transfers", "0"))
        per = float(kv.get("bytes_per_transfer", "nan"))
    else:
        # A sink write is one transfer from Linux, the frames of a batch.
        count = int(kv.get("count", "0"))
        transfers = -(-count // pt["batch"]) if count else 0
        per = frame_bytes(pt["size"]) * pt["batch"]
    row.update(transfers=transfers, bytes_per_transfer="%.1f" % per, host_ms=host_ms,
               us_per_transfer="%.3f" % (host_ms * 1e3 / transfers) if transfers else "nan",
               MB_per_s=kv.get("MB_per_s", "nan"), build_ms=kv.get("build_ms", ""),
               send_ms=kv.get("send_ms", ""), line=line)
    return row


def sweep(a, direction):
    exe = a.covlink or covlink.path()
    if exe is None:
        sys.stderr.write("cov linksweep: no covlink; set COVLINK or --covlink\n")
        return 1
    points = list(stream_points(a) if direction == "stream" else sink_points(a))
    rows = []
    for i, pt in enumerate(points):
        count = max(16, int(a.mbytes * 1e6 / pt["size"])) if pt["size"] else 20000
        if direction == "stream":
            args = ["stream", "--count", str(count), "--size", str(pt["size"]),
                    "--xfer", str(pt["xfer"]), "--inflight", str(pt["inflight"]),
                    "--burst", pt["burst"]]
        else:
            args = ["sink", "--count", str(count), "--size", str(pt["size"]),
                    "--batch", str(pt["batch"]), "--out-bytes", str(pt["out_bytes"])]
        if a.cpu is not None:
            args += ["--cpu", str(a.cpu)]
        if a.idle_off:
            args += ["--idle-off"]
        rc, line = run_one(exe, args, a.timeout)
        row = row_for(direction, pt, rc, line)
        rows.append(row)
        print("%d/%d %s us_per_transfer=%s MB_per_s=%s ok=%d" % (
            i + 1, len(points), " ".join("%s=%s" % (k, pt[k]) for k in pt if k != "repeat"),
            row["us_per_transfer"], row["MB_per_s"], row["ok"]), flush=True)
    write_csv(a.out, rows)
    print("wrote %s, %d run(s), %d failed" % (a.out, len(rows),
                                              sum(1 for r in rows if not r["ok"])))
    for line in fit_rows(rows):
        print(line)
    return 0 if all(r["ok"] for r in rows) else 1


def write_csv(path, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=FIRST + ["line"])
        w.writeheader()
        for r in rows:
            w.writerow(r)


def read_csv(paths):
    rows = []
    for p in paths:
        with open(p, newline="") as f:
            rows.extend(csv.DictReader(f))
    return rows


def line_fit(xs, ys):
    """Least squares y = a + b x: a, b, R squared, and the residuals' root
    mean square (RMS)."""
    n = len(xs)
    mx = sum(xs) / n
    my = sum(ys) / n
    sxx = sum((x - mx) ** 2 for x in xs)
    if n < 2 or sxx == 0:
        return None
    b = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx
    a = my - b * mx
    res = [y - (a + b * x) for x, y in zip(xs, ys)]
    syy = sum((y - my) ** 2 for y in ys)
    r2 = 1.0 - sum(r * r for r in res) / syy if syy > 0 else 1.0
    return a, b, r2, math.sqrt(sum(r * r for r in res) / n)


def group_key(r):
    if r["direction"] == "stream":
        return ("stream", "inflight=%s" % r["inflight"], "burst=%s" % r["burst"])
    return ("sink", "out_bytes=%s" % r["out_bytes"])


def fit_rows(rows):
    """One line per group: the fixed cost of a transfer in microseconds, the
    rate its bytes cross at, and how well a straight line fits."""
    groups = {}
    for r in rows:
        if str(r["ok"]) != "1":
            continue
        try:
            x = float(r["bytes_per_transfer"])
            y = float(r["us_per_transfer"])
        except ValueError:
            continue
        if math.isfinite(x) and math.isfinite(y):
            groups.setdefault(group_key(r), []).append((x, y))
    out = []
    for key in sorted(groups):
        pts = groups[key]
        f = line_fit([p[0] for p in pts], [p[1] for p in pts])
        if f is None:
            out.append("fit %s points=%d unfit (one transfer size)" % (" ".join(key), len(pts)))
            continue
        a, b, r2, rms = f
        out.append("fit %s points=%d fixed_us=%.2f per_kib_us=%.2f limit_MB_per_s=%.2f "
                   "r2=%.4f rms_us=%.2f bytes=%d..%d" % (
                       " ".join(key), len(pts), a, b * 1024, (1.0 / b) if b > 0 else float("inf"),
                       r2, rms, min(p[0] for p in pts), max(p[0] for p in pts)))
    return out


def selftest():
    fails = 0
    cases = 0

    def check(name, cond):
        nonlocal fails, cases
        cases += 1
        print("  %s %s" % ("ok  " if cond else "FAIL", name))
        if not cond:
            fails += 1

    check("frame of 64 data bytes is short form", frame_bytes(64) == 75)
    check("frame of 1011 data bytes is 1024", frame_bytes(1011) == 1024)
    check("frame of 249 data bytes is the last short form", frame_bytes(249) == 260)
    check("frame of 250 data bytes is extended", frame_bytes(250) == 263)
    kv = parse_line("stream reader=c count=10 host_ms=12.5 transfers=4 bytes_per_transfer=3072")
    check("result line parsed", kv["host_ms"] == "12.5" and kv["transfers"] == "4")
    # A known line: 20 us fixed, 50 MB/s, recovered exactly.
    xs = [512.0, 1024.0, 2048.0, 4096.0]
    ys = [20.0 + x / 50.0 for x in xs]
    a, b, r2, rms = line_fit(xs, ys)
    check("fit recovers 20 us and 50 MB/s",
          abs(a - 20.0) < 1e-9 and abs(1.0 / b - 50.0) < 1e-9 and r2 > 0.999999)
    check("one transfer size is not fit", line_fit([512.0, 512.0], [1.0, 2.0]) is None)
    row = row_for("sink", dict(size=1011, batch=4, out_bytes=4096, repeat=0), 0,
                  "sink reader=c count=100 size=1011 batch=4 received=100 host_ms=50.0 "
                  "MB_per_s=2.0")
    check("sink row: 25 writes of 4096 bytes, 2000 us each",
          row["transfers"] == 25 and row["bytes_per_transfer"] == "4096.0"
          and row["us_per_transfer"] == "2000.000")
    bad = row_for("stream", dict(size=64, xfer=512, inflight=1, burst="4", repeat=0), 1,
                  "stream FAIL timeout status=255")
    check("a failed run is kept and marked", bad["ok"] == 0)
    lines = fit_rows([dict(direction="stream", inflight="4", burst="4", ok=1,
                           bytes_per_transfer=str(x), us_per_transfer=str(y))
                      for x, y in zip(xs, ys)] +
                     [dict(bad, bytes_per_transfer="9999", us_per_transfer="1")])
    check("fit leaves out the failed run",
          len(lines) == 1 and "fixed_us=20.00" in lines[0] and "points=4" in lines[0])
    print("# %d case(s), %d failure(s); 3 of them exist to show a refusal" % (cases, fails))
    print("# RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
    return 0 if fails == 0 else 1


def main():
    if sys.argv[1:] == ["--selftest"]:
        return selftest()
    ap = argparse.ArgumentParser(prog=os.path.basename(sys.argv[0]),
                                 description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("stream", "sink"):
        p = sub.add_parser(name)
        p.add_argument("--sizes", default="64,249,499,1011", help="data bytes a frame")
        p.add_argument("--repeat", type=int, default=3)
        p.add_argument("--mbytes", type=float, default=8.0, help="data a run, MB")
        p.add_argument("--covlink")
        p.add_argument("--cpu", type=int)
        p.add_argument("--idle-off", action="store_true", dest="idle_off",
                       help="hold Linux out of deep idle; covlink needs root for it")
        p.add_argument("--timeout", type=float, default=300.0, help="seconds a run")
        p.add_argument("--out", required=True)
        if name == "stream":
            p.add_argument("--xfers", default="512,1024,2048,3072,4096")
            p.add_argument("--inflight", default="1,4")
            p.add_argument("--bursts", default="4", help="single, incr, 4, 8, 16")
        else:
            p.add_argument("--batches", default="1,2,4,8,16,64")
            p.add_argument("--out-bytes", default="512,4096", dest="out_bytes")
    p = sub.add_parser("fit")
    p.add_argument("csv", nargs="+")
    a = ap.parse_args()
    if a.cmd == "fit":
        for line in fit_rows(read_csv(a.csv)):
            print(line)
        return 0
    return sweep(a, a.cmd)


if __name__ == "__main__":
    sys.exit(main())

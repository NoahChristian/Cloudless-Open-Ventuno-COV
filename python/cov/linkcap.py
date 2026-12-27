#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Read the link recordings covlink writes (host/covlink.c --record).

A recording is every transfer that crossed the link, both ways, with the
time covlink saw it (host/linkhost.h, "THE RECORDING"): an 8-byte magic,
then per transfer a little-endian u32 length with bit 31 set for
host-to-device, a u64 time in nanoseconds, and the bytes.

    cov linkcap summary FILE     transfers, frames and timing
    cov linkcap --selftest       anywhere; no recording needed

Other tools read recordings through records() and Frames, so the checks
that used to run while blocks arrived can run afterwards instead
(`cov acqstream check`). A truncated or foreign file raises CapError
naming the offset, never a short read taken as the end.
"""

import argparse
import struct
import sys

from . import linkframe

MAGIC = b"COVCAP1\n"
OUT = 0x80000000
HDR = 12


class CapError(Exception):
    pass


def records(data):
    """(out, t_ns, bytes) per transfer, in file order. `data` is the whole
    file's bytes, or a path."""
    if isinstance(data, str):
        with open(data, "rb") as f:
            data = f.read()
    if data[:len(MAGIC)] != MAGIC:
        raise CapError("not a covlink recording: the first 8 bytes are %r" % data[:8])
    off = len(MAGIC)
    while off < len(data):
        if off + HDR > len(data):
            raise CapError("truncated record header at offset %d" % off)
        word, t = struct.unpack_from("<IQ", data, off)
        n = word & ~OUT
        if off + HDR + n > len(data):
            raise CapError("record at offset %d claims %d bytes, %d remain"
                           % (off, n, len(data) - off - HDR))
        yield bool(word & OUT), t, data[off + HDR:off + HDR + n]
        off += HDR + n


class Frames(object):
    """(out, t_ns, type, payload) per frame, each direction decoded by its
    own decoder as the two ends do; t_ns is the transfer that completed the
    frame. Afterwards .rx and .tx hold the decoders, so their counters
    (check-field errors, resyncs) can be reported."""

    def __init__(self, recs):
        self.recs = recs
        self.rx = linkframe.Decoder()
        self.tx = linkframe.Decoder()
        self.transfers = {True: 0, False: 0}

    def __iter__(self):
        for out, t, data in self.recs:
            self.transfers[out] += 1
            for ftype, payload in (self.tx if out else self.rx).feed(data):
                yield out, t, ftype, bytes(payload)


def pct(sorted_vals, p):
    return sorted_vals[min(len(sorted_vals) - 1, (len(sorted_vals) * p) // 100)]


def summary(path):
    recs = list(records(path))
    if not recs:
        print("summary %s transfers=0" % path)
        return 0
    fr = Frames(iter(recs))
    types = {}
    for out, _t, ftype, _p in fr:
        key = ("out" if out else "in", ftype)
        types[key] = types.get(key, 0) + 1
    ins = [r for r in recs if not r[0]]
    outs = [r for r in recs if r[0]]
    span_s = (recs[-1][1] - recs[0][1]) / 1e9
    print("summary %s span_s=%.3f in_transfers=%d in_bytes=%d out_transfers=%d out_bytes=%d "
          "in_crc_errors=%d out_crc_errors=%d"
          % (path, span_s, len(ins), sum(len(r[2]) for r in ins), len(outs),
             sum(len(r[2]) for r in outs), fr.rx.stats.crc_errors, fr.tx.stats.crc_errors))
    for (d, ftype), n in sorted(types.items()):
        print("  frames %-3s type=0x%02x count=%d" % (d, ftype, n))
    if len(ins) > 1:
        sizes = sorted(len(r[2]) for r in ins)
        gaps = sorted((b[1] - a[1]) / 1e3 for a, b in zip(ins, ins[1:]))
        print("  in transfer bytes min=%d median=%d p99=%d max=%d"
              % (sizes[0], pct(sizes, 50), pct(sizes, 99), sizes[-1]))
        print("  in gap_us min=%.1f median=%.1f p99=%.1f max=%.1f"
              % (gaps[0], pct(gaps, 50), pct(gaps, 99), gaps[-1]))
    return 0


# --------------------------------------------------------------- selftest

def build(recs):
    out = bytearray(MAGIC)
    for is_out, t, data in recs:
        out += struct.pack("<IQ", len(data) | (OUT if is_out else 0), t) + data
    return bytes(out)


def selftest():
    fails = []

    def check(cond, name):
        if not cond:
            fails.append(name)

    req = linkframe.encode(0x83, b"\x03\x01abc")
    rep = linkframe.encode(0x04, b"\x03\x01\x00abc")
    c0 = linkframe.encode(0x05, b"\x03" + struct.pack("<I", 0) + b"zero")
    c1 = linkframe.encode(0x05, b"\x03" + struct.pack("<I", 1) + b"one")
    data = build([(True, 10, req), (False, 20, rep + c0[:5]), (False, 30, c0[5:] + c1),
                  (False, 40, b"")])
    recs = list(records(data))
    check(len(recs) == 4 and recs[0] == (True, 10, req) and recs[3] == (False, 40, b""),
          "records come back with direction, time and bytes, the empty one included")
    got = list(Frames(iter(recs)))
    check([(o, t, ty) for o, t, ty, _ in got] ==
          [(True, 10, 0x83), (False, 20, 0x04), (False, 30, 0x05), (False, 30, 0x05)],
          "frames are decoded per direction and a split one is joined")
    check(got[2][3][5:] == b"zero" and got[3][3][5:] == b"one", "payloads are intact")
    for bad, name in ((b"COVCAP2\n", "another magic still refuses"),
                      (data[:len(MAGIC) + 5], "a cut header still refuses"),
                      (build([(False, 1, b"abcdef")])[:-2], "a cut body still refuses")):
        try:
            list(records(bad))
            check(False, name)
        except CapError:
            pass
    big = build([(True, 1, b"\x00" * 3)])
    check(struct.unpack_from("<I", big, 8)[0] == OUT | 3, "the direction is bit 31 of the length")

    n = 7
    print("linkcap selftest: %d checks, %d failed" % (n, len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("mode", nargs="?", choices=["summary"])
    ap.add_argument("file", nargs="?")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.mode is None or a.file is None:
        ap.error("summary FILE, or --selftest")
    try:
        return summary(a.file)
    except CapError as e:
        print("linkcap: %s: %s" % (a.file, e))
        return 1


if __name__ == "__main__":
    sys.exit(main())

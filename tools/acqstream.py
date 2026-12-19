#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Stream the MCU's analog-to-digital converter (ADC) over the bulk link.

Phase 6 in docs/PLAN.md. The MCU's image samples A0 (PA4) with ADC1 at a
rate set by a hardware timer, while its digital-to-analog converter (DAC)
drives a known triangle on the same pin; blocks in the acq format
(shared/acq.h) arrive as numbered chunks on stream 3. Run on the board:

    python3 acqstream.py run --rate 100000 --seconds 5
    python3 acqstream.py sweep --rates 10000,50000,100000,200000,400000
    python3 acqstream.py --selftest       # anywhere; no device

A run is LOSSLESS when every block the MCU numbered arrived, in order, with
a plausible measured interval and triangle-shaped values, and the MCU
counted no overrun of any kind. Each run prints one result line and the
process exits 1 unless every run was lossless, except in sweep mode, where
the point is to find the rate where that stops: sweep exits 0 when its first
rate is lossless, and prints where loss started.
See docs/notes/mcu/acq_run.md.
"""

import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import acq  # noqa: E402

V_ACQ = 0x09                          # shared/linkverb.h
OP_STOP, OP_START, OP_STATUS = 0, 1, 2
STREAM = 3                            # mcu/src/acq_run.h
S_OK = 0x00
STATUS_FIELDS = ("made", "sent", "dropped", "rejected", "dma_overruns",
                 "adc_overruns", "send_failures", "dma_errors", "clipped",
                 "gap_us", "numbered", "high_water")
STATUS_BYTES = 1 + 4 * len(STATUS_FIELDS)

# The DAC's triangle climbs one code per timer event from its base to 1023
# above it and back, so it repeats every 2046 samples, and block N holds
# samples 48N to 48N+47 of it (mcu/src/acq_run.c). Fitted once, the
# triangle predicts every later block from its number alone.
TRI_AMP = 1023
TRI_PERIOD = 2 * TRI_AMP
# How far a block may sit from the prediction, in ADC codes. Measured at
# 1 and 10 kHz (docs/MEASURED.md, Phase 6): nine in ten of a block's
# samples sit within 20 and the largest within 33, because every eighth
# code reads about 20 low. A block numbered one off sits 48 codes away on a
# straight stretch, so these bounds still catch it.
MAX_MEDIAN_RES = 24
MAX_RES = 48
# The ADC code at the DAC's base value may differ from it by gain and offset
# errors of both converters; outside this the loopback is not working.
PROBE_TOLERANCE = 64


def parse_start(body):
    tim_hz, psc, arr, sets, a0, base = struct.unpack("<IIIHHH", body)
    return {"tim_hz": tim_hz, "psc": psc, "arr": arr, "sets": sets,
            "a0": a0, "base": base,
            "rate": tim_hz / ((psc + 1) * (arr + 1))}


def parse_status(body):
    running = body[0]
    return running, dict(zip(STATUS_FIELDS, struct.unpack_from("<%dI" % len(STATUS_FIELDS), body, 1)))


def tri(k):
    """The triangle's height above its base at sample k."""
    k %= TRI_PERIOD
    return k if k <= TRI_AMP else TRI_PERIOD - k


class Triangle(object):
    """The DAC's triangle as one block shows it, then every block judged
    against it by number."""

    def __init__(self, base, sets):
        self.base = base
        self.sets = sets
        self.phase = None
        self.offset = None

    def candidates(self, seq, first):
        """The phases the block's first sample allows: it sits within the
        offset bound, plus the low-reading code, of the triangle's height
        there, on the rising or the falling side. A few hundred phases
        instead of 2046: 6.7 ms on the board, while the reader reads
        nothing and the MCU's queue covers 61 ms at 50 kHz."""
        span = PROBE_TOLERANCE + MAX_MEDIAN_RES
        out = set()
        for c in range(-span, span + 1):
            h = first - self.base - c
            if 0 <= h <= TRI_AMP:
                for k in (h, TRI_PERIOD - h):
                    out.add((k - seq * self.sets) % TRI_PERIOD)
        return sorted(out) or range(TRI_PERIOD)

    def fit(self, seq, values):
        best = None
        for p in self.candidates(seq, values[0]):
            r = sorted(v - self.base - tri(seq * self.sets + j + p)
                       for j, v in enumerate(values))
            c = r[len(r) // 2]
            # On a straight stretch a phase d later and an offset d lower fit
            # equally well; the converters' offset is small, so the smallest
            # one is the real fit.
            key = (sum(abs(x - c) for x in r), abs(c))
            if best is None or key < best[0]:
                best = (key, p, c)
        _, self.phase, self.offset = best

    def residuals(self, seq, values):
        return sorted(abs(v - self.base - self.offset - tri(seq * self.sets + j + self.phase))
                      for j, v in enumerate(values))

    def ok(self, seq, values):
        if self.phase is None:
            self.fit(seq, values)
        r = self.residuals(seq, values)
        return r[len(r) // 2] <= MAX_MEDIAN_RES and r[-1] <= MAX_RES


class Rx(object):
    """What arrived on stream 3, judged block by block."""

    def __init__(self, expect_us, base, sets):
        self.expect_us = expect_us
        self.shape = Triangle(base, sets)
        self.n = 0
        self.lost = 0
        self.late = 0
        self.undecodable = 0
        self.bad_shape = 0
        self.bad_interval = 0
        self.flagged = 0
        self.other = 0                # frames that are not chunks: stale replies
        self.expect = None
        self.intervals = []
        self.dump = None              # a list to collect (seq, values) in

    def chunk(self, ftype, p):
        if ftype != 0x05:
            self.other += 1
            return
        if len(p) < 5 or p[0] != STREAM:
            raise IOError("a chunk of another stream, or too short to be one")
        seq = struct.unpack_from("<I", p, 1)[0]
        self.n += 1
        if self.expect is None:
            self.lost += seq          # blocks numbered before the first one seen
        else:
            ahead = (seq - self.expect) & 0xFFFFFFFF
            if ahead < 0x80000000:
                self.lost += ahead
            else:
                self.late += 1
        if self.expect is None or ((seq - self.expect) & 0xFFFFFFFF) < 0x80000000:
            self.expect = (seq + 1) & 0xFFFFFFFF
        try:
            b = acq.decode(bytes(p[5:]))
        except acq.BlockError:
            self.undecodable += 1
            return
        if b.channels != 1:
            self.undecodable += 1
            return
        self.intervals.append(b.interval_us)
        if self.dump is not None:
            self.dump.append((seq, b.channel(0)))
        if not (0.75 * self.expect_us <= b.interval_us <= 1.25 * self.expect_us + 1):
            self.bad_interval += 1
        if b.good_sets() != b.sets:
            self.flagged += 1
        if not self.shape.ok(seq, b.channel(0)):
            self.bad_shape += 1


def one_run(link, rate, seconds, dump=None):
    """Returns (lossless, line). With dump, a path: every block's samples,
    one line each, its number first."""
    stale = []
    r = link.call(V_ACQ, struct.pack("<BII", OP_START, rate, 0), timeout_s=5,
                  on_other=lambda ftype, p: stale.append(ftype))
    if r is None or r[0] != S_OK or len(r[1]) != 18:
        return False, "acq rate=%d FAIL start reply=%r" % (rate, r)
    st = parse_start(r[1])
    expect_us = st["sets"] * 1e6 / st["rate"]
    rx = Rx(expect_us, st["base"], st["sets"])
    if dump:
        rx.dump = []
    end = time.monotonic() + seconds
    t0 = time.perf_counter()
    while time.monotonic() < end:
        f = link.next_frame(0.5)
        if f is not None:
            rx.chunk(*f)
    r = link.call(V_ACQ, bytes([OP_STOP]), timeout_s=5, on_other=rx.chunk)
    # Blocks already queued on the IN endpoint arrive after the reply.
    while True:
        f = link.next_frame(0.3)
        if f is None:
            break
        rx.chunk(*f)
    host_s = time.perf_counter() - t0
    if dump:
        with open(dump, "w") as f:
            for seq, values in rx.dump:
                f.write("%d %s\n" % (seq, " ".join(str(v) for v in values)))
    if r is None or r[0] != S_OK or len(r[1]) != STATUS_BYTES:
        return False, "acq rate=%d FAIL stop reply=%r" % (rate, r)
    _, s = parse_status(r[1])
    missing = s["numbered"] - rx.n
    iv = sorted(rx.intervals)
    med = iv[len(iv) // 2] if iv else 0
    probe_ok = abs(st["a0"] - st["base"]) <= PROBE_TOLERANCE
    lossless = (missing == 0 and rx.lost == 0 and rx.late == 0 and rx.undecodable == 0
                and rx.bad_interval == 0 and rx.bad_shape == 0 and probe_ok
                and s["dropped"] == 0 and s["rejected"] == 0
                and s["dma_overruns"] == 0 and s["adc_overruns"] == 0
                and s["send_failures"] == 0 and s["dma_errors"] == 0
                and s["numbered"] > 0)
    line = ("acq rate=%d actual_hz=%.1f %s numbered=%d received=%d missing=%d gaps=%d "
            "late=%d dropped=%d send_failures=%d dma_overruns=%d adc_overruns=%d "
            "rejected=%d dma_errors=%d undecodable=%d bad_interval=%d bad_shape=%d "
            "flagged=%d interval_med_us=%d expect_us=%.1f probe_a0=%d dac_base=%d "
            "high_water=%d other_frames=%d stale=%d host_s=%.2f samples_per_s=%.0f"
            % (rate, st["rate"], "LOSSLESS" if lossless else "LOSS",
               s["numbered"], rx.n, missing, rx.lost, rx.late, s["dropped"],
               s["send_failures"], s["dma_overruns"], s["adc_overruns"], s["rejected"],
               s["dma_errors"], rx.undecodable, rx.bad_interval, rx.bad_shape,
               rx.flagged, med, expect_us, st["a0"], st["base"], s["high_water"],
               rx.other, len(stale), host_s,
               rx.n * st["sets"] / host_s if host_s > 0 else 0))
    return lossless, line


def selftest():
    fails = []

    def check(cond, name):
        if not cond:
            fails.append(name)

    # Blocks as the MCU makes them: block N is samples 48N.. of the triangle,
    # four codes up, every eighth code twenty low (the measured pattern).
    def blk(seq, phase=0, off=4, scale=1):
        return [1536 + off + scale * tri(seq * 48 + j + phase)
                - (20 if (seq * 48 + j + phase) % 8 == 0 else 0) for j in range(48)]

    good = Triangle(1536, 48)
    check(all(good.ok(seq, blk(seq)) for seq in range(0, 200)),
          "every block of the measured shape passes, across both turns")
    late = Triangle(1536, 48)
    check(all(late.ok(seq, blk(seq, phase=700)) for seq in range(5, 100)),
          "the phase is found from whichever block comes first")
    check(not good.ok(7, blk(8)), "a block numbered one off fails")
    check(not good.ok(7, [1536 + 4 + (j % 3) for j in range(48)]), "a flat signal fails")
    check(not good.ok(1, [0] * 48), "a grounded pin fails")
    check(not good.ok(9, blk(9, scale=2)), "a triangle at twice the slope fails")

    st = parse_start(struct.pack("<IIIHHH", 240000000, 0, 2399, 48, 1540, 1536))
    check(abs(st["rate"] - 100000.0) < 1e-6, "the rate is the timer clock over its divisors")
    running, s = parse_status(bytes([1]) + struct.pack("<12I", *range(12)))
    check(running == 1 and s["made"] == 0 and s["numbered"] == 10 and s["high_water"] == 11,
          "status fields are read in the MCU's order")

    # The receiver against chunks built by hand from real encoded blocks.
    def mk(seq, values, interval):
        b = acq.Block()
        b.t_start_us, b.interval_us, b.sets, b.channels = 0, interval, len(values), 1
        b.sample, b.flag = list(values), [acq.F_GOOD] * len(values)
        return bytes([STREAM]) + struct.pack("<I", seq) + acq.encode(b)

    rx = Rx(480.0, 1536, 48)
    for seq in (0, 1, 2, 4):
        rx.chunk(0x05, mk(seq, blk(seq), 480))
    check(rx.n == 4 and rx.lost == 1 and rx.late == 0, "a skipped number counts one lost block")
    rx.chunk(0x05, mk(3, blk(3), 480))
    check(rx.late == 1, "an older number counts late")
    rx.chunk(0x05, mk(5, blk(5), 2000))
    check(rx.bad_interval == 1, "an implausible measured interval is counted")
    rx.chunk(0x05, mk(6, blk(5), 480))
    check(rx.bad_shape == 1, "a block that is not the triangle is counted")
    rx2 = Rx(480.0, 1536, 48)
    rx2.chunk(0x05, mk(3, blk(3), 480))
    check(rx2.lost == 3, "blocks numbered before the first one received count as lost")
    try:
        rx.chunk(0x05, bytes([2]) + struct.pack("<I", 0))
        check(False, "another stream's chunk is refused")
    except IOError:
        pass
    rx.chunk(0x04, bytes([V_ACQ, 1, S_OK]))
    check(rx.other == 1 and rx.n == 7, "a stray reply is counted, not taken for a block")

    n = 15
    print("acqstream selftest: %d checks, %d failed" % (n, len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("mode", nargs="?", choices=["run", "sweep"])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--rate", type=int, default=100000)
    ap.add_argument("--rates", default="10000,50000,100000,200000,400000,800000")
    ap.add_argument("--seconds", type=float, default=5.0)
    ap.add_argument("--repeat", type=int, default=1)
    ap.add_argument("--dump", help="run: write every block's samples to this file")
    ap.add_argument("--idle-off", action="store_true",
                    help="hold Linux's deep idle states off while measuring (root)")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.mode is None:
        ap.error("a mode or --selftest")
    import usblink
    found = usblink.find_interface()
    if found is None or found[2] is None or found[3] is None:
        print("no link interface")
        return 1
    idle_hold = None
    if a.idle_off:
        # A request for zero wake-up latency lasts while the file is open
        # (Linux's power-management quality-of-service interface).
        idle_hold = os.open("/dev/cpu_dma_latency", os.O_WRONLY)
        os.write(idle_hold, struct.pack("<i", 0))
    link = usblink.Link(found)
    try:
        if a.mode == "run":
            ok_all = True
            for _ in range(a.repeat):
                ok, line = one_run(link, a.rate, a.seconds, a.dump)
                print(line)
                sys.stdout.flush()
                ok_all = ok_all and ok
            return 0 if ok_all else 1
        rates = [int(x) for x in a.rates.split(",")]
        best, first_loss = None, None
        for rate in rates:
            ok, line = one_run(link, rate, a.seconds)
            print(line)
            sys.stdout.flush()
            if ok and first_loss is None:
                best = rate
            elif not ok and first_loss is None:
                first_loss = rate
        print("sweep highest_lossless=%s first_loss=%s" % (best, first_loss))
        return 0 if best == rates[0] else 1
    finally:
        try:
            link.call(V_ACQ, bytes([OP_STOP]), timeout_s=2, on_other=lambda t, p: None)
        finally:
            link.close()
            if idle_hold is not None:
                os.close(idle_hold)


if __name__ == "__main__":
    sys.exit(main())

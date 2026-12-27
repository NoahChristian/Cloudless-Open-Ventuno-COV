#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Stream the MCU's analog-to-digital converter (ADC) over the bulk link.

Phase 6 in docs/PLAN.md. The MCU's image samples A0 (PA4), or the pins
--pins names, at a rate set by a hardware timer; blocks in the acq format
(shared/acq.h) arrive as numbered chunks on stream 3. --channels 2 also
samples A1 (PA5) with ADC2 at the same instants. Run on the board:

    cov acqstream run --rate 100000 --seconds 5
    cov acqstream run --rate 100000 --channels 2
    cov acqstream sweep --rates 10000,50000,100000,200000,400000
    cov acqstream run --rate 1000000 --pins A3
    cov acqstream run --rate 100000 --drive-a0     # DRIVES A0; see below
    cov acqstream release          # stop, and turn the DAC off (0.6.14)
    cov acqstream check FILE       # a covlink recording, afterwards
    cov acqstream --selftest       # anywhere; no device

A run never starts, stops or changes the MCU's digital-to-analog converter
(DAC), unless --drive-a0 asks for the legacy start, the only one before
image 0.6.14: the run then drives the DAC's triangle on A0 (and one half as
tall on A1), and leaves the DAC driving its last value after it ends, until
`release`. Connect nothing to A0 or A1 before then. Up to `cov` 0.2.5 that
was what a run without --pins did.

Every other run is a collect, from image 0.6.14. The test signal is
then its own call, `cov dac start`, on A0 and A1 only; a pin it is not
on carries an outside signal or a jumper from A0 or A1. A channel's
samples are judged against the triangle only when the test signal steps
on its own pin at the run's own rate; the line says shape=partial or
shape=unchecked when some or none are, and names the pins and where the
test signal is.

`check` judges the runs in a recording made by host/covlink.c, which reads
the link in C and leaves the per-sample work to this pass.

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

from . import acq

V_ACQ = 0x09                          # shared/linkverb.h
OP_STOP, OP_START, OP_STATUS, OP_RELEASE, OP_COLLECT, OP_DAC = 0, 1, 2, 3, 4, 5
PIN_A0 = 14                           # Arduino's number for A0; A1 to A5 follow
DAC_BYTES = 20                        # mcu/src/acq_run.c, dac_reply
STREAM = 3                            # mcu/src/acq_run.h
S_OK = 0x00
STATUS_FIELDS = ("made", "sent", "dropped", "rejected", "dma_overruns",
                 "adc_overruns", "send_failures", "dma_errors", "clipped",
                 "gap_us", "numbered", "high_water")
STATUS_BYTES = 1 + 4 * len(STATUS_FIELDS)

# The DAC's triangle climbs one code per timer event from its base to 1023
# above it and back, so it repeats every 2046 events, and block N holds
# samples S x N to S x N + S - 1 of it, S being the run's sets per block
# (mcu/src/acq_run.c). An event yields one sample, or two from 0.6.7 when
# both converters read A0 in turn. Fitted once, the triangle predicts every
# later block from its number alone.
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


START_BASE = 18


def pin_number(name):
    """Arduino's number for a pin named A0 to A5 or D0 to D58. Which of
    them a run may sample is the MCU's to say. ValueError for any other."""
    s = name.strip().upper()
    if len(s) >= 2 and s[0] in "AD" and s[1:].isdigit():
        n = int(s[1:])
        if s[0] == "A" and n <= 5:
            return PIN_A0 + n
        if s[0] == "D" and n <= 58:
            return n
    raise ValueError("no pin named %r" % name)


def pin_name(n):
    return "A%d" % (n - PIN_A0) if PIN_A0 <= n < PIN_A0 + 6 else "D%d" % n


def parse_dac(body):
    """The DAC's state, from op 5 or after a collect's pins (0.6.14):
    mask, stepping, tim_hz, psc, arr, base, then A0's and A1's amplitude.
    `pins`: where the test signal is; `rate`: its steps a second."""
    body = bytes(body)
    if len(body) != DAC_BYTES or body[0] & ~3 or body[1] > 1:
        raise ValueError("a DAC state of %d bytes" % len(body))
    mask, stepping, tim_hz, psc, arr, base, a0, a1 = struct.unpack("<BBIIIHHH", body)
    return {"mask": mask, "stepping": bool(stepping), "psc": psc, "arr": arr,
            "base": base, "amp": [a0, a1],
            "pins": [PIN_A0 + c for c in range(2) if mask & (1 << c)],
            "rate": tim_hz / ((psc + 1) * (arr + 1)) if stepping else 0.0}


def dac_args(pins=(), rate=0, amps=(TRI_AMP, TRI_AMP // 2)):
    """Op 5's arguments: the test signal on A0 and/or A1 at `rate` steps a
    second, or with no pins, stopped. amps: A0's and A1's, each 2^n - 1."""
    mask = 0
    for p in pins:
        if p not in (PIN_A0, PIN_A0 + 1):
            raise ValueError("the test signal is on A0 and A1 only, not %s" % pin_name(p))
        mask |= 1 << (p - PIN_A0)
    if not mask:
        return bytes([OP_DAC, 0])
    return struct.pack("<BBI2H", OP_DAC, mask, rate, amps[0], amps[1])


STATUS_NAMES = {1: "unknown verb", 2: "denied", 3: "bad arguments", 4: "too big",
                5: "failed"}               # shared/linkverb.h, LINKV_S_*


def refusal(status, body):
    """A refused request as words: the status, then the image's reason, which
    from 0.6.14 a refused start carries as text."""
    why = bytes(body).decode("ascii", "replace").strip()
    return "status=%d (%s)%s" % (status, STATUS_NAMES.get(status, "?"),
                                 ": " + why if why else "")


def collect_args(rate, pins):
    """A collect's arguments (0.6.14): the pins, by Arduino number."""
    return struct.pack("<BIIB", OP_COLLECT, rate, 0, len(pins)) + bytes(pins)


def parse_start(body):
    """The start reply. 18 bytes from an image before 0.6.6, which has one
    channel; from 0.6.6 those, then the channel count, the blocks' layout
    byte, and each channel's probe reading and triangle amplitude; from
    0.6.7 those, then the samples each timer event yields, 1 or 2. A
    collect's reply, from 0.6.14, adds its pins and the DAC's state
    (mcu/src/acq_run.c, acq_run_verb). ValueError for any other length.
    `judge_amp`: each channel's triangle amplitude where its samples can be
    judged against one, 0 where not."""
    body = bytes(body)
    if len(body) < START_BASE:
        raise ValueError("a start reply of %d bytes" % len(body))
    tim_hz, psc, arr, sets, a0, base = struct.unpack_from("<IIIHHH", body)
    st = {"tim_hz": tim_hz, "psc": psc, "arr": arr, "sets": sets,
          "a0": a0, "base": base, "per_trigger": 1, "collect": False, "dac": None,
          "channels": 1, "layout": 0, "probe": [a0], "amp": [TRI_AMP]}
    if len(body) > START_BASE:
        ch = body[START_BASE]
        pairs = START_BASE + 2 + 4 * ch
        tail = len(body) - pairs
        st["collect"] = 1 <= ch and tail == 1 + ch + DAC_BYTES
        if not 1 <= ch <= acq.MAX_CHANNELS or (tail not in (0, 1) and not st["collect"]):
            raise ValueError("a start reply of %d bytes for %d channel(s)" % (len(body), ch))
        if tail >= 1:
            st["per_trigger"] = body[START_BASE + 2 + 4 * ch]
            if st["per_trigger"] not in (1, 2):
                raise ValueError("a start reply of %d samples a trigger" % st["per_trigger"])
        if st["collect"]:
            st["pins"] = list(body[pairs + 1:pairs + 1 + ch])
            st["dac"] = parse_dac(body[pairs + 1 + ch:])
        vals = struct.unpack_from("<%dH" % (2 * ch), body, START_BASE + 2)
        st.update(channels=ch, layout=body[START_BASE + 1], probe=list(vals[0::2]),
                  amp=list(vals[1::2]))
    st["rate"] = tim_hz * st["per_trigger"] / ((psc + 1) * (arr + 1))
    st.setdefault("pins", [PIN_A0 + c for c in range(st["channels"])])
    st["judge_amp"] = list(st["amp"])
    st["judge_step"] = st["per_trigger"]
    if st["collect"]:
        # The test signal is its own call and runs on its own timer, from
        # the same clock. The run can predict it from block numbers when one
        # step lasts a whole number of the run's timer periods: k of them,
        # so per_trigger x k samples a step (notes/mcu/acq_run.md, "The test
        # signal on its own").
        d = st["dac"]
        run_div, dac_div = (psc + 1) * (arr + 1), (d["psc"] + 1) * (d["arr"] + 1)
        whole = d["stepping"] and dac_div % run_div == 0
        st["judge_amp"] = [a if whole else 0 for a in st["amp"]]
        if whole:
            st["judge_step"] = st["per_trigger"] * (dac_div // run_div)
    return st


def start_args(rate, channels=1):
    """The legacy start request's arguments. One channel is asked for the
    way images before 0.6.6 understand, so a reader runs against either."""
    args = struct.pack("<BII", OP_START, rate, 0)
    return args if channels == 1 else args + bytes([channels])


def parse_status(body):
    running = body[0]
    return running, dict(zip(STATUS_FIELDS, struct.unpack_from("<%dI" % len(STATUS_FIELDS), body, 1)))


def tri(k, amp=TRI_AMP):
    """The triangle's height above its base at sample k."""
    k %= 2 * amp
    return k if k <= amp else 2 * amp - k


class Triangle(object):
    """The DAC's triangle as one channel of one block shows it, then every
    block judged against it by number. `step`: the samples each of the
    triangle's steps lasts."""

    def __init__(self, base, sets, amp=TRI_AMP, step=1):
        self.base = base
        self.sets = sets
        self.amp = amp
        self.step = step
        self.period = 2 * amp * step   # in samples
        self.phase = None
        self.offset = None

    def height(self, k):
        """The triangle's height above its base at sample k."""
        return tri(k // self.step, self.amp)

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
            if 0 <= h <= self.amp:
                for k in (h, 2 * self.amp - h):
                    for s in range(self.step):
                        out.add((k * self.step + s - seq * self.sets) % self.period)
        return sorted(out) or range(self.period)

    def fit(self, seq, values):
        best = None
        for p in self.candidates(seq, values[0]):
            r = sorted(v - self.base - self.height(seq * self.sets + j + p)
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
        return sorted(abs(v - self.base - self.offset
                          - self.height(seq * self.sets + j + self.phase))
                      for j, v in enumerate(values))

    def ok(self, seq, values):
        if self.phase is None:
            self.fit(seq, values)
        r = self.residuals(seq, values)
        return r[len(r) // 2] <= MAX_MEDIAN_RES and r[-1] <= MAX_RES


class Rx(object):
    """What arrived on stream 3, judged block by block: each channel against
    its own triangle, from `amps`, one amplitude a channel, each step lasting
    `step` samples."""

    def __init__(self, expect_us, base, sets, amps=(TRI_AMP,), step=1):
        self.expect_us = expect_us
        # None: a channel with no triangle to judge it against.
        self.shapes = [Triangle(base, sets, a, step) if a else None for a in amps]
        self.n = 0
        self.lost = 0
        self.late = 0
        self.undecodable = 0
        self.bad_shape = 0
        self.bad_interval = 0
        self.flagged = 0
        self.other = 0                # frames that are not chunks: stale replies
        self.expect = None
        # Measured interval: how many blocks had it. A few hundred distinct
        # values however long the run, where a list grew by one per block.
        self.intervals = {}
        self.bad_interval_at = []     # (number, interval) of the first few
        self.dump = None              # a list to collect (seq, values) in
        # False: the samples are someone else's to judge.
        self.check_shape = any(self.shapes)

    def chunk(self, ftype, p):
        if ftype != 0x05:
            self.other += 1
            return
        if len(p) < 5 or p[0] != STREAM:
            raise IOError("a chunk of another stream, or too short to be one")
        seq = struct.unpack_from("<I", p, 1)[0]
        self.count(seq)
        try:
            b = acq.decode(bytes(p[5:]))
        except acq.BlockError:
            self.undecodable += 1
            return
        self.judge(seq, b)

    def count(self, seq):
        """A block numbered `seq` arrived: gaps and late blocks."""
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

    def judge(self, seq, b):
        """A decoded block: its channel count, interval, flags and shape."""
        if b.channels != len(self.shapes):
            self.undecodable += 1
            return
        self.intervals[b.interval_us] = self.intervals.get(b.interval_us, 0) + 1
        if self.dump is not None:
            self.dump.append((seq, b.sample))
        if not (0.75 * self.expect_us <= b.interval_us <= 1.25 * self.expect_us + 1):
            self.bad_interval += 1
            if len(self.bad_interval_at) < 20:
                self.bad_interval_at.append((seq, b.interval_us))
        if b.good_sets() != b.sets:
            self.flagged += 1
        if self.check_shape and not all(shape is None or shape.ok(seq, b.channel(c))
                                        for c, shape in enumerate(self.shapes)):
            self.bad_shape += 1


def rx_for(st):
    """The receiver for a run, from its start reply: each channel judged
    against the triangle only where its judge_amp says there is one."""
    return Rx(st["sets"] * 1e6 / st["rate"], st["base"], st["sets"], st["judge_amp"],
              st["judge_step"])


def one_run(link, rate, seconds, dump=None, channels=1, pins=None):
    """Returns (lossless, line). With dump, a path: every block's samples,
    one line each, its number first, the channels interleaved by set.
    pins, Arduino numbers: a collect on them (0.6.14), not a legacy start."""
    stale = []
    if pins:
        channels = len(pins)
    args = collect_args(rate, pins) if pins else start_args(rate, channels)
    r = link.call(V_ACQ, args, timeout_s=5,
                  on_other=lambda ftype, p: stale.append(ftype))
    try:
        st = parse_start(r[1]) if r is not None and r[0] == S_OK else None
    except ValueError:
        st = None
    if (st is None or st["channels"] != channels or st["collect"] != bool(pins)
            or (pins and st["pins"] != list(pins))):
        if r is not None and r[0] != S_OK:
            return False, "acq rate=%d channels=%d FAIL start %s" % (rate, channels,
                                                                     refusal(r[0], r[1]))
        return False, "acq rate=%d channels=%d FAIL start reply=%r" % (rate, channels, r)
    rx = rx_for(st)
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
    return verdict(rate, st, s, rx, host_s, len(stale))


def verdict(rate, st, s, rx, host_s, stale, source=""):
    """(lossless, line) for one run: the start reply's fields, the stop
    reply's counters, and what the reader made of the blocks between."""
    missing = s["numbered"] - rx.n
    # The median, the value at index total // 2 of the sorted intervals.
    med, seen, mid = 0, 0, sum(rx.intervals.values()) // 2
    for value in sorted(rx.intervals):
        seen += rx.intervals[value]
        if seen > mid:
            med = value
            break
    # Every channel's loopback, where 0.6.5 had A0's alone. A collect's probe
    # read the pin as it was, and nothing says what it should be.
    probe_ok = st["collect"] or all(abs(p - st["base"]) <= PROBE_TOLERANCE
                                    for p in st["probe"])
    judged = sum(1 for a in st["judge_amp"] if a) if rx.check_shape else 0
    note = ""
    if st["collect"]:
        # held: a legacy run's DAC still at its last value, until op 3.
        d = st["dac"]
        where = ",".join(pin_name(p) for p in d["pins"])
        note = " pins=%s test=%s" % (",".join(pin_name(p) for p in st["pins"]),
                                     where if d["stepping"] else
                                     "held:" + where if d["mask"] else "off")
    if judged == 0:
        note += " shape=unchecked"
    elif judged < st["channels"]:
        note += " shape=partial"
    elif st["collect"]:
        # A collect says so either way; a legacy line keeps its old form.
        note += " shape=checked"
    probes = "".join(" probe_a%d=%d" % (c, p) for c, p in enumerate(st["probe"]))
    lossless = (missing == 0 and rx.lost == 0 and rx.late == 0 and rx.undecodable == 0
                and rx.bad_interval == 0 and rx.bad_shape == 0 and probe_ok
                and s["dropped"] == 0 and s["rejected"] == 0
                and s["dma_overruns"] == 0 and s["adc_overruns"] == 0
                and s["send_failures"] == 0 and s["dma_errors"] == 0
                and s["numbered"] > 0)
    line = ("acq %srate=%d channels=%d actual_hz=%.1f %s numbered=%d received=%d missing=%d "
            "gaps=%d late=%d dropped=%d send_failures=%d dma_overruns=%d adc_overruns=%d "
            "rejected=%d dma_errors=%d undecodable=%d bad_interval=%d bad_shape=%d "
            "flagged=%d interval_med_us=%d expect_us=%.1f%s dac_base=%d "
            "high_water=%d other_frames=%d stale=%d host_s=%.2f samples_per_s=%.0f"
            % (source, rate, st["channels"], st["rate"],
               ("LOSSLESS" if lossless else "LOSS") + note,
               s["numbered"], rx.n, missing, rx.lost, rx.late, s["dropped"],
               s["send_failures"], s["dma_overruns"], s["adc_overruns"], s["rejected"],
               s["dma_errors"], rx.undecodable, rx.bad_interval, rx.bad_shape,
               rx.flagged, med, rx.expect_us, probes, st["base"], s["high_water"],
               rx.other, stale, host_s,
               rx.n * st["sets"] * st["channels"] / host_s if host_s > 0 else 0))
    return lossless, line


def check_recording(data):
    """(exit status, lines) for every run in a covlink recording (a path or
    its bytes), each judged by verdict() exactly as a live run is. A run
    starts at the reply to its start request and takes every chunk until
    the next start; its counters are the reply to the first stop after it."""
    from . import linkcap
    lines = []
    runs = []
    cur = None
    starts = {}                       # request number: rate asked for
    stops = set()
    fr = linkcap.Frames(linkcap.records(data))
    for out, t, ftype, p in fr:
        if out:
            if ftype == 0x83 and len(p) >= 3 and p[0] == V_ACQ:
                # 11 bytes ask for one channel; 12 name a channel count; a
                # collect, from 0.6.14, 12 and then its pins.
                if ((p[2] == OP_START and len(p) in (11, 12))
                        or (p[2] == OP_COLLECT and len(p) >= 12 and len(p) == 12 + p[11])):
                    starts[p[1]] = struct.unpack_from("<I", p, 3)[0]
                elif p[2] == OP_STOP:
                    stops.add(p[1])
            continue
        if ftype == 0x04 and len(p) >= 3 and p[0] == V_ACQ:
            body = bytes(p[3:])
            try:
                st = parse_start(body) if p[1] in starts and p[2] == S_OK else None
            except ValueError:
                st = None
            if st is not None:
                cur = {"rate": starts.pop(p[1]), "st": st, "t0": t, "t1": t, "stop": None,
                       "rx": rx_for(st)}
                runs.append(cur)
            elif (cur is not None and cur["stop"] is None and p[1] in stops
                  and len(body) == STATUS_BYTES):
                cur["stop"] = body
            continue
        if cur is not None:
            cur["rx"].chunk(ftype, p)
            cur["t1"] = t
    rc = 0
    for run in runs:
        if run["stop"] is None:
            lines.append("acq source=recording rate=%d FAIL no stop reply recorded" % run["rate"])
            rc = 1
            continue
        _, s = parse_status(run["stop"])
        ok, line = verdict(run["rate"], run["st"], s, run["rx"],
                           (run["t1"] - run["t0"]) / 1e9, 0, "source=recording ")
        lines.append(line)
        for seq, iv in run["rx"].bad_interval_at:
            lines.append("  bad_interval block=%d interval_us=%d expect_us=%.1f"
                         % (seq, iv, run["rx"].expect_us))
        rc |= 0 if ok else 1
    lines.append("check runs=%d in_crc_errors=%d in_resyncs=%d"
                 % (len(runs), fr.rx.stats.crc_errors, fr.rx.stats.resyncs))
    if not runs:
        rc = 1
    return rc, lines


def selftest():
    fails = []
    checks = [0]

    def check(cond, name):
        checks[0] += 1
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

    # Recordings as covlink writes them: start, blocks, stop.
    from . import linkcap
    from . import linkframe

    def recording(seqs, numbered):
        start = struct.pack("<IIIHHH", 240000000, 0, 4999, 48, 1540, 1536)   # 48 kHz
        status = bytes([0]) + struct.pack("<12I", numbered, numbered, 0, 0, 0, 0, 0, 0,
                                          0, 0, numbered, 1)
        recs = [(True, 1, linkframe.encode(0x83, bytes([V_ACQ, 7, OP_START])
                                           + struct.pack("<II", 48000, 0))),
                (False, 2, linkframe.encode(0x04, bytes([V_ACQ, 7, S_OK]) + start))]
        for t, seq in enumerate(seqs, 3):
            recs.append((False, t, linkframe.encode(0x05, mk(seq, blk(seq), 1000))))
        recs.append((True, 100, linkframe.encode(0x83, bytes([V_ACQ, 8, OP_STOP]))))
        recs.append((False, 101, linkframe.encode(0x04, bytes([V_ACQ, 8, S_OK]) + status)))
        return linkcap.build(recs)

    rc, lines = check_recording(recording(range(10), 10))
    check(rc == 0 and " LOSSLESS " in lines[0] and "source=recording" in lines[0],
          "a clean recorded run is lossless")
    rc, lines = check_recording(recording([0, 1, 2, 4, 5], 6))
    check(rc == 1 and " LOSS " in lines[0] and "missing=1" in lines[0],
          "a block missing from a recording is a loss")

    # From 0.6.6: two channels of unsigned 16-bit samples, A1's triangle half
    # as tall as A0's, so channels read the wrong way round fail.
    reply2 = (struct.pack("<IIIHHH", 240000000, 0, 2399, 198, 1540, 1536)
              + bytes([2, acq.layout(2, True, 3)]) + struct.pack("<4H", 1540, 1023, 1538, 511))
    st2 = parse_start(reply2)
    check(st2["channels"] == 2 and st2["probe"] == [1540, 1538] and st2["amp"] == [1023, 511],
          "a 0.6.6 start reply gives each channel's probe reading and amplitude")
    for bad in (reply2[:-1], reply2[:19], reply2[:18] + bytes([0, 0])):
        try:
            parse_start(bad)
            check(False, "a start reply whose length disagrees with its channels is refused")
        except ValueError:
            check(True, "a start reply whose length disagrees with its channels is refused")
    check(start_args(1000) == struct.pack("<BII", OP_START, 1000, 0) and
          start_args(1000, 2) == struct.pack("<BIIB", OP_START, 1000, 0, 2),
          "one channel is asked for as before 0.6.6; two with a tenth byte")

    def mk2(seq, swap=False):
        b = acq.Block()
        b.t_start_us, b.interval_us, b.sets, b.channels = 0, 1980, 198, 2
        b.width, b.unsigned = 2, True
        for j in range(198):
            k = seq * 198 + j
            a0, a1 = 1540 + tri(k), 1538 + tri(k, 511)
            b.sample += [a1, a0] if swap else [a0, a1]
        b.flag = [acq.F_GOOD] * 198
        return bytes([STREAM]) + struct.pack("<I", seq) + acq.encode(b, 3)

    rx = rx_for(st2)
    for seq in range(6):
        rx.chunk(0x05, mk2(seq))
    check(rx.n == 6 and rx.bad_shape == 0 and rx.undecodable == 0 and rx.bad_interval == 0,
          "two channels, each on its own triangle, pass")
    rx.chunk(0x05, mk2(6, swap=True))
    check(rx.bad_shape == 1, "two channels read the wrong way round fail")
    rx.chunk(0x05, mk(7, blk(7), 1980))
    check(rx.undecodable == 1, "a one-channel block in a two-channel run is not taken")
    check(st2["per_trigger"] == 1 and abs(st2["rate"] - 100000.0) < 1e-6,
          "a 0.6.6 start reply means one sample a trigger")

    # From 0.6.7: a trailing byte, the samples each timer trigger yields. Two
    # when ADC1 and ADC2 read A0 in turn: the timer runs at half the sample
    # rate and the triangle steps once every two samples.
    reply3 = (struct.pack("<IIIHHH", 240000000, 0, 119, 330, 1540, 1536)
              + bytes([1, acq.layout(2, True, 1)]) + struct.pack("<2H", 1540, 1023) + bytes([2]))
    st3 = parse_start(reply3)
    check(st3["per_trigger"] == 2 and abs(st3["rate"] - 4000000.0) < 1e-6,
          "two samples a trigger double the rate the timer gives")
    st4 = parse_start(reply2 + bytes([1]))
    check(st4["per_trigger"] == 1 and st4["channels"] == 2 and st4["amp"] == [1023, 511],
          "a 0.6.7 two-channel reply says one sample a trigger")
    for bad in (reply3[:-1] + bytes([3]), reply3[:-1] + bytes([0]), reply3 + bytes([2])):
        try:
            parse_start(bad)
            check(False, "a start reply with no image's samples a trigger is refused")
        except ValueError:
            check(True, "a start reply with no image's samples a trigger is refused")

    def mk3(seq, label=None, step=2):
        # ADC1 samples as the DAC steps, so it may read one code low.
        b = acq.Block()
        b.t_start_us, b.interval_us, b.sets, b.channels = 0, 82, 330, 1
        b.width, b.unsigned = 2, True
        b.sample = [1540 + tri((seq * 330 + j) // step) - (1 - j % 2) for j in range(330)]
        b.flag = [acq.F_GOOD] * 330
        n = seq if label is None else label
        return bytes([STREAM]) + struct.pack("<I", n) + acq.encode(b, 1)

    rx = rx_for(st3)
    for seq in range(14):
        rx.chunk(0x05, mk3(seq))
    check(rx.n == 14 and rx.bad_shape == 0 and rx.undecodable == 0 and rx.bad_interval == 0,
          "A0 from both converters in turn, two samples a step, passes across both turns")
    rx.chunk(0x05, mk3(14, label=15))
    check(rx.bad_shape == 1, "two samples a step: a block numbered one off fails")
    rx.chunk(0x05, mk3(16, step=1))
    check(rx.bad_shape == 2, "two samples a step: a triangle at one sample a step fails")

    # A run drives a pin only when asked to.
    try:
        choose_pins("A3", 1, True)
        both = True
    except ValueError:
        both = False
    check(choose_pins(None, 1, False) == [14] and choose_pins(None, 2, False) == [14, 15]
          and choose_pins("A3", 1, False) == [17] and choose_pins(None, 2, True) is None
          and not both, "no pin is driven unless --drive-a0 asks")
    # From 0.6.14: pins by name, the test signal's own op, and a collect.
    check(pin_number("A3") == 17 and pin_number("a0") == 14 and pin_number("D2") == 2
          and pin_number("d58") == 58 and pin_name(17) == "A3" and pin_name(41) == "D41",
          "pins are named A0 to A5 or Dn, and numbered as Arduino does")
    for bad in ("A6", "D59", "3", "B2", "A", ""):
        try:
            pin_number(bad)
            check(False, "a pin name no board has is refused")
        except ValueError:
            check(True, "a pin name no board has is refused")
    check(collect_args(1000, [17]) == struct.pack("<BIIBB", OP_COLLECT, 1000, 0, 1, 17)
          and collect_args(1000, [2, 41]) == struct.pack("<BIIBBB", OP_COLLECT, 1000, 0, 2, 2, 41),
          "a collect names its channel count, then its pins")
    check(dac_args() == bytes([OP_DAC, 0])
          and dac_args([14], 100000) == struct.pack("<BBI2H", OP_DAC, 1, 100000, 1023, 511)
          and dac_args([14, 15], 10, (7, 3)) == struct.pack("<BBI2H", OP_DAC, 3, 10, 7, 3),
          "the test signal is asked for by mask, rate and each channel's amplitude")
    try:
        dac_args([17], 1000)
        check(False, "the test signal on a pin other than A0 or A1 is refused")
    except ValueError:
        check(True, "the test signal on a pin other than A0 or A1 is refused")

    def dac_state(mask, stepping, psc, arr, a0=1023, a1=0):
        return struct.pack("<BBIIIHHH", mask, stepping, 240000000, psc, arr,
                           1536 if mask else 0, a0, a1)

    d = parse_dac(dac_state(1, 1, 0, 2399))
    check(d["pins"] == [14] and d["stepping"] and abs(d["rate"] - 100000.0) < 1e-6
          and d["amp"] == [1023, 0], "the test signal's state gives its pins and rate")
    check(parse_dac(dac_state(0, 0, 0, 0, 0))["pins"] == [], "a stopped test signal is on no pin")

    def collect_reply(pin, probe, amp, dac):
        return (struct.pack("<IIIHHH", 240000000, 0, 2399, 198, probe, 1536 if amp else 0)
                + bytes([1, acq.layout(2, True, 1)]) + struct.pack("<2H", probe, amp)
                + bytes([1, pin]) + dac)

    # A3 with the test signal stopped: no triangle anywhere, judged on counts.
    st7 = parse_start(collect_reply(17, 2900, 0, dac_state(0, 0, 0, 0, 0)))
    check(st7["collect"] and st7["pins"] == [17] and st7["judge_amp"] == [0]
          and st7["channels"] == 1, "a collect's reply gives its pins and the DAC's state")
    rx = rx_for(st7)
    check(not rx.check_shape, "a pin with no test signal on it is not judged")

    def mk7(seq):
        b = acq.Block()
        b.t_start_us, b.interval_us, b.sets, b.channels = 0, 1980, 198, 1
        b.sample = [(seq * 37 + j * 11) % 4096 for j in range(198)]
        b.flag = [acq.F_GOOD] * 198
        return bytes([STREAM]) + struct.pack("<I", seq) + acq.encode(b)

    for seq in range(5):
        rx.chunk(0x05, mk7(seq))
    status = dict(zip(STATUS_FIELDS, [5, 5, 0, 0, 0, 0, 0, 0, 0, 0, 5, 1]))
    ok, line = verdict(100000, st7, status, rx, 1.0, 0)
    check(ok and " pins=A3 test=off shape=unchecked " in line,
          "an outside signal on A3 that is no triangle is lossless on its counts")

    # A0 with the test signal stepping on it at the run's own pace: judged.
    st8 = parse_start(collect_reply(14, 1540, 1023, dac_state(1, 1, 0, 2399)))
    check(st8["judge_amp"] == [1023] and rx_for(st8).check_shape,
          "A0 under the test signal at the run's pace is judged against it")
    # A step 1.5 of the run's periods long cannot be predicted from block
    # numbers; one a whole number of them long can.
    st9 = parse_start(collect_reply(14, 1540, 1023, dac_state(1, 1, 0, 3599)))
    check(st9["judge_amp"] == [0] and not rx_for(st9).check_shape,
          "the test signal at a pace no whole number of the run's is not judged")
    ok, line = verdict(100000, st9, status, rx_for(st9), 1.0, 0)
    check(" pins=A0 test=A0 shape=unchecked " in line, "the line says where the test signal is")
    st10 = parse_start(collect_reply(14, 1540, 1023, dac_state(1, 1, 0, 4799)))
    check(st10["judge_amp"] == [1023] and st10["judge_step"] == 2,
          "the test signal at half the run's rate is judged, two samples a step")

    def mk10(seq, step=2, label=None):
        b = acq.Block()
        b.t_start_us, b.interval_us, b.sets, b.channels = 0, 1980, 198, 1
        b.sample = [1540 + tri((seq * 198 + j) // step) for j in range(198)]
        b.flag = [acq.F_GOOD] * 198
        n = seq if label is None else label
        return bytes([STREAM]) + struct.pack("<I", n) + acq.encode(b)

    rx = rx_for(st10)
    for seq in range(8):
        rx.chunk(0x05, mk10(seq))
    ok, line = verdict(100000, st10, dict(status, made=8, sent=8, numbered=8), rx, 1.0, 0)
    check(ok and rx.bad_shape == 0 and " test=A0 shape=checked " in line,
          "a collect whose test signal is judged says shape=checked")
    rx.chunk(0x05, mk10(8, step=1))
    rx.chunk(0x05, mk10(9, label=10))
    check(rx.bad_shape == 2, "judged at two samples a step: a wrong step or number fails")
    st11 = parse_start(collect_reply(14, 1540, 0, struct.pack("<BBIIIHHH", 1, 0, 240000000,
                                                               0, 2399, 1536, 1023, 0)))
    check(" test=held:A0 shape=unchecked " in verdict(100000, st11, status, rx_for(st11),
                                                        1.0, 0)[1],
          "a DAC left at a legacy run's last value says held")
    check(refusal(5, b"pin 2 is held by the gpio verb; release it first")
          == "status=5 (failed): pin 2 is held by the gpio verb; release it first"
          and refusal(3, b"") == "status=3 (bad arguments)",
          "a refusal is printed with the image's reason")
    good_reply = collect_reply(14, 1540, 1023, dac_state(1, 1, 0, 2399))
    for bad in (good_reply + bytes([0]), good_reply[:-1]):
        try:
            parse_start(bad)
            check(False, "a collect reply of the wrong length is refused")
        except ValueError:
            check(True, "a collect reply of the wrong length is refused")

    # The legacy start keeps its request and reply: 0.6.13's, byte for byte.
    check(start_args(1000) == struct.pack("<BII", OP_START, 1000, 0) and
          start_args(1000, 2) == struct.pack("<BIIB", OP_START, 1000, 0, 2),
          "the legacy start is the request 0.6.13 took")
    check(not parse_start(reply3)["collect"] and parse_start(reply2)["pins"] == [14, 15],
          "a legacy reply is A0 (and A1), not a collect")
    try:
        parse_start(reply3 + bytes([0]))
        check(False, "a byte past the samples a trigger is refused")
    except ValueError:
        check(True, "a byte past the samples a trigger is refused")

    print("acqstream selftest: %d checks, %d failed" % (checks[0], len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def choose_pins(pins, channels, drive_a0):
    """The pins a run collects from, or None for the legacy start, which
    drives A0 (and A1) and so has to be asked for."""
    if drive_a0:
        if pins:
            raise ValueError("--drive-a0 and --pins exclude each other")
        return None
    if pins:
        return [pin_number(p) for p in pins.split(",")]
    if channels not in (1, 2):
        raise ValueError("--channels is 1 or 2")
    return [PIN_A0 + c for c in range(channels)]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("mode", nargs="?", choices=["run", "sweep", "check", "release"])
    ap.add_argument("file", nargs="?", help="check: the recording")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--rate", type=int, default=100000)
    ap.add_argument("--rates", default="10000,50000,100000,200000,400000,800000")
    ap.add_argument("--channels", type=int, default=1,
                    help="A0 alone, or A0 and A1 from image 0.6.6")
    ap.add_argument("--seconds", type=float, default=5.0)
    ap.add_argument("--repeat", type=int, default=1)
    ap.add_argument("--dump", help="run: write every block's samples to this file")
    ap.add_argument("--pins",
                    help="collect from these pins, A0 to A5 or Dn, comma separated, "
                         "instead of A0 (image 0.6.14)")
    ap.add_argument("--drive-a0", action="store_true",
                    help="put the test triangle on A0, and on A1 with two channels, and leave "
                         "it driving until release; connect nothing to them")
    ap.add_argument("--idle-off", action="store_true",
                    help="hold Linux's deep idle states off while measuring (root)")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    try:
        pins = choose_pins(a.pins, a.channels, a.drive_a0)
    except ValueError as e:
        ap.error(str(e))
    if a.mode is None:
        ap.error("a mode or --selftest")
    if a.mode == "check":
        if a.file is None:
            ap.error("check FILE")
        from . import linkcap
        try:
            rc, lines = check_recording(a.file)
        except linkcap.CapError as e:
            print("check %s: %s" % (a.file, e))
            return 1
        for line in lines:
            print(line)
        return rc
    from . import usblink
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
        if a.mode == "release":
            r = link.call(V_ACQ, bytes([OP_RELEASE]), timeout_s=5, on_other=lambda t, p: None)
            ok = r is not None and r[0] == S_OK and len(r[1]) == STATUS_BYTES
            print("acq release %s" % ("ok: stopped, DAC off" if ok else "FAIL reply=%r" % (r,)))
            return 0 if ok else 1
        if a.mode == "run":
            ok_all = True
            for _ in range(a.repeat):
                ok, line = one_run(link, a.rate, a.seconds, a.dump, a.channels, pins)
                print(line)
                sys.stdout.flush()
                ok_all = ok_all and ok
            return 0 if ok_all else 1
        rates = [int(x) for x in a.rates.split(",")]
        best, first_loss, first_ok = None, None, None
        for rate in rates:
            ok, line = one_run(link, rate, a.seconds, channels=a.channels, pins=pins)
            print(line)
            sys.stdout.flush()
            if first_ok is None:
                first_ok = ok
            if ok and first_loss is None:
                best = rate
            elif not ok and first_loss is None:
                first_loss = rate
        print("sweep highest_lossless=%s first_loss=%s" % (best, first_loss))
        # Until 2026-12-19 this compared the highest lossless rate with the
        # first, so a sweep lossless past its first rate exited 1.
        return 0 if first_ok else 1
    finally:
        try:
            link.call(V_ACQ, bytes([OP_STOP]), timeout_s=2, on_other=lambda t, p: None)
        finally:
            link.close()
            if idle_hold is not None:
                os.close(idle_hold)


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""The test signal on A0 and A1, started and stopped over the bulk link
(image 0.6.14).

    cov dac start --pins A0 --rate 100000      A0's triangle, 100000 steps/s
    cov dac start --pins A0,A1 --amp 1023,511
    cov dac status
    cov dac stop                               both channels off
    cov dac --selftest                         anywhere; no device

The microcontroller unit's (MCU) digital-to-analog converter (DAC) has two
channels, on A0 and A1 and nowhere else, so those are the only pins the test
signal can be on. Each draws a triangle above code 1536 of its 4096, one
code per step: an amplitude of A takes 2 x A steps a period, so A0 at the
default 1023 and 100000 steps a second repeats at about 48.9 Hz. Amplitudes
are 2^n - 1, from 1 to 2047. The fastest rate is 3.158 million steps a
second, the converters' own.

The test signal is its own call: a collect (`cov acqstream run --pins ...`)
never starts, stops or changes it. To check a pin other than A0 or A1, wire
it to A0 or A1 and start the test signal there; to read your own signal, stop
it first. The legacy start (no --pins) takes the DAC over, as every image
before 0.6.14 did, and stops this signal; `cov acqstream release` stops both.

A collect on A0 or A1 checks its samples against this triangle, and says
shape=checked, when the collect's rate is a whole multiple of this one:

    cov dac start --pins A0 --rate 500000
    cov blocks run --rate 1000000 --seconds 5 --pins A0

Above 3.158 MHz, where the converters take turns, the multiple must be
even. Any other rate pair says shape=unchecked.

Wire format: docs/PROTOCOL.md, "acq".
"""

import argparse
import sys

from . import acqstream

S_OK = 0x00


def describe(d):
    """One line for the DAC's state."""
    if not d["stepping"]:
        if d["mask"]:
            # What a legacy run leaves: its last value, until op 3.
            return "dac held pins=%s (`cov acqstream release` turns it off)" % (
                ",".join(acqstream.pin_name(p) for p in d["pins"]))
        return "dac off"
    return "dac on pins=%s rate=%.1f base=%d %s" % (
        ",".join(acqstream.pin_name(p) for p in d["pins"]), d["rate"], d["base"],
        " ".join("amp_%s=%d" % (acqstream.pin_name(p), d["amp"][p - acqstream.PIN_A0])
                 for p in d["pins"]))


def start_args(pins, rate, amps):
    """Op 5's arguments for a start; ValueError for a pin other than A0 or A1
    or an amplitude the DAC cannot draw."""
    for a in amps:
        if a not in [2 ** n - 1 for n in range(1, 12)]:
            raise ValueError("an amplitude is 2^n - 1, from 1 to 2047, not %d" % a)
    numbers = [acqstream.pin_number(p) for p in pins]
    if len(set(numbers)) != len(numbers):
        raise ValueError("a pin named twice")
    return acqstream.dac_args(numbers, rate, amps)


def selftest():
    fails = []
    checks = [0]

    def check(cond, name):
        checks[0] += 1
        if not cond:
            fails.append(name)

    check(start_args(["A0"], 100000, (1023, 511))
          == acqstream.dac_args([14], 100000, (1023, 511)),
          "a start on A0 is op 5 with A0's bit")
    check(start_args(["A1", "A0"], 10, (7, 3))[1] == 3, "A0 and A1 together set both bits")
    for pins, amps, why in ((["A3"], (1023, 511), "a pin other than A0 or A1"),
                            (["D41"], (1023, 511), "a pin other than A0 or A1"),
                            (["A0"], (1000, 511), "an amplitude not 2^n - 1"),
                            (["A0"], (4095, 511), "an amplitude past 2047"),
                            (["A0", "A0"], (1023, 511), "a pin named twice")):
        try:
            start_args(pins, 1000, amps)
            check(False, "refused: " + why)
        except ValueError:
            check(True, "refused: " + why)
    on = acqstream.parse_dac(bytes([1, 1]) + (240000000).to_bytes(4, "little")
                             + bytes(4) + (2399).to_bytes(4, "little")
                             + (1536).to_bytes(2, "little") + (1023).to_bytes(2, "little")
                             + bytes(2))
    check(describe(on) == "dac on pins=A0 rate=100000.0 base=1536 amp_A0=1023",
          "a running test signal is described by pin, rate and amplitude")
    check(describe(acqstream.parse_dac(bytes(20))) == "dac off", "a stopped one says off")
    check(describe(acqstream.parse_dac(bytes([3]) + bytes(19))).startswith("dac held pins=A0,A1"),
          "a legacy run's last value, still driven, says held")
    print("dac selftest: %d checks, %d failed" % (checks[0], len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("op", nargs="?", choices=["start", "stop", "status"])
    ap.add_argument("--pins", default="A0", help="A0, A1 or A0,A1 (default A0)")
    ap.add_argument("--rate", type=int, default=100000, help="steps a second")
    ap.add_argument("--amp", default="1023,511",
                    help="A0's and A1's amplitude, each 2^n - 1 (default 1023,511)")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.op is None:
        ap.error("an op: start, stop or status")
    if a.op == "status":
        args = bytes([acqstream.OP_DAC])
    elif a.op == "stop":
        args = acqstream.dac_args()
    else:
        try:
            amps = [int(x) for x in a.amp.split(",")]
            if len(amps) != 2:
                raise ValueError("--amp needs two amplitudes, A0's and A1's")
            args = start_args(a.pins.split(","), a.rate, amps)
        except ValueError as e:
            ap.error(str(e))

    from . import usblink                  # Linux only; the selftest is not
    found = usblink.find_interface()
    if found is None:
        sys.stderr.write("dac: no link interface found\n")
        return 1
    link = usblink.Link(found)
    try:
        r = link.call(acqstream.V_ACQ, args, timeout_s=2, on_other=lambda t, p: None)
    finally:
        link.close()
    if r is None:
        print("dac %s: no reply" % a.op)
        return 1
    status, body = r
    if status != S_OK:
        why = bytes(body).decode("ascii", "replace").strip()
        print("dac %s: status %d%s" % (a.op, status, ": " + why if why else
                                       " (a rate or amplitude the MCU refused)"))
        return 1
    try:
        print(describe(acqstream.parse_dac(body)))
    except ValueError as e:
        print("dac %s: %s" % (a.op, e))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

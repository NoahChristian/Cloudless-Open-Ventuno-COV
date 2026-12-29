#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""What the fan and the lights are really doing (image 0.6.16).

    cov board                        once
    cov board --watch                once a second, until Ctrl-C
    cov board --json                 for a script
    cov board --selftest             anywhere; no device

The fan's speed is counted from its pulses, in revolutions per minute (RPM),
with two pulses a revolution assumed. Its drive is the pulse-width modulation
(PWM) on its input, 0 to 255. Each light shows red, green and blue, 0 to 255.

These come from the microcontroller unit (MCU) itself. Linux's own fan and
light files go through drivers for chips this board does not have, and show
only what those chips can: a turning fan slower than about 983 RPM reads 983
there, and its true speed here.

This tool only reads. Linux stays in charge of the fan and the lights. It asks
over the MCU's USB serial port when the bulk link is busy, or with --serial.

Wire format: docs/PROTOCOL.md, "Board verb".
"""

import argparse
import json
import struct
import sys
import time

V_BOARD = 0x0B                      # shared/linkverb.h
LAYOUT = 1
REPLY = struct.Struct("<BBQBIIB12s")
S_OK, S_UNKNOWN = 0x00, 0x01
SHOWN_BY = ("Linux", "the missing-supply signal", "the power button", "the starting signal")


def parse(body):
    """The reply as a dictionary. ValueError for one this tool cannot read."""
    body = bytes(body)
    if len(body) != REPLY.size or body[0] != LAYOUT:
        raise ValueError("a reply of %d bytes, layout %s, is not one this tool knows"
                         % (len(body), body[0] if body else "none"))
    _, flags, ms, drive, rpm, pulses, by, levels = REPLY.unpack(body)
    set_by = "the fallback" if flags & 2 else "Linux" if flags & 1 else "nobody yet"
    return {"time_ms": ms,
            "fan": {"rpm": rpm, "drive": drive, "percent": round(drive / 2.55, 1),
                    "set_by": set_by, "pulses": pulses},
            "lights": {"rgb": [list(levels[i:i + 3]) for i in range(0, 12, 3)],
                       "dimming": bool(flags & 4),
                       "shown_by": SHOWN_BY[by] if by < len(SHOWN_BY) else "user %d" % by}}


def describe(s):
    f, l = s["fan"], s["lights"]
    lines = ["Fan      %d RPM, driven at %d of 255 (%.0f%%), set by %s"
             % (f["rpm"], f["drive"], f["percent"], f["set_by"])]
    for i, (r, g, b) in enumerate(l["rgb"]):
        lines.append("Light %d  %s" % (i + 1, "off" if not r + g + b else
                                       "red %d, green %d, blue %d" % (r, g, b)))
    lines.append("Lights shown by %s" % l["shown_by"])
    return "\n".join(lines)


def ask(serial=False):
    """The state from the image. RuntimeError says why there is none."""
    from . import gpio
    r = gpio.call(b"", serial, verb=V_BOARD, who="board")
    if isinstance(r, str):
        raise RuntimeError(r)
    status, body = r
    if status == S_UNKNOWN:
        raise RuntimeError("the image on the MCU has no board verb; it needs 0.6.16 or later")
    if status != S_OK:
        raise RuntimeError(gpio.refusal(status, body))
    return parse(body)


def selftest():
    fails, checks = [], [0]

    def check(cond, name):
        checks[0] += 1
        if not cond:
            fails.append(name)

    levels = bytes([255, 0, 0, 0, 0, 0, 1, 2, 3, 0, 0, 9])
    body = bytes([1, 5]) + (70000).to_bytes(8, "little") + bytes([51]) + \
        (786).to_bytes(4, "little") + (123456).to_bytes(4, "little") + bytes([0]) + levels
    s = parse(body)
    check(len(body) == 32, "the reply is 32 bytes")
    check(s["time_ms"] == 70000 and s["fan"]["rpm"] == 786 and s["fan"]["drive"] == 51
          and s["fan"]["pulses"] == 123456, "each number is found where it was put")
    check(s["fan"]["percent"] == 20.0 and s["fan"]["set_by"] == "Linux", "the drive in percent, and who set it")
    check(s["lights"]["rgb"] == [[255, 0, 0], [0, 0, 0], [1, 2, 3], [0, 0, 9]], "three levels a light")
    check(s["lights"]["dimming"] and s["lights"]["shown_by"] == "Linux", "dimming, and who shows the lights")
    text = describe(s)
    check("786 RPM, driven at 51 of 255 (20%), set by Linux" in text, "the fan's line")
    check("Light 1  red 255, green 0, blue 0" in text and "Light 2  off" in text, "the lights' lines")
    check(parse(bytes([1, 0]) + body[2:])["fan"]["set_by"] == "nobody yet", "a fan nobody has set")
    check(parse(bytes([1, 3]) + body[2:])["fan"]["set_by"] == "the fallback", "the fallback comes first")
    for by, want in ((3, "the starting signal"), (9, "user 9")):
        check(parse(body[:19] + bytes([by]) + body[20:])["lights"]["shown_by"] == want, "shown by %d" % by)
    for bad in (b"", body[:-1], body + b"\0", b"\2" + body[1:]):
        try:
            parse(bad)
            check(False, "a reply of the wrong shape is refused")
        except ValueError:
            check(True, "")
    print("board selftest: %d checks, %d failed" % (checks[0], len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--watch", action="store_true", help="once a second, until Ctrl-C")
    ap.add_argument("--json", action="store_true", help="one JSON object a line")
    ap.add_argument("--serial", action="store_true",
                    help="ask over the MCU's USB serial port, not the bulk link")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    try:
        while True:
            s = ask(a.serial)
            print(json.dumps(s) if a.json else describe(s), flush=True)
            if not a.watch:
                return 0
            time.sleep(1)
            if not a.json:
                print()
    except KeyboardInterrupt:
        return 0
    except (RuntimeError, ValueError, OSError) as e:
        sys.stderr.write("board: %s\n" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())

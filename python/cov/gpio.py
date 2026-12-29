#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""The header pins, read and driven over the bulk link (image 0.6.14).

    cov gpio list                    every pin the image drives, and its state
    cov gpio mode D25 output --level 1
    cov gpio mode A2 pull-up
    cov gpio read A2
    cov gpio write D25 0
    cov gpio mode D25 released       back to how the image left it
    cov gpio --selftest              anywhere; no device

A pin is named as Arduino names it: D0 to D58 by number, and A2 to A5, which
are D16 to D19. A0 and A1 are the converters' and the digital-to-analog
converter's (DAC), and the image refuses them, as it refuses every pin that
is not on its list (boards/cov/ventunoq_mcu/ventunoq_mcu.dts, header-gpios).

Modes: released (analog, input off, as at reset), input, pull-up, pull-down,
output (push-pull) and open-drain. A pin keeps its mode until it is given
another or the microcontroller unit (MCU) restarts. Check what a pin is
connected to before making it an output. The image refuses a mode change on
a pin a live `cov acqstream run --pins` samples, and that collect refuses a
pin this tool holds; `mode PIN released` gives it back. A running reader
holds the bulk link, so this tool asks over the MCU's USB serial port when
the bulk link is busy, or always with --serial.

Wire format: docs/PROTOCOL.md, "GPIO verb".
"""

import argparse
import sys

V_GPIO = 0x0A                       # shared/linkverb.h
OP_LIST, OP_MODE, OP_READ, OP_WRITE = 0, 1, 2, 3
MODES = ("released", "input", "pull-up", "pull-down", "output", "open-drain")
LEVEL_NONE = 0xFF
S_OK = 0x00
STATUS = {0: "ok", 1: "unknown verb", 2: "denied", 3: "bad arguments",
          4: "too big", 5: "failed"}


def pin_number(name):
    """The Arduino number for "D25", "25", "A2" or "a2". ValueError for A0
    and A1, which are not GPIO here, and for anything else not a pin."""
    s = name.strip().upper()
    if s.startswith("A") and s[1:].isdigit():
        n = int(s[1:])
        if n in (0, 1):
            raise ValueError("%s is the converters' and the DAC's, not a GPIO pin" % name)
        if not 2 <= n <= 5:
            raise ValueError("no analog pin %s" % name)
        return 14 + n
    if s.startswith("D"):
        s = s[1:]
    if not s.isdigit() or not 0 <= int(s) <= 255:
        raise ValueError("no pin %r" % name)
    return int(s)


def pin_name(number):
    return "A%d" % (number - 14) if 16 <= number <= 19 else "D%d" % number


def mode_code(mode):
    try:
        return MODES.index(mode)
    except ValueError:
        raise ValueError("no mode %r; one of %s" % (mode, ", ".join(MODES)))


def args_list():
    return bytes([OP_LIST])


def args_mode(number, mode, level=None):
    m = mode_code(mode)
    if level is not None and level not in (0, 1):
        raise ValueError("a level is 0 or 1")
    if level is not None and m < MODES.index("output"):
        raise ValueError("only an output takes a level")
    return bytes([OP_MODE, number, m] + ([] if level is None else [level]))


def args_read(number):
    return bytes([OP_READ, number])


def args_write(number, level):
    if level not in (0, 1):
        raise ValueError("a level is 0 or 1")
    return bytes([OP_WRITE, number, level])


def parse_state(body):
    """(number, mode name, level or None) from number(1) mode(1) level(1)."""
    body = bytes(body)
    if len(body) != 3 or body[1] >= len(MODES):
        raise ValueError("a pin state of %d bytes" % len(body))
    return body[0], MODES[body[1]], None if body[2] == LEVEL_NONE else body[2]


def parse_list(body):
    """Every pin's state, from count(1) then three bytes a pin."""
    body = bytes(body)
    if not body or len(body) != 1 + 3 * body[0]:
        raise ValueError("a pin list of %d bytes" % len(body))
    return [parse_state(body[1 + 3 * i:4 + 3 * i]) for i in range(body[0])]


def describe(state):
    number, mode, level = state
    return "%-4s %-10s %s" % (pin_name(number), mode, "-" if level is None else level)


def refusal(status, body):
    """The line for a reply that is not OK: the status, and the image's
    reason when it gave one."""
    why = bytes(body).decode("ascii", "replace").strip()
    return "%s%s" % (STATUS.get(status, "status %d" % status), ": " + why if why else "")


def call(args, serial=False, verb=V_GPIO, who="gpio"):
    """(status, body) from the image, or a string saying why there is none.
    The bulk link first; the serial port with serial=True, or when the bulk
    link is held by another process, as it is by a running `cov acqstream`
    or `covlink`. The image answers gpio and board on both."""
    import errno
    from . import mcuwhoami, usblink       # Linux only; the selftest is not
    if not serial:
        found = usblink.find_interface()
        try:
            if found is None:
                raise OSError(errno.ENODEV, "no link interface")
            link = usblink.Link(found)
        except OSError as e:
            if e.errno not in (errno.EBUSY, errno.ENODEV):
                raise
            serial = True
            sys.stderr.write("%s: bulk link %s; asking over the serial port\n"
                             % (who, "busy" if e.errno == errno.EBUSY else "not found"))
        else:
            try:
                return link.call(verb, args, timeout_s=2, on_other=lambda t, p: None) \
                    or "no reply"
            finally:
                link.close()
    ports = mcuwhoami.find_port()
    if len(ports) != 1:
        return "expected one serial port of this image, found %r" % (ports,)
    path = ports[0]
    port = mcuwhoami.Port(path)
    try:
        return port.ask(1, 2.0, verb=verb, args=args) or "no reply on %s" % path
    finally:
        port.close()


def selftest():
    fails = []
    checks = [0]

    def check(cond, name):
        checks[0] += 1
        if not cond:
            fails.append(name)

    check(pin_number("D25") == 25 and pin_number("25") == 25 and pin_number("d0") == 0,
          "a digital pin by its number, with or without the D")
    check(pin_number("A2") == 16 and pin_number("a5") == 19,
          "A2 to A5 are Arduino's 16 to 19")
    for bad in ("A0", "A1", "A6", "X3", "", "D-1", "D256"):
        try:
            pin_number(bad)
            check(False, "%r is refused before it reaches the link" % bad)
        except ValueError:
            check(True, "")
    check(pin_name(16) == "A2" and pin_name(25) == "D25", "names come back as written")
    check(args_list() == b"\x00", "list is op 0 alone")
    check(args_mode(25, "output", 1) == bytes([1, 25, 4, 1]),
          "an output's first level goes with its mode")
    check(args_mode(16, "pull-up") == bytes([1, 16, 2]), "an input takes no level")
    check(args_mode(25, "released") == bytes([1, 25, 0]), "released is mode 0")
    for bad in (lambda: args_mode(25, "input", 1), lambda: args_mode(25, "output", 2),
                lambda: args_mode(25, "tristate"), lambda: args_write(25, 2)):
        try:
            bad()
            check(False, "a request no image takes is refused here")
        except ValueError:
            check(True, "")
    check(args_read(16) == bytes([2, 16]) and args_write(25, 0) == bytes([3, 25, 0]),
          "read and write")
    check(parse_state(bytes([25, 4, 1])) == (25, "output", 1), "a state reply")
    check(parse_state(bytes([25, 0, 0xFF])) == (25, "released", None),
          "a released pin has no level")
    check(parse_list(bytes([2, 0, 0, 0xFF, 16, 2, 1])) ==
          [(0, "released", None), (16, "pull-up", 1)], "a list of two")
    for bad in (b"", bytes([2, 0, 0, 0xFF]), bytes([1, 25, 6, 0]), bytes([25, 4])):
        try:
            (parse_list if len(bad) != 2 else parse_state)(bad)
            check(False, "a reply of the wrong shape is refused")
        except ValueError:
            check(True, "")
    check(refusal(3, b"pin 14 is not a header pin this image drives") ==
          "bad arguments: pin 14 is not a header pin this image drives",
          "a refusal carries the image's reason")
    check(refusal(5, b"") == "failed", "and reads without one")
    print("gpio selftest: %d checks, %d failed" % (checks[0], len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("op", nargs="?", choices=["list", "mode", "read", "write"])
    ap.add_argument("pin", nargs="?", help="D0 to D58, or A2 to A5")
    ap.add_argument("value", nargs="?", help="mode: %s; write: 0 or 1" % ", ".join(MODES))
    ap.add_argument("--level", type=int, choices=[0, 1],
                    help="mode output or open-drain: the level it starts at (default 0)")
    ap.add_argument("--serial", action="store_true",
                    help="ask over the MCU's USB serial port, not the bulk link")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.op is None:
        ap.error("an op: list, mode, read or write")
    try:
        if a.op == "list":
            args = args_list()
        else:
            if a.pin is None:
                ap.error("%s needs a pin" % a.op)
            number = pin_number(a.pin)
            if a.op == "mode":
                if a.value is None:
                    ap.error("mode needs one of: %s" % ", ".join(MODES))
                args = args_mode(number, a.value, a.level)
            elif a.op == "read":
                args = args_read(number)
            else:
                if a.value not in ("0", "1"):
                    ap.error("write needs 0 or 1")
                args = args_write(number, int(a.value))
    except ValueError as e:
        ap.error(str(e))

    r = call(args, a.serial)
    if isinstance(r, str):
        sys.stderr.write("gpio: %s\n" % r)
        return 1
    if r is None:
        print("gpio %s: no reply" % a.op)
        return 1
    status, body = r
    if status != S_OK:
        print("gpio %s: %s" % (a.op, refusal(status, body)))
        return 1
    try:
        states = parse_list(body) if a.op == "list" else [parse_state(body)]
    except ValueError as e:
        print("gpio %s: %s" % (a.op, e))
        return 1
    for s in states:
        print(describe(s))
    return 0


if __name__ == "__main__":
    sys.exit(main())

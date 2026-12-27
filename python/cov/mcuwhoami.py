#!/usr/bin/env python3
"""Ask the Ventuno Q microcontroller's own image `whoami`, over its USB serial port.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

Run ON the board, with this package installed; it carries the whoami
specification's reference parser (vendor/whoami-spec/ref/python/whoami.py):

    cov mcuwhoami                       one request, the report printed
    cov mcuwhoami --count 20            the Phase 3 gate: 20 requests, each parsed
    cov mcuwhoami --expect-token TOKEN  also require that appid token
    cov mcuwhoami --selftest            the request and reply codec, no board

Phase 3 in docs/PLAN.md. The image in mcu/ presents a USB communications
device class, abstract control model (CDC-ACM) port with this project's
test identity, 1209:0001; this finds that port in /sys, so the stock
Bridge port is never opened by mistake. Each request is one linkframe
frame, type 0x83, carrying the verb and a sequence number; the reply is
type 0x04 with the same verb and sequence and a status byte, then the
report. See docs/PROTOCOL.md.

A report counts only if the reference parser reads it without an error,
it is not a refusal, and its appid line carries the expected token.
"""
import argparse
import glob
import os
import select
import sys
import time

from . import linkframe

try:
    # An installed wheel carries the specification's reference parser here,
    # copied unchanged by python/covwheel.py.
    from ._vendor import whoami
except ImportError:
    # A checkout reads it where it is vendored, byte-identical to upstream.
    _REF = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.abspath(__file__)))), "vendor", "whoami-spec", "ref", "python")
    if _REF not in sys.path:
        sys.path.insert(0, _REF)
    import whoami  # noqa: E402

VID, PID = "1209", "0001"
T_REQUEST, T_REPLY = 0x83, 0x04
V_WHOAMI = 0x01
TOKEN = "ventunoq-mcu-whoami"


def find_port(vid=VID, pid=PID):
    """The /dev/ttyACM* whose USB device has this vendor and product ID."""
    found = []
    for tty in sorted(glob.glob("/sys/class/tty/ttyACM*")):
        dev = os.path.realpath(os.path.join(tty, "device"))
        # device is the USB interface; its parent holds the IDs.
        usb = os.path.dirname(dev)
        try:
            with open(os.path.join(usb, "idVendor")) as f:
                v = f.read().strip()
            with open(os.path.join(usb, "idProduct")) as f:
                p = f.read().strip()
        except OSError:
            continue
        if (v, p) == (vid, pid):
            found.append("/dev/" + os.path.basename(tty))
    return found


def request(seq, args=b"", verb=V_WHOAMI):
    return linkframe.encode(T_REQUEST, bytes([verb, seq & 0xFF]) + args)


def match_reply(frame, seq, verb=V_WHOAMI):
    """(status, body) if `frame` is the reply to request `seq`, else None."""
    ftype, payload = frame
    if ftype != T_REPLY or len(payload) < 3:
        return None
    if payload[0] != verb or payload[1] != (seq & 0xFF):
        return None
    return payload[2], bytes(payload[3:])


class Port:
    def __init__(self, path):
        import termios
        import tty
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(self.fd)
        termios.tcflush(self.fd, termios.TCIOFLUSH)
        self.dec = linkframe.Decoder()

    def ask(self, seq, timeout, verb=V_WHOAMI, args=b""):
        os.write(self.fd, request(seq, args, verb))
        deadline = time.monotonic() + timeout
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                return None
            r, _, _ = select.select([self.fd], [], [], left)
            if not r:
                return None
            for frame in self.dec.feed(os.read(self.fd, 4096)):
                got = match_reply(frame, seq, verb)
                if got is not None:
                    return got

    def close(self):
        os.close(self.fd)


def check(status, body, token):
    """None if the reply is a good report carrying `token`, else why not."""
    if status != 0:
        return "status %d: %s" % (status, body.decode("utf-8", "replace"))
    try:
        rep = whoami.parse(body.decode("utf-8"))
    except (whoami.WhoamiError, UnicodeDecodeError) as e:
        return "the reference parser refused it: %s" % e
    if rep.refusal:
        return "a refusal (preamble only)"
    appid = rep.get("appid")
    if not appid or appid.split()[0] != token:
        return "appid %r, expected token %s" % (appid, token)
    return None


def selftest():
    fails = []
    req = request(7)
    frames = linkframe.Decoder().feed(req)
    if frames != [(T_REQUEST, bytes([V_WHOAMI, 7]))]:
        fails.append("request does not decode to verb 1, seq 7: %r" % frames)
    body = "\n".join(whoami.emit({"token": TOKEN, "fw": "0.1", "board": "test"})) + "\n"
    reply = (T_REPLY, bytes([V_WHOAMI, 7, 0]) + body.encode())
    if match_reply(reply, 7) != (0, body.encode()):
        fails.append("a matching reply was not matched")
    if match_reply(reply, 8) is not None:
        fails.append("a reply to another request was matched")
    if check(0, body.encode(), TOKEN) is not None:
        fails.append("a good report failed: %s" % check(0, body.encode(), TOKEN))
    if check(0, body.encode(), "other-token") is None:
        fails.append("a report with another token passed")
    if check(1, b"no such verb", TOKEN) is None:
        fails.append("a non-zero status passed")
    if check(0, b"\xff\xfe", TOKEN) is None:
        fails.append("bytes that are not text passed")
    for f in fails:
        print("FAIL  " + f)
    print("mcuwhoami selftest: 7 check(s), %d failed" % len(fails))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--port", help="default: the one ttyACM with USB ID %s:%s" % (VID, PID))
    ap.add_argument("--count", type=int, default=1)
    ap.add_argument("--timeout", type=float, default=2.0)
    ap.add_argument("--expect-token", default=TOKEN)
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.port:
        port = a.port
    else:
        ports = find_port()
        if len(ports) != 1:
            print("mcuwhoami: expected one port with USB ID %s:%s, found %r" % (VID, PID, ports))
            return 2
        port = ports[0]
    p = Port(port)
    good = 0
    try:
        for i in range(a.count):
            seq = (i + 1) & 0xFF
            t0 = time.monotonic()
            got = p.ask(seq, a.timeout)
            ms = (time.monotonic() - t0) * 1000
            if got is None:
                print("%2d  NO REPLY in %.1f s" % (i + 1, a.timeout))
                continue
            why = check(got[0], got[1], a.expect_token)
            if why is None:
                good += 1
                if not a.quiet:
                    print("%2d  ok  %.1f ms" % (i + 1, ms))
                if i == 0 and not a.quiet:
                    print(got[1].decode("utf-8").rstrip())
            else:
                print("%2d  BAD  %s" % (i + 1, why))
    finally:
        p.close()
    print("mcuwhoami: %d of %d parsed cleanly with token %s, on %s"
          % (good, a.count, a.expect_token, port))
    return 0 if good == a.count else 1


if __name__ == "__main__":
    sys.exit(main())

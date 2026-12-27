#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Send CAN frames through each of the MCU's CAN channels in loopback mode.

Phase 4 in docs/PLAN.md. Each channel's controller is put in internal
loopback, so a frame goes from Linux over USB to the MCU, through the
controller's own transmit and receive paths, and back - no bus, no
transceiver, no other node. That proves the USB CAN interface and the three
controllers; it says nothing about the wiring past the controller pins.

Run on the board, as root (setting a CAN link's mode needs it):

    sudo python3 canloop.py --channels can0,can1,can2 --count 200
    python3 canloop.py --selftest

Per channel, classic frames and flexible-data-rate frames with a faster data
phase, with standard and extended identifiers; each must come back once from
the controller with its identifier, length and bytes intact. Exits 1 on any
missing, extra or damaged frame. See docs/notes/mcu/usb_link.md, "CAN".
"""

import argparse
import os
import select
import socket
import struct
import subprocess
import sys
import time

CAN_EFF_FLAG = 0x80000000
CANFD_BRS = 0x01
CANFD_FDF = 0x04
CAN_MTU, CANFD_MTU = 16, 72
LENGTHS_FD = [0, 1, 8, 12, 16, 20, 24, 32, 48, 64]


def pack(can_id, data, fd):
    if fd:
        return struct.pack("=IBBBB64s", can_id, len(data), CANFD_BRS | CANFD_FDF, 0, 0, data)
    return struct.pack("=IBBBB8s", can_id, len(data), 0, 0, 0, data)


def unpack(raw):
    can_id, n, flags = struct.unpack_from("=IBB", raw)
    return can_id, bytes(raw[8:8 + n]), len(raw) == CANFD_MTU, flags


def frames(count):
    """(id, data, fd) cases: every FD length, classic 0..8, both id kinds."""
    out = []
    for i in range(count):
        fd = i % 2 == 1
        n = LENGTHS_FD[(i // 2) % len(LENGTHS_FD)] if fd else (i // 2) % 9
        ext = (i // 2) % 2 == 1
        can_id = ((0x1ABC0000 + i) & 0x1FFFFFFF) | CAN_EFF_FLAG if ext else (0x100 + i) & 0x7FF
        data = bytes((i * 7 + j) & 0xFF for j in range(n))
        out.append((can_id, data, fd))
    return out


def ip(*args):
    p = subprocess.run(["ip", "link"] + list(args), capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit("ip link %s: %s" % (" ".join(args), p.stderr.strip()))


def run_channel(ifname, count, bitrate, dbitrate, timeout):
    ip("set", ifname, "down")
    ip("set", ifname, "type", "can", "bitrate", str(bitrate), "dbitrate", str(dbitrate),
       "fd", "on", "loopback", "on")
    ip("set", ifname, "up")
    tx = socket.socket(socket.PF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    rx = socket.socket(socket.PF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    try:
        for s in (tx, rx):
            s.setsockopt(socket.SOL_CAN_RAW, socket.CAN_RAW_FD_FRAMES, 1)
            s.bind((ifname,))
        # The receiving socket would also see the driver's own copy of every
        # sent frame; with local loopback off it sees only what the
        # controller received.
        rx.setsockopt(socket.SOL_CAN_RAW, socket.CAN_RAW_LOOPBACK, 0)
        tx.setsockopt(socket.SOL_CAN_RAW, socket.CAN_RAW_LOOPBACK, 0)
        want = frames(count)
        got = []
        t0 = time.monotonic()
        for can_id, data, fd in want:
            tx.send(pack(can_id, data, fd))
            # One in flight at a time, so a lost frame is pinned to its case.
            r, _, _ = select.select([rx], [], [], timeout)
            if r:
                got.append(unpack(rx.recv(CANFD_MTU)))
            else:
                got.append(None)
        # Anything extra that arrives late is an error too.
        while select.select([rx], [], [], 0.2)[0]:
            got.append(unpack(rx.recv(CANFD_MTU)))
        elapsed = time.monotonic() - t0
    finally:
        tx.close()
        rx.close()
        ip("set", ifname, "down")
    missing = sum(1 for g in got[:len(want)] if g is None)
    damaged = 0
    for w, g in zip(want, got):
        if g is not None and (g[0] != w[0] or g[1] != w[1] or g[2] != w[2]):
            damaged += 1
    extra = max(0, len(got) - len(want))
    print("canloop %s count=%d fd=%d classic=%d missing=%d damaged=%d extra=%d bitrate=%d "
          "dbitrate=%d elapsed_ms=%.0f"
          % (ifname, len(want), sum(1 for w in want if w[2]), sum(1 for w in want if not w[2]),
             missing, damaged, extra, bitrate, dbitrate, elapsed * 1e3))
    return 0 if missing == damaged == extra == 0 else 1


def selftest():
    fails = []
    raw = pack(0x123, b"\x01\x02", False)
    if len(raw) != CAN_MTU or unpack(raw) != (0x123, b"\x01\x02", False, 0):
        fails.append("a classic frame packs to 16 bytes and back")
    raw = pack(0x1ABC0001 | CAN_EFF_FLAG, bytes(range(64)), True)
    if len(raw) != CANFD_MTU or unpack(raw)[:3] != (0x1ABC0001 | CAN_EFF_FLAG, bytes(range(64)), True):
        fails.append("a 64-byte extended FD frame packs to 72 bytes and back")
    cases = frames(40)
    if not all(len(d) <= (64 if fd else 8) for _, d, fd in cases):
        fails.append("no case is longer than its frame kind allows")
    if not (any(c & CAN_EFF_FLAG for c, _, _ in cases) and any(not c & CAN_EFF_FLAG for c, _, _ in cases)):
        fails.append("cases cover both identifier kinds")
    if {len(d) for _, d, fd in cases if fd} != set(LENGTHS_FD):
        fails.append("cases cover every FD length")
    print("canloop selftest: 5 checks, %d failed" % len(fails))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--channels", default="can0,can1,can2")
    ap.add_argument("--count", type=int, default=200)
    ap.add_argument("--bitrate", type=int, default=500000)
    ap.add_argument("--dbitrate", type=int, default=2000000)
    ap.add_argument("--timeout", type=float, default=1.0)
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if os.geteuid() != 0:
        raise SystemExit("canloop: setting a CAN link's mode needs root")
    rc = 0
    for ifname in a.channels.split(","):
        rc |= run_channel(ifname, a.count, a.bitrate, a.dbitrate, a.timeout)
    return rc


if __name__ == "__main__":
    sys.exit(main())

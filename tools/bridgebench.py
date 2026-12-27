#!/usr/bin/env python3
"""Latency and throughput of the stock Bridge, through arduino-router's socket.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python3 tools/bridgebench.py                        loopback through the router
    python3 tools/bridgebench.py --method NAME          call a method someone provides
    python3 tools/bridgebench.py --sizes 1,1024 --iters 500
    python tools/bridgebench.py --selftest              the codec, no board

The Phase 1 Bridge baseline in docs/PLAN.md. Runs ON the board, beside the
router, with Python's standard library only.

WRITTEN FROM DOCUMENTATION, NOT FROM THE ROUTER'S SOURCE. The protocol is
MessagePack remote procedure call (RPC) as the arduino-router README and its
msgpackrpc README describe it: a request is [0, id, method, params], a
response [1, id, error, result], a notification [2, method, params], and a
client provides a method by calling "$/register" with its name. The socket
path is not in that documentation; it is the `--unix-port` argument of the
board's own arduino-router service unit, read on the Ventuno Q on
2026-12-17. Nothing here was taken from the GPL-3.0 router code.

Two targets:

  loopback (default)  a second process of this script registers an echo
                      method, and this one calls it. Measures the router
                      and two Python clients: no serial link, no
                      microcontroller.
  --method NAME       calls NAME, provided by someone else (the MCU), with a
                      binary payload, and expects the payload back. With
                      --sink and --count, notifications are counted too.
  --mcu-calls         the reverse direction, with bench/bridge_echo on the
                      MCU: this script provides the cov_host_* methods,
                      asks the sketch to call them, and reads back the
                      timings the MCU took with its own clock.

For each payload size: call round trip (minimum, median, 99th percentile)
and the sequential call rate, then notifications sent back to back, with a
call behind them as a barrier, and how many arrived. A size the router
refuses is reported with its error, and the run continues.
"""
import argparse
import os
import socket
import struct
import subprocess
import sys
import threading
import time

DEFAULT_SOCKET = "/var/run/arduino-router.sock"
DEFAULT_SIZES = "1,16,256,1024,4096,16384,65536"
ECHO = "cov_bench_echo"
SINK = "cov_bench_sink"
COUNT = "cov_bench_count"
# What Linux provides when the MCU is the caller. The MCU sketch registers
# the cov_bench_* names itself, so a call it made to one of those would be
# routed back to the MCU.
HOST_NAMES = ("cov_host_echo", "cov_host_sink", "cov_host_count")
MCU_RUN = "cov_mcu_run"
MCU_RESULT = "cov_mcu_result"
REQUEST, RESPONSE, NOTIFY = 0, 1, 2


# ------------------------------------------------------------ MessagePack
# The subset the RPC uses: nil, booleans, integers, floats, strings, binary,
# arrays, maps; extension types decode to (code, bytes). Spec:
# https://github.com/msgpack/msgpack/blob/master/spec.md

class NeedMore(Exception):
    """The buffer ends inside an object."""


class U32(int):
    """An integer always sent as MessagePack uint 32 (0xce), never shorter.

    The MCU sketch's uint32_t parameters refused small values sent in the
    shortest form (fixint) with "Wrong type parameter", and accepted the
    same arguments in the wider forms; see docs/notes/bench/bridge.md."""


def pack(o):
    if isinstance(o, U32):
        return b"\xce" + struct.pack(">I", o)
    if o is None:
        return b"\xc0"
    if o is True:
        return b"\xc3"
    if o is False:
        return b"\xc2"
    if isinstance(o, int):
        if 0 <= o < 0x80:
            return bytes([o])
        if -32 <= o < 0:
            return struct.pack("b", o)
        for lo, hi, code, fmt in ((0, 0xFF, 0xCC, ">B"), (0, 0xFFFF, 0xCD, ">H"),
                                  (0, 0xFFFFFFFF, 0xCE, ">I"),
                                  (0, 0xFFFFFFFFFFFFFFFF, 0xCF, ">Q"),
                                  (-0x80, 0x7F, 0xD0, ">b"),
                                  (-0x8000, 0x7FFF, 0xD1, ">h"),
                                  (-0x80000000, 0x7FFFFFFF, 0xD2, ">i"),
                                  (-0x8000000000000000, 0x7FFFFFFFFFFFFFFF,
                                   0xD3, ">q")):
            if lo <= o <= hi:
                return bytes([code]) + struct.pack(fmt, o)
        raise ValueError("integer out of range: %d" % o)
    if isinstance(o, float):
        return b"\xcb" + struct.pack(">d", o)
    if isinstance(o, str):
        b = o.encode("utf-8")
        n = len(b)
        if n < 32:
            return bytes([0xA0 | n]) + b
        return _sized(n, 0xD9, 0xDA, 0xDB) + b
    if isinstance(o, (bytes, bytearray)):
        return _sized(len(o), 0xC4, 0xC5, 0xC6) + bytes(o)
    if isinstance(o, (list, tuple)):
        n = len(o)
        head = bytes([0x90 | n]) if n < 16 else _sized(n, None, 0xDC, 0xDD)
        return head + b"".join(pack(x) for x in o)
    if isinstance(o, dict):
        n = len(o)
        head = bytes([0x80 | n]) if n < 16 else _sized(n, None, 0xDE, 0xDF)
        return head + b"".join(pack(k) + pack(v) for k, v in o.items())
    raise TypeError("cannot pack %r" % type(o))


def _sized(n, c8, c16, c32):
    if c8 is not None and n < 0x100:
        return bytes([c8, n])
    if n < 0x10000:
        return bytes([c16]) + struct.pack(">H", n)
    return bytes([c32]) + struct.pack(">I", n)


def unpack(buf, i=0):
    """One object from buf at i: (object, next index). Raises NeedMore."""
    def take(n):
        if i + n > len(buf):
            raise NeedMore()
        return bytes(buf[i:i + n])

    if i >= len(buf):
        raise NeedMore()
    c = buf[i]
    i += 1
    if c < 0x80:
        return c, i
    if c >= 0xE0:
        return c - 0x100, i
    if 0x80 <= c <= 0x8F:
        return _map(buf, i, c & 0x0F)
    if 0x90 <= c <= 0x9F:
        return _array(buf, i, c & 0x0F)
    if 0xA0 <= c <= 0xBF:
        n = c & 0x1F
        return take(n).decode("utf-8"), i + n
    if c == 0xC0:
        return None, i
    if c == 0xC2:
        return False, i
    if c == 0xC3:
        return True, i
    fixed = {0xCA: ">f", 0xCB: ">d", 0xCC: ">B", 0xCD: ">H", 0xCE: ">I",
             0xCF: ">Q", 0xD0: ">b", 0xD1: ">h", 0xD2: ">i", 0xD3: ">q"}
    if c in fixed:
        size = struct.calcsize(fixed[c])
        return struct.unpack(fixed[c], take(size))[0], i + size
    lens = {0xC4: 1, 0xC5: 2, 0xC6: 4, 0xD9: 1, 0xDA: 2, 0xDB: 4,
            0xDC: 2, 0xDD: 4, 0xDE: 2, 0xDF: 4, 0xC7: 1, 0xC8: 2, 0xC9: 4}
    if c in lens:
        w = lens[c]
        n = int.from_bytes(take(w), "big")
        i += w
        if c in (0xDC, 0xDD):
            return _array(buf, i, n)
        if c in (0xDE, 0xDF):
            return _map(buf, i, n)
        if c in (0xC7, 0xC8, 0xC9):
            code = struct.unpack("b", take(1))[0]
            i += 1
            return (code, take(n)), i + n
        data = take(n)
        return (data.decode("utf-8") if c >= 0xD9 else data), i + n
    if 0xD4 <= c <= 0xD8:
        n = 1 << (c - 0xD4)
        code = struct.unpack("b", take(1))[0]
        i += 1
        return (code, take(n)), i + n
    raise ValueError("MessagePack byte 0x%02x is not used by the format" % c)


def _array(buf, i, n):
    out = []
    for _ in range(n):
        o, i = unpack(buf, i)
        out.append(o)
    return out, i


def _map(buf, i, n):
    out = {}
    for _ in range(n):
        k, i = unpack(buf, i)
        v, i = unpack(buf, i)
        out[k] = v
    return out, i


# ------------------------------------------------------------- connection

class Conn:
    def __init__(self, path, timeout):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(timeout)
        self.s.connect(path)
        self.buf = bytearray()
        self.next_id = 1

    def send(self, msg):
        self.s.sendall(pack(msg))

    def recv(self):
        while True:
            try:
                msg, n = unpack(self.buf)
                del self.buf[:n]
                return msg
            except NeedMore:
                chunk = self.s.recv(1 << 20)
                if not chunk:
                    raise ConnectionError("the router closed the connection")
                self.buf += chunk

    def call(self, method, params):
        msgid = self.next_id
        self.next_id = (self.next_id + 1) & 0xFFFFFFFF
        self.send([REQUEST, msgid, method, params])
        while True:
            msg = self.recv()
            if msg[0] == RESPONSE and msg[1] == msgid:
                return msg[2], msg[3]

    def close(self):
        self.s.close()


def provider(path, timeout, ready, stop, names=(ECHO, SINK, COUNT)):
    """Serve an echo, a counted sink and the count, under `names`."""
    echo_name, sink_name, count_name = names
    c = Conn(path, timeout)
    for name in names:
        err, _ = c.call("$/register", [name])
        if err is not None:
            ready.append("register %s: %r" % (name, err))
            return
    c.s.settimeout(0.5)
    ready.append("ok")
    sunk = 0
    while not stop.is_set():
        try:
            msg = c.recv()
        except socket.timeout:
            continue
        except (ConnectionError, OSError):
            break
        if msg[0] == NOTIFY and msg[1] == sink_name:
            sunk += 1
        elif msg[0] == REQUEST:
            result = msg[3][0] if msg[2] == echo_name and msg[3] else sunk
            if msg[2] == count_name:
                sunk = 0
            c.send([RESPONSE, msg[1], None, result])
    c.close()


class PrintReady(list):
    """The provider's ready report, as a line on stdout for the parent."""

    def append(self, item):
        print("ready " + item, flush=True)


def pct(sorted_ns, p):
    return sorted_ns[min(len(sorted_ns) - 1, (len(sorted_ns) * p) // 100)]


def mcu_calls(c, size, iters, notifies, timeout):
    """Have the MCU sketch call Linux: queue a run, wait for its result."""
    err, ok = c.call(MCU_RUN, [U32(size), U32(iters), U32(notifies)])
    if err is not None or ok is not True:
        print("mcu size=%d run refused: %r" % (size, err if err is not None else ok))
        return
    deadline = time.monotonic() + timeout + iters * 0.05
    while True:
        err, r = c.call(MCU_RESULT, [])
        if err is not None:
            print("mcu size=%d result error %r" % (size, err))
            return
        if r and r[0] == 3:
            break
        if time.monotonic() > deadline:
            print("mcu size=%d no result: state %r" % (size, r[0] if r else None))
            return
        time.sleep(0.05)
    _, rsize, riters, errors, mn, med, p99, rnot, not_us = r
    err, got = c.call(HOST_NAMES[2], [])
    print("mcu call size=%d iters=%d errors=%d min_us=%d median_us=%d p99_us=%d"
          % (rsize, riters, errors, mn, med, p99))
    print("mcu notify size=%d sent=%d received=%s mcu_send_us=%d"
          % (rsize, rnot, got if err is None else "error %r" % (err,), not_us))


def bench_size(c, method, sink, size, iters, notifies, count):
    payload = os.urandom(size)
    ns = []
    t_all = time.perf_counter_ns()
    for _ in range(iters):
        t0 = time.perf_counter_ns()
        err, result = c.call(method, [payload])
        ns.append(time.perf_counter_ns() - t0)
        if err is not None:
            print("call size=%d error %r" % (size, err))
            return
        if result != payload:
            print("call size=%d FAIL: the payload came back different" % size)
            return
    total_s = (time.perf_counter_ns() - t_all) / 1e9
    ns.sort()
    print("call size=%d iters=%d min_us=%.1f median_us=%.1f p99_us=%.1f "
          "calls_per_s=%.0f payload_mb_per_s_each_way=%.3f"
          % (size, iters, ns[0] / 1e3, pct(ns, 50) / 1e3, pct(ns, 99) / 1e3,
             iters / total_s, size * iters / total_s / 1e6))

    if sink is None:
        return
    t0 = time.perf_counter_ns()
    for _ in range(notifies):
        c.send([NOTIFY, sink, [payload]])
    err, got = c.call(count, []) if count else (None, None)
    secs = (time.perf_counter_ns() - t0) / 1e9
    if err is not None:
        print("notify size=%d barrier error %r" % (size, err))
        return
    print("notify size=%d sent=%d received=%s seconds=%.3f payload_mb_per_s=%.3f"
          % (size, notifies, got if count else "(not counted)", secs,
             size * notifies / secs / 1e6))


def selftest():
    fails = []
    cases = [None, True, False, 0, 1, 127, 128, 255, 256, 65535, 65536,
             2**32 - 1, 2**32, 2**64 - 1, -1, -32, -33, -128, -129, -2**31,
             -2**63, 1.5, "", "a" * 31, "b" * 32, "c" * 300, "\u00e9t\u00e9",
             b"", b"\x00" * 300, b"\xff" * 70000, [], list(range(15)),
             list(range(16)), {"k": [1, {"n": None}]},
             [REQUEST, 7, "$/register", ["ping"]]]
    for o in cases:
        enc = pack(o)
        dec, n = unpack(enc)
        if dec != o or n != len(enc):
            fails.append("round trip %r" % (o,)[:60])
        for cut in range(len(enc) if len(enc) < 400 else 3):
            try:
                unpack(enc[:cut])
                fails.append("decoded a truncated %r" % (o,)[:60])
                break
            except NeedMore:
                pass
    # Byte layouts written out in the specification, not produced by pack().
    known = [(b"\x93\x01\xa1a\xc0", [1, "a", None]),
             (b"\xcd\x01\x00", 256), (b"\xd0\x80", -128),
             (b"\xc4\x02\x01\x02", b"\x01\x02"),
             (b"\x81\xa1k\xc3", {"k": True}),
             (b"\xd4\x05\x2a", (5, b"\x2a"))]
    for enc, want in known:
        got, n = unpack(enc)
        if got != want or n != len(enc):
            fails.append("spec bytes %r" % enc)
    if pack([U32(1), U32(500)]) != b"\x92\xce\x00\x00\x00\x01\xce\x00\x00\x01\xf4":
        fails.append("U32 layout")
    if pack([REQUEST, 50, "$/register", ["ping"]]) != (
            b"\x94\x00\x32\xaa$/register\x91\xa4ping"):
        fails.append("request layout")
    try:
        unpack(b"\xc1")
        fails.append("accepted 0xc1, which the format never uses")
    except ValueError:
        pass
    for f in fails:
        print("FAIL  " + f)
    print("bridgebench selftest: %d case(s), %d failed"
          % (len(cases) + len(known) + 3, len(fails)))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--serve", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--socket", default=DEFAULT_SOCKET)
    ap.add_argument("--method", help="call this method instead of the loopback echo")
    ap.add_argument("--sink", help="with --method: a method that takes notifications")
    ap.add_argument("--count", help="with --sink: a method returning how many arrived")
    ap.add_argument("--mcu-calls", action="store_true",
                    help="the MCU sketch calls Linux (bench/bridge_echo)")
    ap.add_argument("--names", help=argparse.SUPPRESS)
    ap.add_argument("--sizes", default=DEFAULT_SIZES)
    ap.add_argument("--iters", type=int, default=1000)
    ap.add_argument("--notifies", type=int, default=1000)
    ap.add_argument("--timeout", type=float, default=5.0)
    a = ap.parse_args()
    if a.selftest:
        return selftest()

    if a.serve:
        names = tuple(a.names.split(",")) if a.names else (ECHO, SINK, COUNT)
        provider(a.socket, a.timeout, PrintReady(), threading.Event(), names)
        return 0

    # The loopback provider is a separate process, not a thread: two threads
    # share Python's interpreter lock, so each call would also time the
    # hand-over between them, and the number would describe this script.
    server = None
    if not a.method:
        names = HOST_NAMES if a.mcu_calls else (ECHO, SINK, COUNT)
        server = subprocess.Popen(
            [sys.executable, os.path.abspath(__file__), "--serve",
             "--socket", a.socket, "--timeout", str(a.timeout),
             "--names", ",".join(names)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        line = server.stdout.readline().strip()
        if line != "ready ok":
            print("bridgebench: the loopback provider did not start: %s"
                  % (line or "no output"), file=sys.stderr)
            server.kill()
            return 1
    method = a.method or ECHO
    sink = a.sink if a.method else SINK

    count = a.count if a.method else COUNT
    target = ("mcu calls linux" if a.mcu_calls
              else "method " + a.method if a.method else "loopback")
    print("bridgebench %s socket=%s target=%s"
          % (time.strftime("%Y-%m-%d %H:%M:%S%z"), a.socket, target))
    c = Conn(a.socket, a.timeout)
    try:
        for size in [int(s) for s in a.sizes.split(",")]:
            if a.mcu_calls:
                mcu_calls(c, size, a.iters, a.notifies, a.timeout)
            else:
                bench_size(c, method, sink, size, a.iters, a.notifies, count)
    except (socket.timeout, ConnectionError) as e:
        print("bridgebench: stopped: %s" % e)
        return 1
    finally:
        c.close()
        if server:
            server.terminate()
            server.wait(5)
    return 0


if __name__ == "__main__":
    sys.exit(main())

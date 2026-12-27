#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""The handshake lines between the MCU and Linux, from Linux user space.

Phase 5 in docs/PLAN.md. Runs on the board as a member of groups `gpiod`
and `plugdev`. No library: the GPIO character device's version 2 interface
through ioctl, and the bulk link through cov.usblink.

    ready   MCU PG14 -> GPIO 96   high while the bulk link is configured
    wake    GPIO 63 -> MCU PG12   high while this tool is listening
    attn    MCU PG10 -> GPIO 92   high while a block waits; rising edge only
    button  MCU PG9 -> GPIO 69    high while the power button is pressed

Every wait on attention blocks in the kernel on an edge event. Ready is the
exception: GPIO 96 raises no interrupt on this board, so `ready` polls its
level every millisecond, and nothing else reads it. PG9, the one other line
that interrupts Linux, follows the power button, as on the stock firmware.

    cov handshake levels
    cov handshake idle --sec 60
    cov handshake blocks --count 1000 --interval-ms 20 --size 64
    cov handshake burst --count 20 --size 64
    cov handshake wakegate
    cov handshake ready
    cov handshake --selftest

How it works: docs/notes/mcu/handshake.md.
"""

import argparse
import ctypes
import os
import select
import struct
import sys
import time

from . import usblink

CHIP = "/dev/gpiochip2"
READY, WAKE, ATTN, BUTTON = 96, 63, 92, 69
POLL_S = 0.001
CONSUMER = b"cov-handshake"

V_PEND, V_TAKE, V_HSSTAT = 0x06, 0x07, 0x08     # shared/linkverb.h
HS_STREAM = 2                                    # mcu/src/handshake.h

# The GPIO character device's version 2 interface. Layout and numbers as
# go-gpiocdev's uapi package and linux-raw-sys give them (docs/PROVENANCE.md).
F_INPUT, F_OUTPUT = 1 << 2, 1 << 3
F_EDGE_RISING, F_EDGE_FALLING = 1 << 4, 1 << 5
F_BIAS_PULL_DOWN = 1 << 9
ATTR_OUTPUT_VALUES = 2
EV_RISING, EV_FALLING = 1, 2


class _Attr(ctypes.Structure):
    _fields_ = [("id", ctypes.c_uint32), ("pad", ctypes.c_uint32), ("value", ctypes.c_uint64)]


class _ConfigAttr(ctypes.Structure):
    _fields_ = [("attr", _Attr), ("mask", ctypes.c_uint64)]


class _Config(ctypes.Structure):
    _fields_ = [("flags", ctypes.c_uint64), ("num_attrs", ctypes.c_uint32),
                ("pad", ctypes.c_uint32 * 5), ("attrs", _ConfigAttr * 10)]


class _Request(ctypes.Structure):
    _fields_ = [("offsets", ctypes.c_uint32 * 64), ("consumer", ctypes.c_char * 32),
                ("config", _Config), ("num_lines", ctypes.c_uint32),
                ("event_buffer_size", ctypes.c_uint32), ("pad", ctypes.c_uint32 * 5),
                ("fd", ctypes.c_int32)]


class _Values(ctypes.Structure):
    _fields_ = [("bits", ctypes.c_uint64), ("mask", ctypes.c_uint64)]


EVENT = struct.Struct("<QIIII24x")   # timestamp_ns id offset seqno line_seqno


def _iowr(nr, size):
    return (3 << 30) | (size << 16) | (0xB4 << 8) | nr


GET_LINE = _iowr(0x07, ctypes.sizeof(_Request))
GET_VALUES = _iowr(0x0E, ctypes.sizeof(_Values))
SET_VALUES = _iowr(0x0F, ctypes.sizeof(_Values))


class Lines:
    """One request for a set of lines, all inputs or all outputs."""

    def __init__(self, chip_fd, offsets, flags, values=0):
        import fcntl
        self._fcntl = fcntl
        r = _Request()
        for i, o in enumerate(offsets):
            r.offsets[i] = o
        r.num_lines = len(offsets)
        r.consumer = CONSUMER
        r.config.flags = flags
        if flags & F_OUTPUT:
            r.config.num_attrs = 1
            r.config.attrs[0].attr.id = ATTR_OUTPUT_VALUES
            r.config.attrs[0].attr.value = values
            r.config.attrs[0].mask = (1 << len(offsets)) - 1
        fcntl.ioctl(chip_fd, GET_LINE, r)
        self.fd = r.fd
        self.offsets = list(offsets)

    def get(self):
        v = _Values(0, (1 << len(self.offsets)) - 1)
        self._fcntl.ioctl(self.fd, GET_VALUES, v)
        return [(v.bits >> i) & 1 for i in range(len(self.offsets))]

    def set(self, values):
        v = _Values(sum(b << i for i, b in enumerate(values)), (1 << len(self.offsets)) - 1)
        self._fcntl.ioctl(self.fd, SET_VALUES, v)

    def events(self, timeout_s):
        """Edge events, waiting up to timeout_s for the first; [] if none."""
        r, _, _ = select.select([self.fd], [], [], timeout_s)
        if not r:
            return []
        data = os.read(self.fd, EVENT.size * 64)
        return [EVENT.unpack_from(data, i)[:3]
                for i in range(0, len(data) - EVENT.size + 1, EVENT.size)]

    def close(self):
        os.close(self.fd)


# The input device interface, as holoplot/go-evdev (MIT) gives it: an event
# is a time value of two longs, then type, code and value; EVIOCGKEY reads
# every key's state as a bitmap of KEY_MAX bytes (docs/PROVENANCE.md).
INPUT_EVENT = struct.Struct("<qqHHi")
EV_KEY, KEY_SLEEP, KEY_MAX = 1, 142, 0x2FF
EVIOCGKEY = (2 << 30) | (KEY_MAX << 16) | (ord("E") << 8) | 0x18
KEY_DEVICE = "gpio-keys"


def key_device(name=KEY_DEVICE):
    """/dev/input/eventN whose device is named NAME, or None."""
    base = "/sys/class/input"
    for d in sorted(os.listdir(base)) if os.path.isdir(base) else []:
        try:
            with open(os.path.join(base, d, "device", "name")) as f:
                if d.startswith("event") and f.read().strip() == name:
                    return "/dev/input/" + d
        except OSError:
            continue
    return None


def key_edges(data, code, offset):
    """(timestamp_ns, EV_RISING or EV_FALLING, offset) for each press or
    release of CODE in raw input events; repeats and other events skipped."""
    out = []
    for i in range(0, len(data) - INPUT_EVENT.size + 1, INPUT_EVENT.size):
        sec, usec, etype, ecode, value = INPUT_EVENT.unpack_from(data, i)
        if etype == EV_KEY and ecode == code and value in (0, 1):
            out.append((sec * 1000000000 + usec * 1000,
                        EV_RISING if value == 1 else EV_FALLING, offset))
    return out


def level_edges(prev, samples):
    """(timestamp_ns, EV_RISING or EV_FALLING, None) for each change in
    SAMPLES, a list of (timestamp_ns, level), starting from level PREV."""
    out = []
    for t, v in samples:
        if v != prev:
            out.append((t, EV_RISING if v else EV_FALLING, None))
            prev = v
    return out


class PolledLine:
    """An input line read by level, for a line that raises no interrupt:
    events() polls every POLL_S and reports each change as an edge. Same
    methods as Lines."""

    def __init__(self, chip_fd, offset):
        self.line = Lines(chip_fd, [offset], F_INPUT | F_BIAS_PULL_DOWN)
        self.offsets = [offset]
        self.level = self.line.get()[0]

    def get(self):
        return self.line.get()

    def events(self, timeout_s):
        """Changes seen within timeout_s, stopping at the first; [] if none."""
        deadline = time.monotonic() + timeout_s
        while True:
            v = self.line.get()[0]
            got = level_edges(self.level, [(time.monotonic_ns(), v)])
            self.level = v
            if got or time.monotonic() >= deadline:
                return [(t, e, self.offsets[0]) for t, e, _ in got]
            time.sleep(POLL_S)

    def close(self):
        self.line.close()


class KeyLine:
    """A line the kernel's key driver holds, read through its input device:
    a press is a rising edge, a release a falling one. Same methods as Lines.
    See docs/notes/mcu/handshake.md, "The power button and GPIO 69"."""

    def __init__(self, path, code, offset):
        import fcntl
        self._fcntl = fcntl
        self.fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
        self.code, self.offsets, self.path = code, [offset], path

    def get(self):
        bits = bytearray(KEY_MAX)
        self._fcntl.ioctl(self.fd, EVIOCGKEY, bits, True)
        return [(bits[self.code // 8] >> (self.code % 8)) & 1]

    def events(self, timeout_s):
        """Edge events, waiting up to timeout_s for the first; [] if none."""
        r, _, _ = select.select([self.fd], [], [], timeout_s)
        if not r:
            return []
        data = b""
        while True:
            try:
                chunk = os.read(self.fd, INPUT_EVENT.size * 64)
            except BlockingIOError:
                break
            if not chunk:
                break
            data += chunk
        return key_edges(data, self.code, self.offsets[0])

    def close(self):
        os.close(self.fd)


class Handshake:
    def __init__(self):
        self.chip = os.open(CHIP, os.O_RDWR)
        self.ready = PolledLine(self.chip, READY)
        self.attn = Lines(self.chip, [ATTN], F_INPUT | F_EDGE_RISING | F_BIAS_PULL_DOWN)
        self.wake = Lines(self.chip, [WAKE], F_OUTPUT, 0)
        try:
            self.button = Lines(self.chip, [BUTTON], F_INPUT | F_EDGE_RISING
                                | F_EDGE_FALLING | F_BIAS_PULL_DOWN)
            self.button_via = "gpio"
        except OSError as e:
            # Kernels from 6.8.0-1093-qcom give GPIO 69 to the key driver as
            # a Sleep button. See docs/notes/mcu/handshake.md,
            # "The power button and GPIO 69".
            dev = key_device()
            if e.errno != 16 or dev is None:
                raise
            self.button = KeyLine(dev, KEY_SLEEP, BUTTON)
            self.button_via = "key device " + dev

    def close(self):
        for x in (self.ready, self.attn, self.wake, self.button):
            x.close()
        os.close(self.chip)


def irq_count(gpio):
    """This line's interrupt count from /proc/interrupts, summed over CPUs,
    with the row it came from; (None, None) if no row names it."""
    with open("/proc/interrupts") as f:
        ncpu = len(f.readline().split())
        for row in f:
            if CONSUMER.decode() in row and (" %d " % gpio) in row:
                cells = row.split()
                return sum(int(x) for x in cells[1:1 + ncpu]), row.strip()
    return None, None


def hsstat(link, reset=False):
    r = link.call(V_HSSTAT, bytes([1 if reset else 0]))
    if r is None or r[0] != usblink.S_OK or len(r[1]) != 45:
        raise IOError("hsstat reply %r" % (r,))
    lv = r[1][0]
    v = struct.unpack("<11I", r[1][1:])
    keys = ("attn_raises", "wake_rises", "wake_falls", "made", "dropped", "taken",
            "takes", "send_failures", "ready_changes", "loop_wakes", "queued")
    d = dict(zip(keys, v))
    d.update(ready=lv & 1, wake=(lv >> 1) & 1, attn=(lv >> 2) & 1)
    return d


class Blocks:
    """Checks blocks as they arrive: in order, none repeated, data intact."""

    def __init__(self):
        self.n = self.lost = self.late = self.bad = 0
        self.expect = None

    def chunk(self, ftype, p):
        if ftype != usblink.T_CHUNK or len(p) < usblink.HDR or p[0] != HS_STREAM:
            raise IOError("not a block: type 0x%02x" % ftype)
        seq = struct.unpack_from("<I", p, 1)[0]
        self.n += 1
        if self.expect is not None:
            ahead = (seq - self.expect) & 0xFFFFFFFF
            if ahead < 0x80000000:
                self.lost += ahead
            else:
                self.late += 1
                return
        self.expect = (seq + 1) & 0xFFFFFFFF
        if p[usblink.HDR:] != usblink.pattern(seq, len(p) - usblink.HDR):
            self.bad += 1


def drain(link, rx):
    """take until nothing remains; the number of take calls."""
    calls = 0
    while True:
        r = link.call(V_TAKE, b"\x00", timeout_s=5, on_other=rx.chunk)
        calls += 1
        if r is None or r[0] != usblink.S_OK or len(r[1]) != 4:
            raise IOError("take reply %r" % (r,))
        if struct.unpack("<HH", r[1])[1] == 0:
            return calls


def open_link():
    found = usblink.find_interface()
    if found is None:
        raise IOError("the MCU's bulk link is not on the bus")
    return usblink.Link(found)


def m_levels(hs, link, a):
    print("ready=%d attn=%d wake(ours)=%d button=%d button_via=%s"
          % (hs.ready.get()[0], hs.attn.get()[0], hs.wake.get()[0], hs.button.get()[0],
             hs.button_via))
    print("mcu %s" % hsstat(link))
    return 0


def m_idle(hs, link, a):
    """Listen with nothing pending: no edge, no transfer, no MCU wake."""
    hs.wake.set([1])
    time.sleep(0.2)
    before = hsstat(link, reset=True)
    io0 = usblink_io(link)
    irq0, row = irq_count(ATTN)
    ru0 = os.times()
    ctx0 = ctx_switches()
    t0 = time.monotonic()
    ev = hs.attn.events(a.sec)
    waited = time.monotonic() - t0
    ctx1 = ctx_switches()
    ru1 = os.times()
    irq1, _ = irq_count(ATTN)
    after = hsstat(link)
    io1 = usblink_io(link)
    hs.wake.set([0])
    cpu_ms = ((ru1.user - ru0.user) + (ru1.system - ru0.system)) * 1e3
    irq_d = None if irq0 is None else irq1 - irq0
    # Between the two hsstat calls the link carried only the second one:
    # one request out, one reply in. The MCU's main loop wakes for the
    # request arriving and again when the reply's transfer completes
    # (usb_link.c wakes it then, for a sender waiting on a free slot), so
    # two wakes, however long the window: anything more woke it while idle.
    print("idle sec=%.1f attn_events=%d attn_irqs=%s mcu_loop_wakes=%d mcu_attn_raises=%d "
          "our_cpu_ms=%.1f our_ctx_switches=%d our_calls=%d"
          % (waited, len(ev), irq_d, after["loop_wakes"], after["attn_raises"], cpu_ms,
             ctx1 - ctx0, io1 - io0))
    if row is not None:
        print("irq row: %s" % row)
    good = (len(ev) == 0 and irq_d == 0 and after["loop_wakes"] == 2
            and after["attn_raises"] == 0)
    print("idle %s" % ("PASS" if good else "FAIL"))
    return 0 if good else 1


def usblink_io(link):
    """Frames this process has written; the link's own count of its calls."""
    return link.seq


def ctx_switches():
    with open("/proc/self/status") as f:
        return sum(int(l.split()[1]) for l in f
                   if l.startswith(("voluntary_ctxt_switches", "nonvoluntary_ctxt_switches")))


def m_blocks(hs, link, a):
    """One block at a time, spaced: each costs exactly one rising edge."""
    rx = Blocks()
    hs.wake.set([1])
    time.sleep(0.2)
    hsstat(link, reset=True)
    irq0, row = irq_count(ATTN)
    r = link.call(V_PEND, struct.pack("<IHH", a.count, a.interval_ms, a.size))
    if r is None or r[0] != usblink.S_OK:
        raise IOError("pend reply %r" % (r,))
    edges = takes = 0
    lat = []
    deadline = time.monotonic() + a.count * a.interval_ms / 1e3 + 10
    while rx.n + rx.lost < a.count and time.monotonic() < deadline:
        ev = hs.attn.events(max(0.0, deadline - time.monotonic()))
        for ts, eid, _ in ev:
            if eid == EV_RISING:
                edges += 1
        if ev:
            t = time.monotonic_ns()
            takes += drain(link, rx)
            lat.append((time.monotonic_ns() - t) / 1e3)
    time.sleep(0.1)
    ev = hs.attn.events(0)
    edges += sum(1 for _, eid, _ in ev if eid == EV_RISING)
    irq1, _ = irq_count(ATTN)
    s = hsstat(link)
    hs.wake.set([0])
    irq_d = None if irq0 is None else irq1 - irq0
    lat.sort()
    print("blocks count=%d interval_ms=%d size=%d received=%d lost=%d late=%d bad_data=%d "
          "linux_rising_edges=%d attn_irqs=%s mcu_attn_raises=%d mcu_made=%d mcu_dropped=%d "
          "mcu_taken=%d take_calls=%d drain_us_median=%.0f drain_us_p99=%.0f"
          % (a.count, a.interval_ms, a.size, rx.n, rx.lost, rx.late, rx.bad, edges, irq_d,
             s["attn_raises"], s["made"], s["dropped"], s["taken"], takes,
             lat[len(lat) // 2] if lat else 0, lat[min(len(lat) - 1, len(lat) * 99 // 100)]
             if lat else 0))
    if row is not None:
        print("irq row: %s" % row)
    good = (rx.n == a.count and rx.lost == 0 and rx.late == 0 and rx.bad == 0
            and edges == a.count and irq_d == a.count and s["attn_raises"] == a.count
            and s["dropped"] == 0)
    print("blocks %s" % ("PASS" if good else "FAIL"))
    return 0 if good else 1


def m_burst(hs, link, a):
    """Many blocks queued at once: one edge, all of them drained."""
    rx = Blocks()
    hs.wake.set([1])
    time.sleep(0.2)
    hsstat(link, reset=True)
    r = link.call(V_PEND, struct.pack("<IHH", a.count, 0, a.size))
    if r is None or r[0] != usblink.S_OK:
        raise IOError("pend reply %r" % (r,))
    ev = hs.attn.events(2.0)
    edges = sum(1 for _, eid, _ in ev if eid == EV_RISING)
    takes = drain(link, rx) if ev else 0
    time.sleep(0.1)
    edges += sum(1 for _, eid, _ in hs.attn.events(0) if eid == EV_RISING)
    s = hsstat(link)
    hs.wake.set([0])
    print("burst count=%d size=%d received=%d lost=%d bad_data=%d mcu_dropped=%d "
          "linux_rising_edges=%d mcu_attn_raises=%d take_calls=%d"
          % (a.count, a.size, rx.n, rx.lost, rx.bad, s["dropped"], edges, s["attn_raises"],
             takes))
    # Every block made arrives intact; gaps only where the MCU dropped, and a
    # drop after the last block kept leaves no later block to show a gap.
    good = (rx.n == s["made"] and rx.n + s["dropped"] == a.count
            and rx.lost <= s["dropped"] and rx.late == 0 and rx.bad == 0
            and edges == 1 and s["attn_raises"] == 1)
    print("burst %s" % ("PASS" if good else "FAIL"))
    return 0 if good else 1


def m_wakegate(hs, link, a):
    """Blocks made while nobody listens raise nothing until wake rises."""
    rx = Blocks()
    hs.wake.set([0])
    time.sleep(0.2)
    hsstat(link, reset=True)
    r = link.call(V_PEND, struct.pack("<IHH", 5, 0, 16))
    if r is None or r[0] != usblink.S_OK:
        raise IOError("pend reply %r" % (r,))
    quiet = hs.attn.events(1.0)
    mid = hsstat(link)
    hs.wake.set([1])
    ev = hs.attn.events(2.0)
    edges = sum(1 for _, eid, _ in ev if eid == EV_RISING)
    if ev:
        drain(link, rx)
    s = hsstat(link)
    hs.wake.set([0])
    time.sleep(0.1)
    s2 = hsstat(link)
    print("wakegate edges_while_not_listening=%d queued_then=%d edges_after_wake=%d "
          "received=%d mcu_wake_rises=%d mcu_wake_falls=%d"
          % (len(quiet), mid["queued"], edges, rx.n, s2["wake_rises"], s2["wake_falls"]))
    good = (len(quiet) == 0 and mid["queued"] == 5 and edges == 1 and rx.n == 5
            and s2["wake_rises"] == 1 and s2["wake_falls"] == 1)
    print("wakegate %s" % ("PASS" if good else "FAIL"))
    return 0 if good else 1


def m_ready(hs, link, a):
    """Reset the MCU: ready falls, then rises once when the link is back."""
    import mcuflash
    link.close()
    hs.ready.events(0)
    t0 = time.monotonic()
    mcuflash.pulse_reset()
    falls = rises = 0
    t_rise = None
    deadline = t0 + 30
    while rises == 0 and time.monotonic() < deadline:
        for _, eid, _ in hs.ready.events(max(0.0, deadline - time.monotonic())):
            if eid == EV_FALLING:
                falls += 1
            else:
                rises += 1
                t_rise = time.monotonic() - t0
    extra = []
    settle = time.monotonic() + 0.5
    while time.monotonic() < settle:
        extra += hs.ready.events(max(0.0, settle - time.monotonic()))
    link2 = open_link()
    s = hsstat(link2)
    link2.close()
    print("ready falls=%d rises=%d extra_edges=%d rise_after_reset_s=%s level=%d "
          "mcu_ready_changes=%d read_by=level_every_%gms"
          % (falls, rises, len(extra), "%.2f" % t_rise if t_rise else None,
             hs.ready.get()[0], s["ready_changes"], POLL_S * 1000))
    good = falls >= 1 and rises == 1 and not extra and s["ready_changes"] == 1
    print("ready %s" % ("PASS" if good else "FAIL"))
    return 0 if good else 1


def selftest():
    checks = []

    def check(cond, name):
        checks.append((name, bool(cond)))

    # Sizes and numbers as linux-raw-sys lists them for aarch64.
    check(ctypes.sizeof(_Request) == 592, "line request is 592 bytes")
    check(EVENT.size == 48, "line event is 48 bytes")
    check(GET_LINE == 3260068871, "get-line ioctl number")
    check(GET_VALUES == 3222320142, "get-values ioctl number")
    check(SET_VALUES == 3222320143, "set-values ioctl number")
    check(_Request.config.offset == 288, "config follows offsets and consumer")
    check(_Request.fd.offset == 588, "fd is the last field")

    # The input device's numbers, as go-evdev gives them.
    check(INPUT_EVENT.size == 24, "input event is 24 bytes")
    check(EVIOCGKEY == 0x82FF4518, "key-state ioctl number")
    ev = (INPUT_EVENT.pack(5, 250, EV_KEY, KEY_SLEEP, 1)
          + INPUT_EVENT.pack(5, 250, 0, 0, 0)               # a sync event
          + INPUT_EVENT.pack(6, 0, EV_KEY, 102, 1)           # another key
          + INPUT_EVENT.pack(6, 500, EV_KEY, KEY_SLEEP, 2)   # a repeat
          + INPUT_EVENT.pack(7, 1, EV_KEY, KEY_SLEEP, 0))
    got = key_edges(ev, KEY_SLEEP, BUTTON)
    check(got == [(5000250000, EV_RISING, BUTTON), (7000001000, EV_FALLING, BUTTON)],
          "a press rises and a release falls; other events are skipped")
    check(key_edges(ev[:30], KEY_SLEEP, BUTTON) == [(5000250000, EV_RISING, BUTTON)],
          "a partial event at the end is not read")

    # Ready by level: each change is one edge, repeats are none.
    s = [(1, 0), (2, 0), (3, 1), (4, 1), (5, 0), (6, 1)]
    check(level_edges(0, s) == [(3, EV_RISING, None), (5, EV_FALLING, None),
                                (6, EV_RISING, None)],
          "polled levels give one edge per change")
    check(level_edges(1, [(1, 1), (2, 1)]) == [], "a steady level gives no edge")
    check(level_edges(1, [(1, 0)]) == [(1, EV_FALLING, None)],
          "a change from the level before the first sample counts")
    check(READY not in (69, 92) and BUTTON == 69 and ATTN == 92,
          "ready is off the two lines that interrupt; PG9's GPIO 69 is the button")
    check(WAKE == 63, "wake is PG12's GPIO 63, off PG13, which stock reads as Linux ready")

    rx = Blocks()
    for seq in (0, 1, 2, 4, 5):
        p = bytes([HS_STREAM]) + struct.pack("<I", seq) + usblink.pattern(seq, 8)
        rx.chunk(usblink.T_CHUNK, p)
    check(rx.n == 5 and rx.lost == 1 and rx.bad == 0, "a skipped block counts as lost")
    rx.chunk(usblink.T_CHUNK, bytes([HS_STREAM]) + struct.pack("<I", 3) + b"\0" * 8)
    check(rx.late == 1, "a block behind the newest counts as late")
    rx.chunk(usblink.T_CHUNK, bytes([HS_STREAM]) + struct.pack("<I", 6) + b"\xff" * 8)
    check(rx.bad == 1, "damaged data is counted")
    try:
        rx.chunk(usblink.T_CHUNK, bytes([1]) + struct.pack("<I", 7))
        check(False, "another stream's chunk is refused")
    except IOError:
        check(True, "another stream's chunk is refused")

    failed = [n for n, ok in checks if not ok]
    for n in failed:
        print("FAILED: " + n)
    print("selftest: %d of %d checks passed" % (len(checks) - len(failed), len(checks)))
    return 1 if failed else 0


def main():
    if "--selftest" in sys.argv[1:]:
        return selftest()
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = p.add_subparsers(dest="mode", required=True)
    sub.add_parser("levels")
    s = sub.add_parser("idle")
    s.add_argument("--sec", type=float, default=60)
    s = sub.add_parser("blocks")
    s.add_argument("--count", type=int, default=1000)
    s.add_argument("--interval-ms", type=int, default=20)
    s.add_argument("--size", type=int, default=64)
    s = sub.add_parser("burst")
    s.add_argument("--count", type=int, default=20)
    s.add_argument("--size", type=int, default=64)
    sub.add_parser("wakegate")
    sub.add_parser("ready")
    a = p.parse_args()
    hs = Handshake()
    link = open_link()
    try:
        return {"levels": m_levels, "idle": m_idle, "blocks": m_blocks, "burst": m_burst,
                "wakegate": m_wakegate, "ready": m_ready}[a.mode](hs, link, a)
    finally:
        try:
            link.close()
        except OSError:
            pass
        hs.close()


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""The MCU's own USB bulk interface, from Linux user space.

Phase 4 in docs/PLAN.md. No kernel module and no library: the interface is
claimed through usbfs (/dev/bus/usb) with three ioctl calls, and frames are
linkframe, the same as on the serial port. Run on the board:

    cov usblink whoami
    cov usblink lengths            # every frame length, both ways
    cov usblink latency --sizes 1,16,256,1000 --iters 1000
    cov usblink stream --count 20000 --size 1011
    cov usblink sink --count 20000 --size 1011
    cov usblink --selftest         # anywhere; no device

Every mode prints one result line per measurement and exits 1 on any check
error, so a run that "finished" is never mistaken for one that passed.
See docs/notes/mcu/usb_link.md.
"""

import argparse
import ctypes
import errno
import fcntl
import os
import select
import struct
import sys
import time

from . import linkframe

VID, PID = 0x1209, 0x0001
SUBCLASS, PROTOCOL = 0xC0, 0x01       # mcu/src/usb_link.h

T_REQUEST, T_REPLY = 0x83, 0x04       # shared/linkverb.h
T_CHUNK, T_SINK = 0x05, 0x85          # shared/linkstream.h
V_WHOAMI, V_ECHO, V_STREAM, V_SINKSTAT = 0x01, 0x03, 0x04, 0x05
S_OK, S_TOO_BIG = 0x00, 0x04
HDR = 5                                # stream(1) seq(4)
MAX_PAYLOAD = 1016                     # shared/linkframe.h

# usbfs. _IOC(dir, 'U', nr, size); the numbers as linux-raw-sys lists them
# for aarch64 (docs/PROVENANCE.md, "Linux user-space interfaces").
def _ioc(d, nr, size):
    return (d << 30) | (size << 16) | (ord("U") << 8) | nr


class _Bulk(ctypes.Structure):
    _fields_ = [("ep", ctypes.c_uint), ("len", ctypes.c_uint),
                ("timeout", ctypes.c_uint), ("data", ctypes.c_void_p)]


class _Urb(ctypes.Structure):
    """A queued transfer request, without the isochronous packet table."""
    _fields_ = [("type", ctypes.c_ubyte), ("endpoint", ctypes.c_ubyte),
                ("status", ctypes.c_int), ("flags", ctypes.c_uint),
                ("buffer", ctypes.c_void_p), ("buffer_length", ctypes.c_int),
                ("actual_length", ctypes.c_int), ("start_frame", ctypes.c_int),
                ("number_of_packets", ctypes.c_uint), ("error_count", ctypes.c_int),
                ("signr", ctypes.c_uint), ("usercontext", ctypes.c_void_p)]


USBDEVFS_BULK = _ioc(3, 2, ctypes.sizeof(_Bulk))
USBDEVFS_SUBMITURB = _ioc(2, 10, ctypes.sizeof(_Urb))
USBDEVFS_DISCARDURB = _ioc(0, 11, 0)
USBDEVFS_REAPURBNDELAY = _ioc(1, 13, ctypes.sizeof(ctypes.c_void_p))
USBDEVFS_CLAIMINTERFACE = _ioc(2, 15, 4)
USBDEVFS_RELEASEINTERFACE = _ioc(2, 16, 4)
URB_TYPE_BULK = 3
URB_ZERO_PACKET = 0x40

_libc_ioctl = None


def _ioctl_ptr(fd, request, ptr):
    """ioctl with the address itself. usbfs keeps a request's address and
    writes its status back there when it is reaped, and fcntl.ioctl passes a
    small buffer by copying it to a temporary one."""
    global _libc_ioctl
    if _libc_ioctl is None:
        f = ctypes.CDLL(None, use_errno=True).ioctl
        f.argtypes = (ctypes.c_int, ctypes.c_ulong, ctypes.c_void_p)
        f.restype = ctypes.c_int
        _libc_ioctl = f
    if _libc_ioctl(fd, request, ptr) != 0:
        e = ctypes.get_errno()
        raise OSError(e, os.strerror(e))


def _attr(path, name):
    try:
        with open(os.path.join(path, name)) as f:
            return f.read().strip()
    except OSError:
        return None


def zlp_after(n, mps):
    """Whether a send of n bytes needs a zero-length packet after it.

    The MCU receives into buffers of several packets and hands one on only
    when it fills or a short packet ends the transfer, so a send that fills
    its last packet would otherwise wait there for the next send. With the
    packet size unread (None), 64 decides: the MCU's bulk endpoints are 64
    bytes at full speed and 512 at high speed. See docs/notes/host/covlink.md,
    "Ending a send".
    """
    return n > 0 and n % (mps or 64) == 0


def find_interface(root="/sys/bus/usb/devices"):
    """(devnode, interface number, ep_in, ep_out, speed, OUT packet size)."""
    for dev in sorted(os.listdir(root)):
        d = os.path.join(root, dev)
        if _attr(d, "idVendor") != "%04x" % VID or _attr(d, "idProduct") != "%04x" % PID:
            continue
        for ifc in sorted(os.listdir(d)):
            i = os.path.join(d, ifc)
            if not ifc.startswith(dev + ":"):
                continue
            if (_attr(i, "bInterfaceClass") != "ff" or
                    _attr(i, "bInterfaceSubClass") != "%02x" % SUBCLASS or
                    _attr(i, "bInterfaceProtocol") != "%02x" % PROTOCOL):
                continue
            eps = {}
            out_mps = None
            for e in os.listdir(i):
                if e.startswith("ep_"):
                    p = os.path.join(i, e)
                    addr = int(_attr(p, "bEndpointAddress"), 16)
                    if _attr(p, "type") == "Bulk":
                        eps["in" if addr & 0x80 else "out"] = addr
                        mps = _attr(p, "wMaxPacketSize")
                        if not addr & 0x80 and mps:
                            out_mps = int(mps, 16) & 0x7FF or None
            node = "/dev/bus/usb/%03d/%03d" % (int(_attr(d, "busnum")), int(_attr(d, "devnum")))
            return (node, int(_attr(i, "bInterfaceNumber"), 16), eps.get("in"),
                    eps.get("out"), _attr(d, "speed"), out_mps)
    return None


class Link:
    def __init__(self, found):
        self.node, self.ifnum, self.ep_in, self.ep_out, self.speed, self.out_mps = found
        self.fd = os.open(self.node, os.O_RDWR)
        fcntl.ioctl(self.fd, USBDEVFS_CLAIMINTERFACE, struct.pack("I", self.ifnum))
        self.dec = linkframe.Decoder()
        self.rbuf = ctypes.create_string_buffer(16384)
        self.pending = []
        self.seq = 0
        self.abandoned = {}   # address: (request, buffer) of sends given up on

    def close(self):
        try:
            fcntl.ioctl(self.fd, USBDEVFS_RELEASEINTERFACE, struct.pack("I", self.ifnum))
        finally:
            os.close(self.fd)

    def write(self, data, timeout_ms=1000):
        """Send data as one request, with the zero-length packet in it when
        the send fills its last packet. Until cov 0.2.4 that packet was a
        second synchronous call, which cost nearly as much as the first. See
        docs/notes/host/covlink.md, "Ending a send"."""
        buf = ctypes.create_string_buffer(bytes(data), max(1, len(data)))
        urb = _Urb(type=URB_TYPE_BULK, endpoint=self.ep_out,
                   flags=URB_ZERO_PACKET if zlp_after(len(data), self.out_mps) else 0,
                   buffer=ctypes.addressof(buf), buffer_length=len(data))
        _ioctl_ptr(self.fd, USBDEVFS_SUBMITURB, ctypes.addressof(urb))
        if not self._reap(urb, timeout_ms):
            try:
                _ioctl_ptr(self.fd, USBDEVFS_DISCARDURB, ctypes.addressof(urb))
            except OSError:
                pass
            if not self._reap(urb, 1000):
                # The kernel still holds the address; keep the request
                # alive so a later reap writes into it and not into freed
                # memory.
                self.abandoned[ctypes.addressof(urb)] = (urb, buf)
            raise OSError(errno.ETIMEDOUT, "send of %d bytes timed out" % len(data))
        if urb.status != 0:
            raise OSError(-urb.status, os.strerror(-urb.status))
        if urb.actual_length != len(data):
            raise IOError("short write %d of %d" % (urb.actual_length, len(data)))

    def _reap(self, urb, timeout_ms):
        """Wait for urb to be handed back: False if it is not within
        timeout_ms. Reads here are synchronous calls, so the only requests
        this file has queued are sends."""
        got = ctypes.c_void_p()
        p = select.poll()
        p.register(self.fd, select.POLLOUT)
        deadline = time.monotonic() + timeout_ms / 1000.0
        while True:
            try:
                _ioctl_ptr(self.fd, USBDEVFS_REAPURBNDELAY, ctypes.addressof(got))
            except OSError as e:
                if e.errno != errno.EAGAIN:
                    raise
            else:
                if got.value == ctypes.addressof(urb):
                    return True
                if self.abandoned.pop(got.value, None) is None:
                    raise IOError("reaped a request this link did not queue")
                continue
            left = deadline - time.monotonic()
            if left <= 0:
                return False
            p.poll(max(1, int(left * 1000)))

    def read_frames(self, timeout_ms=1000):
        """The frames in one IN transfer; [] on timeout."""
        b = _Bulk(self.ep_in, len(self.rbuf), timeout_ms, ctypes.addressof(self.rbuf))
        try:
            n = fcntl.ioctl(self.fd, USBDEVFS_BULK, b)
        except OSError as e:
            if e.errno == errno.ETIMEDOUT:
                return []
            raise
        return self.dec.feed(self.rbuf.raw[:n])

    def next_frame(self, timeout_s=2.0):
        deadline = time.monotonic() + timeout_s
        while not self.pending:
            left = deadline - time.monotonic()
            if left <= 0:
                return None
            self.pending.extend(self.read_frames(max(1, int(left * 1000))))
        return self.pending.pop(0)

    def call(self, verb, args=b"", timeout_s=2.0, on_other=None):
        """(status, body), or None on timeout. Frames that are not the
        reply go to on_other, or are an error."""
        self.seq = (self.seq + 1) & 0xFF
        self.write(linkframe.encode(T_REQUEST, bytes([verb, self.seq]) + args))
        deadline = time.monotonic() + timeout_s
        while True:
            f = self.next_frame(max(0.0, deadline - time.monotonic()))
            if f is None:
                return None
            ftype, p = f
            if ftype == T_REPLY and len(p) >= 3 and p[0] == verb and p[1] == self.seq:
                return p[2], bytes(p[3:])
            if on_other is None:
                raise IOError("unexpected frame type 0x%02x" % ftype)
            on_other(ftype, p)


def pattern(seq, n):
    """A chunk's data: each byte says its own position after the low byte
    of its chunk's number (mcu/src/main.c, stream_verb)."""
    return bytes((seq + j) & 0xFF for j in range(n))


def pct(sorted_ns, p):
    return sorted_ns[min(len(sorted_ns) - 1, (len(sorted_ns) * p) // 100)]


# ------------------------------------------------------------------ modes

def m_whoami(link, a):
    r = link.call(V_WHOAMI)
    if r is None or r[0] != S_OK:
        print("whoami FAIL %r" % (r,))
        return 1
    print("whoami ok speed=%s body=%s" % (link.speed, r[1].decode("utf-8", "replace").strip()))
    return 0


def m_lengths(link, a):
    """Echo every argument length, so every request and reply frame length
    crosses the link. A reply must be status OK with the bytes intact, or
    TOO_BIG with no body when it cannot fit one frame."""
    errors = ok = big = 0
    top = MAX_PAYLOAD - 2
    for n in range(0, top + 1):
        data = os.urandom(n)
        r = link.call(V_ECHO, data)
        if r is not None and r[0] == S_OK and r[1] == data:
            ok += 1
        elif r is not None and r[0] == S_TOO_BIG and n > MAX_PAYLOAD - 3 and not r[1]:
            big += 1
        else:
            errors += 1
            if errors <= 5:
                print("lengths error n=%d reply=%r" % (n, None if r is None else (r[0], len(r[1]))))
    print("lengths args=0..%d ok=%d too_big=%d errors=%d request_frames=%d..%d reply_frames=%d..%d"
          % (top, ok, big, errors, linkframe.encoded_size(2), linkframe.encoded_size(top + 2),
             linkframe.encoded_size(3), linkframe.encoded_size(MAX_PAYLOAD)))
    return 1 if errors else 0


def m_latency(link, a):
    rc = 0
    for size in [int(s) for s in a.sizes.split(",")]:
        data = os.urandom(size)
        ns = []
        errors = 0
        t_all = time.perf_counter_ns()
        for _ in range(a.iters):
            t0 = time.perf_counter_ns()
            r = link.call(V_ECHO, data)
            ns.append(time.perf_counter_ns() - t0)
            if r is None or r[0] != S_OK or r[1] != data:
                errors += 1
        total_s = (time.perf_counter_ns() - t_all) / 1e9
        ns.sort()
        print("call size=%d iters=%d errors=%d min_us=%.1f median_us=%.1f p99_us=%.1f "
              "calls_per_s=%.0f MB_per_s_each_way=%.3f"
              % (size, a.iters, errors, ns[0] / 1e3, pct(ns, 50) / 1e3, pct(ns, 99) / 1e3,
                 a.iters / total_s, size * a.iters / total_s / 1e6))
        rc |= 1 if errors else 0
    return rc


def m_stream(link, a):
    rx = {"n": 0, "lost": 0, "late": 0, "bad": 0, "bytes": 0, "expect": None}

    def chunk(ftype, p):
        if ftype != T_CHUNK or len(p) < HDR or p[0] != 1:
            raise IOError("not a chunk: type 0x%02x" % ftype)
        seq = struct.unpack_from("<I", p, 1)[0]
        rx["n"] += 1
        if rx["expect"] is not None:
            ahead = (seq - rx["expect"]) & 0xFFFFFFFF
            if ahead < 0x80000000:
                rx["lost"] += ahead
            else:
                rx["late"] += 1
        if rx["expect"] is None or ((seq - rx["expect"]) & 0xFFFFFFFF) < 0x80000000:
            rx["expect"] = (seq + 1) & 0xFFFFFFFF
        if p[HDR:] != pattern(seq, len(p) - HDR):
            rx["bad"] += 1
        rx["bytes"] += len(p) - HDR

    t0 = time.perf_counter_ns()
    r = link.call(V_STREAM, struct.pack("<IHB", a.count, a.size, 0 if a.no_wait else 1),
                  timeout_s=60 + a.count * 0.01, on_other=chunk)
    host_s = (time.perf_counter_ns() - t0) / 1e9
    if r is None or r[0] != S_OK or len(r[1]) != 12:
        print("stream FAIL reply=%r received=%d gaps=%d late=%d bad_data=%d"
              % (r, rx["n"], rx["lost"], rx["late"], rx["bad"]))
        return 1
    sent, dropped, mcu_us = struct.unpack("<III", r[1])
    # The first chunk sets the origin, so a lost first chunk shows up as
    # received < sent rather than as a gap.
    missing = sent - rx["n"]
    print("stream count=%d size=%d wait=%d sent=%d dropped=%d received=%d gaps=%d late=%d "
          "bad_data=%d missing=%d mcu_ms=%.1f host_ms=%.1f MB_per_s=%.3f"
          % (a.count, a.size, 0 if a.no_wait else 1, sent, dropped, rx["n"], rx["lost"],
             rx["late"], rx["bad"], missing, mcu_us / 1e3, host_s * 1e3,
             rx["bytes"] / host_s / 1e6))
    # Every chunk sent arrives intact and in order; gaps only where the MCU
    # said it dropped (a drop at the very end leaves no later chunk to show it).
    # The MCU ends a waiting stream at its first send that times out.
    ended_early = sent + dropped < a.count
    good = (rx["bad"] == 0 and missing == 0 and rx["late"] == 0 and rx["lost"] <= dropped
            and not ended_early)
    return 0 if good else 1


def m_sink(link, a):
    r = link.call(V_SINKSTAT, b"\x01")      # read and reset
    if r is None or r[0] != S_OK:
        print("sink FAIL reset %r" % (r,))
        return 1
    frames = []
    for seq in range(a.count):
        p = bytes([1]) + struct.pack("<I", seq) + pattern(seq, a.size)
        frames.append(linkframe.encode(T_SINK, p))
    t0 = time.perf_counter_ns()
    for f in frames:
        link.write(f)
    r = link.call(V_SINKSTAT, b"\x00", timeout_s=30)
    host_s = (time.perf_counter_ns() - t0) / 1e9
    if r is None or r[0] != S_OK or len(r[1]) != 28:
        print("sink FAIL stat %r" % (r,))
        return 1
    rec, lost, late, nbytes, bad, crc, rdrop = struct.unpack("<7I", r[1])
    print("sink count=%d size=%d received=%d lost=%d late=%d bytes=%d bad_data=%d "
          "crc_errors=%d replies_dropped=%d host_ms=%.1f MB_per_s=%.3f"
          % (a.count, a.size, rec, lost, late, nbytes, bad, crc, rdrop, host_s * 1e3,
             nbytes / host_s / 1e6))
    good = rec == a.count and lost == 0 and late == 0 and bad == 0 and crc == 0 \
        and nbytes == a.count * a.size
    return 0 if good else 1


# --------------------------------------------------------------- selftest

def selftest():
    fails = []

    def check(cond, name):
        if not cond:
            fails.append(name)

    check(USBDEVFS_CLAIMINTERFACE == 0x8004550F, "claim ioctl number matches linux-raw-sys")
    want_bulk = 0xC0185502 if ctypes.sizeof(ctypes.c_void_p) == 8 else 0xC0105502
    check(USBDEVFS_BULK == want_bulk, "bulk ioctl number matches linux-raw-sys")
    if ctypes.sizeof(ctypes.c_void_p) == 8:
        check(ctypes.sizeof(_Urb) == 56, "a transfer request is 56 bytes, the size in the submit number")
        check(USBDEVFS_SUBMITURB == 2151175434, "submit ioctl number matches linux-raw-sys")
        check(USBDEVFS_REAPURBNDELAY == 1074287885, "reap ioctl number matches linux-raw-sys")
    check(USBDEVFS_DISCARDURB == 21771, "discard ioctl number matches linux-raw-sys")
    check(_Urb.flags.offset == 8 and _Urb.buffer.offset == 16 and _Urb.usercontext.offset == 48,
          "a transfer request lays out as nusb has it")
    check(pattern(255, 3) == b"\xff\x00\x01", "the data pattern wraps at a byte")
    check(pct([1, 2, 3, 4], 50) == 3 and pct([5], 99) == 5, "percentile picks from the sorted list")

    # find_interface against a fake sysfs tree: the CAN interface is also
    # vendor class and must not be chosen.
    import tempfile
    with tempfile.TemporaryDirectory() as root:
        def mk(path, **attrs):
            os.makedirs(os.path.join(root, path), exist_ok=True)
            for k, v in attrs.items():
                with open(os.path.join(root, path, k), "w") as f:
                    f.write(v + "\n")
        mk("1-1", idVendor="1209", idProduct="0001", busnum="1", devnum="7", speed="480")
        # Decoys that match on all but one field each, sorted ahead of it.
        for name, sub, proto in (("1.0", "00", "01"), ("1.1", "c0", "00")):
            mk("1-1/1-1:" + name, bInterfaceClass="ff", bInterfaceSubClass=sub,
               bInterfaceProtocol=proto, bInterfaceNumber="0" + name[-1])
            mk("1-1/1-1:%s/ep_81" % name, bEndpointAddress="81", type="Bulk")
        mk("1-1/1-1:1.2", bInterfaceClass="ff", bInterfaceSubClass="00",
           bInterfaceProtocol="00", bInterfaceNumber="02")
        mk("1-1/1-1:1.2/ep_81", bEndpointAddress="81", type="Bulk")
        mk("1-1/1-1:1.3", bInterfaceClass="ff", bInterfaceSubClass="c0",
           bInterfaceProtocol="01", bInterfaceNumber="03")
        mk("1-1/1-1:1.3/ep_83", bEndpointAddress="83", type="Bulk")
        mk("1-1/1-1:1.3/ep_04", bEndpointAddress="04", type="Bulk", wMaxPacketSize="0200")
        got = find_interface(root)
        check(got == ("/dev/bus/usb/001/007", 3, 0x83, 0x04, "480", 512),
              "the link interface is found by subclass and protocol, not the CAN one")
        mk("1-1", idProduct="ca01")
        check(find_interface(root) is None, "another product is never chosen")

    check(zlp_after(1024, 512) and zlp_after(4096, 512) and zlp_after(512, 512),
          "a send of whole packets is followed by a zero-length one")
    check(not zlp_after(1011, 512) and not zlp_after(64, 512) and not zlp_after(0, 512),
          "a send ending in a short packet, or empty, is not")
    check(zlp_after(512, None) and zlp_after(64, None) and not zlp_after(1000, None),
          "with the packet size unread, every multiple of 64 is")

    n = 9
    print("usblink selftest: %d checks, %d failed" % (n, len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("mode", nargs="?", choices=["whoami", "lengths", "latency", "stream", "sink"])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--sizes", default="1,16,256,1000")
    ap.add_argument("--iters", type=int, default=1000)
    ap.add_argument("--count", type=int, default=10000)
    ap.add_argument("--size", type=int, default=MAX_PAYLOAD - HDR)
    ap.add_argument("--no-wait", action="store_true",
                    help="stream: the MCU drops a chunk with no free slot instead of waiting")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.mode is None:
        ap.error("a mode or --selftest")
    found = find_interface()
    if found is None or found[2] is None or found[3] is None:
        print("no link interface %04x:%04x subclass %02x protocol %02x" % (VID, PID, SUBCLASS, PROTOCOL))
        return 1
    link = Link(found)
    try:
        return {"whoami": m_whoami, "lengths": m_lengths, "latency": m_latency,
                "stream": m_stream, "sink": m_sink}[a.mode](link, a)
    finally:
        link.close()


if __name__ == "__main__":
    sys.exit(main())

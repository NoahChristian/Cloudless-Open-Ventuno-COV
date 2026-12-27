#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""The converter's blocks in Python, as they arrive, read off the link in C.

    cov blocks run --rate 400000 --seconds 5
    cov blocks run --rates 100000,200000,400000 --no-shape
    cov blocks run --rate 100000 --work-us 600     a consumer too slow on purpose
    cov blocks run --rate 1000000 --pins A3        A3 instead of A0
    cov blocks run --rate 100000 --drive-a0        DRIVES A0 with the test triangle
    cov blocks --selftest                          anywhere; no device

As a library, on the board:

    from cov import blocks
    with blocks.Reader(rate=100000, seconds=5) as r:
        for got in r:                   # Received(seq, t_ns, block), in order
            values = got.block.channel(0)
    for line in r.lines():              # one verdict per run
        print(line)

covlink (host/covlink.c) keeps the USB link fed, checks every frame and
numbers every block in C, and hands each block to this process through a
pipe as it arrives (`covlink acq --blocks -`). This end decodes the blocks,
counts them by number, and judges each run with cov.acqstream's verdict(),
which also judges live runs and recordings. A consumer slower than the
converter falls behind into covlink's queue (--queue-mib, 32 MiB unless
set, about ten seconds at 550 kHz) and catches up later; covlink never
waits on it. Past the queue covlink drops blocks and counts them, and the
run's verdict shows them as missing, with queue_dropped=N, so slowness
here shows up as counted loss and never as a stalled link.

t_ns is when covlink saw the block, on the clock time.monotonic_ns() reads,
so the delay to this process is time.monotonic_ns() - t_ns.
See docs/notes/python/cov.md, "Blocks from C".
"""
import argparse
import collections
import io
import os
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time

from . import acq
from . import acqstream

MAGIC = b"COVBLK1\n"
HDR = 12
START, BLOCK, STOP = 1, 2, 3
STOP_BYTES = acqstream.STATUS_BYTES + 4     # the stop reply, then covlink's drops
LATENCY_KEEP = 1000000          # delays kept for the summary, the first ones
STOP_WAIT_S = 15                # after asking covlink to stop, before killing it

Received = collections.namedtuple("Received", "seq t_ns block")


class BlocksError(Exception):
    """A stream this end cannot read past."""


def records(read):
    """(kind, t_ns, payload) per record. `read()` returns the next bytes,
    as many as are ready, and b"" at the end."""
    buf = bytearray()
    off = 0
    magic = False
    while True:
        data = read()
        if not data:
            break
        if off:
            del buf[:off]
            off = 0
        buf += data
        if not magic:
            if len(buf) < len(MAGIC):
                continue
            if bytes(buf[:len(MAGIC)]) != MAGIC:
                raise BlocksError("not a covlink blocks stream: it starts %r" % bytes(buf[:8]))
            magic = True
            off = len(MAGIC)
        end = len(buf)
        while end - off >= HDR:
            word, t = struct.unpack_from("<IQ", buf, off)
            size = word & 0xFFFFFF
            if end - off - HDR < size:
                break
            yield word >> 24, t, bytes(buf[off + HDR:off + HDR + size])
            off += HDR + size
    left = len(buf) - off
    if left and magic:
        raise BlocksError("the stream ended inside a record, %d bytes into it" % left)
    if left:
        raise BlocksError("the stream ended after %d bytes, before its magic" % left)


class Run(object):
    """One run: its start reply, the blocks between, its stop reply."""

    def __init__(self, rate, start, t_ns, check_shape):
        self.rate = rate
        self.st = acqstream.parse_start(start)
        self.rx = acqstream.rx_for(self.st)
        # A pin with no test signal on it has no triangle to check, whatever
        # was asked.
        self.rx.check_shape = check_shape and self.rx.check_shape
        self.t0 = self.t1 = t_ns
        self.stop = None
        self.queue_dropped = None

    def verdict(self):
        """(lossless, line), worded as cov.acqstream words a live run, plus
        the blocks covlink dropped because this end was behind."""
        if self.stop is None:
            return False, "acq reader=pipe rate=%d FAIL no stop record" % self.rate
        _, s = acqstream.parse_status(self.stop)
        ok, line = acqstream.verdict(self.rate, self.st, s, self.rx, (self.t1 - self.t0) / 1e9,
                                     0, "reader=pipe ")
        return ok and not self.queue_dropped, line + " queue_dropped=%d" % self.queue_dropped


def grow_pipe(fd, want=1 << 20):
    """Ask Linux for a pipe of `want` bytes, within its own limit, so a
    consumer can fall behind for a while without covlink waiting."""
    try:
        import fcntl
    except ImportError:
        return None
    try:
        with open("/proc/sys/fs/pipe-max-size") as f:
            want = min(want, int(f.read()))
    except (OSError, ValueError):
        pass
    try:
        return fcntl.fcntl(fd, getattr(fcntl, "F_SETPIPE_SZ", 1031), want)
    except OSError:
        return None


class Reader(object):
    """Starts covlink, yields each block as it arrives, judges each run.

    rate or rates, seconds, repeat, record, record_kib, cpu, urbs, idle_off,
    flush_ms, queue_mib, channels, pins and drive_a0 are covlink's options.
    shape=False skips the check that every sample sits on the test triangle,
    for a signal that is not it. Each run collects from A0 (and A1), or from
    pins, names such as "A3"; it leaves the DAC alone, and judges a pin by
    the triangle only where the test signal steps on it at the run's pace
    (cov.acqstream). That needs image 0.6.14. drive_a0=True asks for the
    legacy start, which drives the triangle on A0 (and A1) and leaves the
    DAC on until cov.acqstream's release. covlink names the program, a path or
    an argument list; source, instead of covlink, is a binary file object
    holding a stream already written."""

    def __init__(self, rate=None, rates=None, seconds=5.0, repeat=1, shape=True, record=None,
                 record_kib=None, cpu=None, urbs=None, idle_off=False, flush_ms=None,
                 queue_mib=None, covlink=None, source=None, channels=None, pins=None,
                 drive_a0=False):
        self.shape = shape
        self.runs = []
        self.received = 0
        self.latency_ns = []
        self.text = ""
        self.returncode = None
        self.pipe_bytes = None
        self.argv = None
        self.proc = None
        self._source = source
        self._records = None
        self._run = None
        self._pending = []
        self._err = None
        self._killer = None
        if source is None:
            if covlink is None:
                from .covlink import path
                covlink = path()
                if covlink is None:
                    raise BlocksError("no covlink here: install the aarch64 wheel, or set COVLINK")
            argv = list(covlink) if isinstance(covlink, (list, tuple)) else [covlink]
            argv += ["acq", "--blocks", "-"]
            argv += ["--rates", rates] if rates else ["--rate", str(rate or 100000)]
            argv += ["--seconds", "%g" % seconds, "--repeat", str(repeat)]
            for flag, value in (("--record", record), ("--record-kib", record_kib),
                                ("--cpu", cpu), ("--urbs", urbs), ("--flush-ms", flush_ms),
                                ("--queue-mib", queue_mib), ("--channels", channels)):
                if value is not None:
                    argv += [flag, str(value)]
            if idle_off:
                argv.append("--idle-off")
            if pins:
                argv += ["--pins", ",".join(pins)]
            if drive_a0:
                argv.append("--drive-a0")
            self.argv = argv

    def start(self):
        if self._records is not None:
            return self
        if self._source is not None:
            src = self._source
            self._records = records(lambda: src.read(1 << 16))
            return self
        self._err = tempfile.TemporaryFile()
        # A session of its own, so a Ctrl-C at the terminal reaches this
        # process alone, and close() sends covlink the one interrupt that
        # stops the run. Two would end its delivery of what is still queued.
        self.proc = subprocess.Popen(self.argv, stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=self._err,
                                     start_new_session=os.name == "posix")
        fd = self.proc.stdout.fileno()
        self.pipe_bytes = grow_pipe(fd)
        self._records = records(lambda: os.read(fd, 1 << 16))
        return self

    __enter__ = start

    def __exit__(self, *exc):
        self.close()
        return False

    def __iter__(self):
        self.start()
        lat = self.latency_ns
        mono = time.monotonic_ns
        for kind, t, p in self._records:
            run = self._run
            if kind == BLOCK:
                if run is None or run.stop is not None:
                    self._pending.append((t, p))       # before its start record
                    continue
                got = self._take(run, t, p)
                if got is not None:
                    if len(lat) < LATENCY_KEEP:
                        lat.append(mono() - t)
                    yield got
            elif kind == START:
                try:
                    run = Run(struct.unpack_from("<I", p)[0], p[4:], t, self.shape)
                except (ValueError, struct.error):
                    raise BlocksError("a start record of %d bytes" % len(p))
                self._run = run
                self.runs.append(run)
                held, self._pending = self._pending, []
                for ht, hp in held:
                    got = self._take(run, ht, hp)
                    if got is not None:
                        yield got
            elif kind == STOP:
                if run is None or run.stop is not None:
                    raise BlocksError("a stop record with no run open")
                if len(p) != STOP_BYTES:
                    raise BlocksError("a stop record of %d bytes" % len(p))
                run.stop = p[:acqstream.STATUS_BYTES]
                run.queue_dropped = struct.unpack_from("<I", p, acqstream.STATUS_BYTES)[0]
            else:
                raise BlocksError("a record of unknown kind %d" % kind)
        self._finish()

    def _take(self, run, t, p):
        if len(p) < 4:
            raise BlocksError("a block record of %d bytes" % len(p))
        seq = struct.unpack_from("<I", p)[0]
        rx = run.rx
        rx.count(seq)
        run.t1 = t
        self.received += 1
        try:
            b = acq.decode(p[4:])
        except acq.BlockError:
            rx.undecodable += 1
            return None
        rx.judge(seq, b)
        return Received(seq, t, b)

    def _finish(self):
        if self.proc is not None and self.returncode is None:
            self.returncode = self.proc.wait()
            if self._killer is not None:
                self._killer.cancel()
            self.proc.stdout.close()
            self._err.seek(0)
            self.text = self._err.read().decode("utf-8", "replace")
            self._err.close()

    def close(self):
        """Stop covlink if it is still running, and read what it still sends,
        so every run gets its stop record and verdict."""
        if self.proc is None or self.returncode is not None:
            return
        if self.proc.poll() is None:
            if os.name == "posix":
                self.proc.send_signal(signal.SIGINT)
            else:
                self.proc.terminate()
            # A covlink that does not finish closes the pipe by dying.
            self._killer = threading.Timer(STOP_WAIT_S, self.proc.kill)
            self._killer.daemon = True
            self._killer.start()
        for _ in self:
            pass

    def lines(self):
        return [run.verdict()[1] for run in self.runs]

    def lossless(self):
        return bool(self.runs) and all(run.verdict()[0] for run in self.runs)


def pct(sorted_vals, p):
    return sorted_vals[min(len(sorted_vals) - 1, (len(sorted_vals) * p) // 100)]


def busy(us):
    end = time.perf_counter() + us / 1e6
    while time.perf_counter() < end:
        pass


def run_cli(a):
    if a.py_cpu is not None:
        os.sched_setaffinity(0, {a.py_cpu})
    r = Reader(rate=a.rate, rates=a.rates, seconds=a.seconds, repeat=a.repeat,
               shape=not a.no_shape, record=a.record, record_kib=a.record_kib, cpu=a.cpu,
               urbs=a.urbs, idle_off=a.idle_off, flush_ms=a.flush_ms, queue_mib=a.queue_mib,
               channels=a.channels, pins=a.pins.split(",") if a.pins else None,
               drive_a0=a.drive_a0)
    cpu0, wall0 = time.process_time(), time.monotonic()
    with r:
        for _ in r:
            if a.work_us:
                busy(a.work_us)
    cpu, wall = time.process_time() - cpu0, time.monotonic() - wall0
    for line in r.text.splitlines():
        print("covlink: " + line)
    oks = []
    for run in r.runs:
        ok, line = run.verdict()
        oks.append((run.rate, ok))
        print(line)
    lat = sorted(r.latency_ns)
    print("consumer blocks=%d cpu_s=%.2f wall_s=%.2f work_us=%d pipe_bytes=%s latency_us "
          "median=%.0f p99=%.0f max=%.0f"
          % (r.received, cpu, wall, a.work_us or 0, r.pipe_bytes,
             pct(lat, 50) / 1e3 if lat else 0, pct(lat, 99) / 1e3 if lat else 0,
             lat[-1] / 1e3 if lat else 0))
    if a.rates:
        best = first_loss = None
        for rate, ok in oks:
            if ok and first_loss is None:
                best = rate
            elif not ok and first_loss is None:
                first_loss = rate
        print("sweep reader=pipe highest_lossless=%s first_loss=%s" % (best, first_loss))
        return 0 if oks and oks[0][1] else 1
    return 0 if r.lossless() and r.returncode == 0 else 1


# --------------------------------------------------------------- selftest

def build(recs):
    out = bytearray(MAGIC)
    for kind, t, payload in recs:
        out += struct.pack("<IQ", len(payload) | (kind << 24), t) + payload
    return bytes(out)


def synthetic(seqs, numbered, early=(), shape=True, queue_dropped=0, pin=None):
    """A run at 1 kHz of blocks shaped as cov.acqstream's selftest builds
    them, with the given numbers; `early` ones come before the start. With
    pin, an Arduino number, the start reply is 0.6.14's to a collect on it
    with the test signal stopped."""
    rate, base, sets = 1000, 1536, 48
    start = struct.pack("<IIIHHH", 240000000, 0, 239999, sets, base + 4,
                        0 if pin is not None else base)
    if pin is not None:
        start += (bytes([1, acq.layout(4)]) + struct.pack("<2H", base + 4, 0)
                  + bytes([1, pin]) + bytes(acqstream.DAC_BYTES))

    def block(seq):
        b = acq.Block()
        b.t_start_us, b.interval_us, b.sets, b.channels = 0, 48000, sets, 1
        b.sample = [base + 4 + (acqstream.tri(seq * sets + j) if shape else 600 * (j % 2))
                    for j in range(sets)]
        b.flag = [acq.F_GOOD] * sets
        return struct.pack("<I", seq) + acq.encode(b)

    status = bytes([0]) + struct.pack("<12I", numbered, numbered, 0, 0, 0, 0, 0, 0, 0, 0,
                                      numbered, 1)
    recs = [(BLOCK, 100 + s, block(s)) for s in early]
    recs.append((START, 200, struct.pack("<I", rate) + start))
    recs += [(BLOCK, 1000 + s, block(s)) for s in seqs]
    recs.append((STOP, 9000, status + struct.pack("<I", queue_dropped)))
    return build(recs)


class Trickle(object):
    """A file object that gives `n` bytes a read, so records cross reads."""

    def __init__(self, data, n):
        self.f = io.BytesIO(data)
        self.n = n

    def read(self, _size):
        return self.f.read(self.n)


FAKE = r'''
import os, signal, struct, sys, time
sys.path.insert(0, %r)
from cov import blocks
argv = sys.argv[1:]
rate = int(argv[argv.index("--rate") + 1])
out = sys.stdout.buffer
stopping = []
signal.signal(signal.SIGINT, lambda *_: stopping.append(1))
data = blocks.synthetic(range(1, 10), 10, early=[0])
recs = list(blocks.records(iter([data, b""]).__next__))
sys.stderr.write("fake covlink %%s\n" %% " ".join(argv))
out.write(blocks.MAGIC)
if rate == 1:
    out.write(data[len(blocks.MAGIC):])
else:
    head = [r for r in recs if r[0] != blocks.STOP]
    out.write(blocks.build(head)[len(blocks.MAGIC):])
    out.flush()
    while not stopping:
        time.sleep(0.01)
    status = bytes([0]) + struct.pack("<12I", 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 1)
    status += struct.pack("<I", 0)
    out.write(blocks.build([(blocks.STOP, 1, status)])[len(blocks.MAGIC):])
out.flush()
'''


def selftest():
    fails = []
    checks = [0]

    def check(cond, name):
        checks[0] += 1
        if not cond:
            fails.append(name)

    r = Reader(source=io.BytesIO(synthetic(range(1, 10), 10, early=[0])))
    got = list(r)
    check([g.seq for g in got] == list(range(10)),
          "every block comes out in order, the one before its start record included")
    check(got[3].t_ns == 1003 and got[3].block.channel(0)[0] == 1540 + acqstream.tri(144),
          "a block keeps covlink's time and its samples")
    check(r.lossless() and "LOSSLESS" in r.lines()[0] and "reader=pipe" in r.lines()[0]
          and r.lines()[0].endswith(" queue_dropped=0"),
          "a whole run is LOSSLESS, worded as cov.acqstream words a live one")

    r = Reader(source=io.BytesIO(synthetic([0, 1, 2, 3, 4, 6, 7, 8, 9], 10)))
    list(r)
    check(not r.lossless() and "missing=1 gaps=1" in r.lines()[0], "a missing block is LOSS")
    r = Reader(source=io.BytesIO(synthetic([0, 1, 2, 6, 7, 8, 9], 10, queue_dropped=3)))
    list(r)
    check(not r.lossless() and "missing=3" in r.lines()[0]
          and r.lines()[0].endswith(" queue_dropped=3"),
          "blocks covlink dropped for a reader behind are LOSS, and the line counts them")
    r = Reader(source=io.BytesIO(synthetic(range(10), 10, shape=False)))
    list(r)
    check(not r.lossless() and "bad_shape=10" in r.lines()[0],
          "blocks that are not the triangle are LOSS when the shape is checked")
    r = Reader(shape=False, source=io.BytesIO(synthetic(range(10), 10, shape=False)))
    list(r)
    check(r.lossless() and "LOSSLESS shape=unchecked" in r.lines()[0],
          "without the shape check, the line says so")
    r = Reader(source=io.BytesIO(synthetic(range(10), 10, shape=False, pin=17)))
    list(r)
    check(r.lossless() and "LOSSLESS pins=A3 test=off shape=unchecked" in r.lines()[0],
          "a collect on A3 with no test signal is not judged by it, and the line says so")
    r = Reader(pins=["A3", "D2"], rate=1000, covlink="covlink")
    check(r.argv[-2:] == ["--pins", "A3,D2"], "pins ask covlink for a collect on them")
    check("--drive-a0" not in Reader(rate=1000, covlink="covlink").argv
          and Reader(rate=1000, covlink="covlink", drive_a0=True).argv[-1] == "--drive-a0",
          "covlink is told to drive A0 only when asked")
    r = Reader(source=Trickle(synthetic(range(10), 10), 7))
    check([g.seq for g in r] == list(range(10)) and r.lossless(),
          "records split across reads are joined")
    data = synthetic(range(10), 10)
    for bad, name in ((data[:-3], "a stream cut inside a record"),
                      (b"COVBLK2\n" + data[8:], "another magic"),
                      (data[:5], "a stream cut inside its magic"),
                      (data + build([(9, 1, b"")])[8:], "an unknown record kind"),
                      (data[:-(HDR + STOP_BYTES)]
                       + build([(STOP, 1, bytes(acqstream.STATUS_BYTES))])[8:],
                       "a stop record without covlink's count")):
        try:
            list(Reader(source=io.BytesIO(bad)))
            check(False, "refused: " + name)
        except BlocksError:
            check(True, "refused: " + name)
    r = Reader(source=io.BytesIO(synthetic(range(10), 10)[:-(HDR + STOP_BYTES)]))
    list(r)
    check(not r.lossless() and "FAIL no stop record" in r.lines()[0],
          "a run with no stop record fails")

    if os.name != "posix":
        print("blocks selftest: the two covlink process checks need POSIX signals; not run")
    else:
        tmp = tempfile.mkdtemp(prefix="covblocks-")
        try:
            fake = os.path.join(tmp, "fake_covlink.py")
            with open(fake, "w") as f:
                f.write(FAKE % os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
            with Reader(rate=1, seconds=1, covlink=[sys.executable, fake]) as r:
                seqs = [g.seq for g in r]
            check(seqs == list(range(10)) and r.lossless() and r.returncode == 0,
                  "through a process: every block, and the run's verdict")
            check(r.text.startswith("fake covlink acq --blocks - --rate 1 --seconds 1"),
                  "covlink's text arrives apart from its blocks: %r" % r.text[:60])
            with Reader(rate=2, seconds=1, covlink=[sys.executable, fake]) as r:
                for g in r:
                    if g.seq == 2:
                        break
            check(r.returncode == 0 and r.runs and r.runs[0].stop is not None
                  and r.runs[0].rx.n == 10,
                  "leaving early stops covlink and still reads the run to its stop record")
        finally:
            import shutil
            shutil.rmtree(tmp, ignore_errors=True)

    print("blocks selftest: %d checks, %d failed" % (checks[0], len(fails)))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("mode", nargs="?", choices=["run"])
    ap.add_argument("--rate", type=int, default=100000)
    ap.add_argument("--rates", help="a sweep, comma-separated, as covlink takes it")
    ap.add_argument("--seconds", type=float, default=5.0)
    ap.add_argument("--repeat", type=int, default=1)
    ap.add_argument("--no-shape", action="store_true",
                    help="decode and count every block, but do not check its samples")
    ap.add_argument("--work-us", type=int, default=0,
                    help="spend this long on each block, as a slower consumer would")
    ap.add_argument("--channels", type=int, help="A0 alone, or A0 and A1 from image 0.6.6")
    ap.add_argument("--pins", help="collect from these pins, A0 to A5 or Dn, "
                                   "comma separated, instead of A0 (image 0.6.14)")
    ap.add_argument("--drive-a0", action="store_true",
                    help="put the test triangle on A0, and on A1 with two channels, and leave "
                         "it driving until `cov acqstream release`; connect nothing to them")
    ap.add_argument("--cpu", type=int, help="the core covlink runs on")
    ap.add_argument("--py-cpu", type=int, help="the core this process runs on")
    ap.add_argument("--urbs", type=int)
    ap.add_argument("--flush-ms", type=int)
    ap.add_argument("--queue-mib", type=int,
                    help="how far this process may fall behind before covlink drops blocks")
    ap.add_argument("--record", help="covlink also records every transfer here")
    ap.add_argument("--record-kib", type=int, help="the recording's write buffer, in KiB")
    ap.add_argument("--idle-off", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.mode is None:
        ap.error("run, or --selftest")
    try:
        return run_cli(a)
    except BlocksError as e:
        print("blocks: %s" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Serve the Ventuno Q microcontroller's pages over HTTP, read with the `page` verb.

SPDX-License-Identifier: MIT

Run ON the board, beside tools/mcuwhoami.py and tools/linkframe.py:

    python3 pageproxy.py                    serve http://127.0.0.1:8080/
    python3 pageproxy.py --bind 0.0.0.0     serve to the network as well
    python3 pageproxy.py --fetch index      one page to standard output
    python3 pageproxy.py --count 20         fetch and check the index page 20 times
    python3 pageproxy.py --selftest         against a simulated device, no board

Phase 3 in docs/PLAN.md. The microcontroller renders a server-side-include
template with its own values (shared/linkpage.h); this asks for the page
with render number 0, then reads the rest by offset under the render number
the device gave, so the page served is one render. If the device renders
again in between (another reader asked), the remaining chunks are refused
as stale and the whole page is asked for again, up to 3 times.

Path `/` is the page `index`; `/NAME` is the page NAME, 1 to 32 of
[a-z0-9-]. Anything else is 404 without asking the device.

  device answer                           HTTP
  the page                                200
  no such page                            404
  page does not fit the render buffer     500
  no reply, or a malformed one            502
  stale 3 times running                   503

One request at a time: the port is one byte stream, so the server is not
threaded. The default address is the loopback one; `--bind` widens it.
"""
import argparse
import http.server
import os
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import mcuwhoami  # noqa: E402

V_PAGE = 0x02
S_OK, S_UNKNOWN, S_DENIED, S_BAD_ARGS, S_TOO_BIG, S_FAILED = 0, 1, 2, 3, 4, 5
REPLY_HDR = 6
CHUNK_MAX = 1000
NAME_RE = re.compile(r"^[a-z0-9-]{1,32}$")
ERROR_TEXT = "[an error occurred while processing this directive]"
ATTEMPTS = 3


class PageError(Exception):
    def __init__(self, http, why):
        super().__init__(why)
        self.http = http
        self.why = why


def page_args(render, offset, name):
    return struct.pack("<HH", render, offset) + name.encode("ascii")


class Fetcher:
    """Reads one page through `ask(seq, timeout, verb, args)`, which returns
    (status, body) or None."""

    def __init__(self, ask, timeout=2.0):
        self.ask = ask
        self.timeout = timeout
        self.seq = 0
        self.restarts = 0

    def _ask(self, render, offset, name):
        self.seq = (self.seq + 1) & 0xFF
        got = self.ask(self.seq, self.timeout, V_PAGE, page_args(render, offset, name))
        if got is None:
            raise PageError(502, "no reply in %.1f s" % self.timeout)
        return got

    def _once(self, name):
        """The page's bytes, or None if a chunk was refused as stale."""
        status, body = self._ask(0, 0, name)
        if status == S_BAD_ARGS and body == b"no such page":
            raise PageError(404, "no such page: %s" % name)
        if status == S_TOO_BIG:
            raise PageError(500, body.decode("utf-8", "replace"))
        if status != S_OK:
            raise PageError(502, "status %d: %s" % (status, body.decode("utf-8", "replace")))
        if len(body) < REPLY_HDR:
            raise PageError(502, "reply shorter than its header")
        render, total, off = struct.unpack("<HHH", body[:REPLY_HDR])
        if render == 0 or off != 0:
            raise PageError(502, "render %d at offset %d for a render-0 request" % (render, off))
        page = bytearray(body[REPLY_HDR:])
        while len(page) < total:
            if len(page) == 0 or len(page) > total:
                break
            status, body = self._ask(render, len(page), name)
            if status == S_FAILED:
                return None
            if status != S_OK or len(body) <= REPLY_HDR:
                raise PageError(502, "chunk at %d: status %d, %d bytes"
                                % (len(page), status, len(body)))
            r, t, o = struct.unpack("<HHH", body[:REPLY_HDR])
            if (r, t, o) != (render, total, len(page)):
                raise PageError(502, "chunk header %r, expected %r"
                                % ((r, t, o), (render, total, len(page))))
            page += body[REPLY_HDR:]
        if len(page) != total:
            raise PageError(502, "%d bytes for a %d-byte page" % (len(page), total))
        return bytes(page), render

    def fetch(self, name):
        """(bytes, render number). Raises PageError."""
        if not NAME_RE.match(name):
            raise PageError(404, "not a page name: %r" % name)
        for _ in range(ATTEMPTS):
            got = self._once(name)
            if got is not None:
                return got
            self.restarts += 1
        raise PageError(503, "stale %d times running" % ATTEMPTS)


class Device:
    """The port, reopened after an error, so a reflash does not need a restart."""

    def __init__(self, path):
        self.path = path
        self.port = None

    def ask(self, seq, timeout, verb, args):
        if self.port is None:
            path = self.path or only_port()
            self.port = mcuwhoami.Port(path)
        try:
            return self.port.ask(seq, timeout, verb, args)
        except OSError:
            self.close()
            raise PageError(502, "the port went away")

    def close(self):
        if self.port is not None:
            try:
                self.port.close()
            except OSError:
                pass
            self.port = None


def only_port():
    ports = mcuwhoami.find_port()
    if len(ports) != 1:
        raise PageError(502, "expected one port with USB ID %s:%s, found %r"
                        % (mcuwhoami.VID, mcuwhoami.PID, ports))
    return ports[0]


def path_to_name(path):
    path = path.split("?", 1)[0]
    if path == "/":
        return "index"
    name = path[1:] if path.startswith("/") else ""
    return name if NAME_RE.match(name) else None


def make_handler(fetcher):
    class Handler(http.server.BaseHTTPRequestHandler):
        server_version = "cov-pageproxy"

        def _serve(self, head):
            name = path_to_name(self.path)
            if name is None:
                code, body, render = 404, b"not found\n", None
                ctype = "text/plain; charset=utf-8"
            else:
                try:
                    body, render = fetcher.fetch(name)
                    code, ctype = 200, "text/html; charset=utf-8"
                except PageError as e:
                    code, body, render = e.http, (e.why + "\n").encode(), None
                    ctype = "text/plain; charset=utf-8"
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            if render is not None:
                self.send_header("X-Render", str(render))
            self.end_headers()
            if not head:
                self.wfile.write(body)

        def do_GET(self):
            self._serve(False)

        def do_HEAD(self):
            self._serve(True)

    return Handler


def check_index(page):
    """None if `page` is a whole, fully rendered index page, else why not."""
    text = page.decode("utf-8", "replace")
    if not text.startswith("<!DOCTYPE html>"):
        return "does not start with the doctype"
    if not text.rstrip().endswith("</html>"):
        return "does not end with </html>"
    if "(none)" in text:
        return "a variable rendered as (none)"
    if ERROR_TEXT in text:
        return "a directive was refused"
    if "<!--#" in text:
        return "a directive was left unrendered"
    return None


def uptime_ms(page):
    m = re.search(rb"\((\d+) ms\)", page)
    return int(m.group(1)) if m else None


# ---------------------------------------------------------------- selftest

class FakeDevice:
    """The device side of shared/linkpage.c, enough to test the reader."""

    def __init__(self, pages, rerender_at=None):
        self.pages = pages
        self.render = 0
        self.issued = 0
        self.snap = b""
        self.snap_name = None
        self.renders = 0
        self.rerender_at = rerender_at   # a chunk offset that triggers a render
        self.silent = False
        self.lie_offset = False

    def _do_render(self, name):
        self.issued = self.issued % 0xFFFF + 1
        self.renders += 1
        self.render = self.issued
        self.snap = self.pages[name](self.renders)
        self.snap_name = name

    def ask(self, seq, timeout, verb, args):
        if self.silent:
            return None
        render, offset = struct.unpack("<HH", args[:4])
        name = args[4:].decode()
        if name not in self.pages:
            return S_BAD_ARGS, b"no such page"
        if render == 0:
            self._do_render(name)
        else:
            if self.rerender_at is not None and offset == self.rerender_at:
                self._do_render(name)  # another reader got in first
            if render != self.render or name != self.snap_name:
                return S_FAILED, b"stale render; ask again with render 0"
        chunk = self.snap[offset:offset + CHUNK_MAX]
        hdr = struct.pack("<HHH", self.render, len(self.snap),
                          offset + (1 if self.lie_offset and offset else 0))
        return S_OK, hdr + chunk


def selftest():
    fails = []
    big = lambda n: (b"<!DOCTYPE html>" + b"x" * 2500 + b"(%d ms)</html>\n" % n)
    pages = {"index": big, "small": lambda n: b"hi"}

    dev = FakeDevice(pages)
    page, render = Fetcher(dev.ask).fetch("index")
    if page != big(1) or render != 1:
        fails.append("a 3-chunk page did not reassemble to one render")
    if check_index(page) is not None:
        fails.append("a whole page failed check_index: %s" % check_index(page))

    dev = FakeDevice(pages, rerender_at=CHUNK_MAX)
    f = Fetcher(dev.ask)
    try:
        f.fetch("index")
        fails.append("a page re-rendered at every chunk was served")
    except PageError as e:
        if e.http != 503 or f.restarts != ATTEMPTS:
            fails.append("re-rendered every time: HTTP %d after %d restarts"
                         % (e.http, f.restarts))

    dev = FakeDevice(pages, rerender_at=CHUNK_MAX)
    f = Fetcher(dev.ask)
    real = dev.ask
    calls = {"n": 0}

    def once_stale(*a):
        calls["n"] += 1
        if calls["n"] > 2:
            dev.rerender_at = None
        return real(*a)
    f.ask = once_stale
    try:
        page, render = f.fetch("index")
        if f.restarts != 1 or page != dev.snap:
            fails.append("a page stale once was not read again whole")
    except PageError as e:
        fails.append("stale once raised %s" % e)

    for name, code in (("absent", 404), ("Index", 404), ("../x", 404)):
        try:
            Fetcher(FakeDevice(pages).ask).fetch(name)
            fails.append("%r was served" % name)
        except PageError as e:
            if e.http != code:
                fails.append("%r gave HTTP %d, expected %d" % (name, e.http, code))

    dev = FakeDevice(pages)
    dev.silent = True
    try:
        Fetcher(dev.ask, timeout=0.01).fetch("index")
        fails.append("a silent device was served")
    except PageError as e:
        if e.http != 502:
            fails.append("a silent device gave HTTP %d" % e.http)

    dev = FakeDevice(pages)
    dev.lie_offset = True
    try:
        Fetcher(dev.ask).fetch("index")
        fails.append("a chunk with the wrong offset was accepted")
    except PageError as e:
        if e.http != 502:
            fails.append("a wrong offset gave HTTP %d" % e.http)

    for path, want in (("/", "index"), ("/small", "small"), ("/small?x=1", "small"),
                       ("/a/b", None), ("/../etc", None), ("", None)):
        if path_to_name(path) != want:
            fails.append("path %r mapped to %r" % (path, path_to_name(path)))

    for bad, why in ((b"<!DOCTYPE html>(none)</html>", "(none)"),
                     (b"<!DOCTYPE html>" + ERROR_TEXT.encode() + b"</html>", "refused"),
                     (b"<!DOCTYPE html><!--#echo var=\"x\" --></html>", "unrendered"),
                     (b"<!DOCTYPE html>cut", "end")):
        if check_index(bad) is None:
            fails.append("check_index passed a page with %s" % why)

    if uptime_ms(b"Uptime 0d (1234 ms)") != 1234:
        fails.append("uptime_ms did not read the page's milliseconds")

    for f_ in fails:
        print("FAIL  " + f_)
    print("pageproxy selftest: 20 check(s), %d failed" % len(fails))
    return 1 if fails else 0


# ---------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--port", help="default: the one ttyACM with USB ID %s:%s"
                    % (mcuwhoami.VID, mcuwhoami.PID))
    ap.add_argument("--bind", default="127.0.0.1")
    ap.add_argument("--http-port", type=int, default=8080)
    ap.add_argument("--timeout", type=float, default=2.0)
    ap.add_argument("--fetch", metavar="NAME")
    ap.add_argument("--count", type=int)
    a = ap.parse_args()
    if a.selftest:
        return selftest()

    dev = Device(a.port)
    fetcher = Fetcher(dev.ask, a.timeout)
    try:
        if a.fetch:
            page, _ = fetcher.fetch(a.fetch)
            sys.stdout.write(page.decode("utf-8", "replace"))
            return 0
        if a.count:
            good, last_up = 0, None
            for i in range(a.count):
                t0 = time.monotonic()
                try:
                    page, render = fetcher.fetch("index")
                except PageError as e:
                    print("%2d  HTTP %d  %s" % (i + 1, e.http, e.why))
                    continue
                ms = (time.monotonic() - t0) * 1000
                why = check_index(page)
                up = uptime_ms(page)
                if why is None and (up is None or (last_up is not None and up <= last_up)):
                    why = "uptime %r did not advance past %r" % (up, last_up)
                last_up = up if up is not None else last_up
                if why is None:
                    good += 1
                    print("%2d  ok   %d bytes, render %d, uptime %d ms, %.1f ms"
                          % (i + 1, len(page), render, up, ms))
                else:
                    print("%2d  BAD  %s" % (i + 1, why))
                time.sleep(0.05)
            print("pageproxy: %d of %d whole, fully rendered, uptime advancing;"
                  " %d stale restart(s)" % (good, a.count, fetcher.restarts))
            return 0 if good == a.count else 1
        srv = http.server.HTTPServer((a.bind, a.http_port), make_handler(fetcher))
        print("pageproxy: serving http://%s:%d/" % (a.bind, a.http_port))
        srv.serve_forever()
    except PageError as e:
        print("pageproxy: HTTP %d  %s" % (e.http, e.why))
        return 1
    except KeyboardInterrupt:
        return 0
    finally:
        dev.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())

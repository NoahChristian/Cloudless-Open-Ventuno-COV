<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The own image's pages, served from Linux

Phase 3's second item in [`docs/PLAN.md`](../../PLAN.md): the
microcontroller unit (MCU) renders a page with its own live values, and
Linux serves it over HTTP. The verb is `shared/linkpage.c`, described in
[`docs/notes/shared/linkpage.md`](../shared/linkpage.md); this note is the
image's side and the server.

## On the MCU

Templates are files in `mcu/pages/`, compiled into the image as byte
arrays by the build (`generate_inc_file_for_target`), so a template is
edited as Hypertext Markup Language (HTML) and never as a C string. Each
is listed in `page_list` in `mcu/src/main.c`. There is one, `index`.

The values a template may name are the `lookup()` function in
`mcu/src/main.c`, read at the moment of the render:

| Name | Value |
|---|---|
| `fw`, `board`, `link`, `restart` | the same text `whoami` reports |
| `uptime`, `uptime_ms` | time since this image started, as `0d 00:00:16` and in milliseconds |
| `core_clock_mhz` | from the device tree |
| `verb_requests`, `verb_unknown` | the verb table's counters |
| `frames`, `crc_errors`, `frame_timeouts` | the frame reader's counters |
| `page_renders`, `page_stale` | this verb's own counters |

The rendered page lives in an 8 KiB buffer; the index page renders to
about 1600 bytes.

## On Linux

`python/cov/pageproxy.py` runs on the board. It finds the image's port by its
USB identity, as `python/cov/mcuwhoami.py` does, and answers HTTP `GET` and
`HEAD` requests: `/` is the page `index`, and `/` followed by any other
page name is that page. The status codes it returns for each device answer
are in its docstring.

**One request at a time.** The port is one byte stream: two readers would
interleave their requests and read each other's replies. The server is not
threaded, so concurrent HTTP requests queue rather than interleave.

**It listens on 127.0.0.1 unless told otherwise.** `--bind 0.0.0.0`
serves the page to the network. That is a decision for whoever runs it:
the page carries no secret, but it does tell anyone who can reach the board
what firmware it runs and how long since it restarted.

**`--count N`** is the check used on the board: N fetches of `index`, each
required to be a whole page (doctype to `</html>`), fully rendered (no
`(none)`, no error text, no directive left), with its uptime later than
the fetch before.

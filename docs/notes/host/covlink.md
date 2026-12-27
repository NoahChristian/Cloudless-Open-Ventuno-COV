<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# covlink: the link read in C

`host/covlink` is the Linux end of the microcontroller unit's (MCU's) bulk
link, written in C: it claims the link's Universal Serial Bus (USB)
interface, keeps it fed, and says what arrived. It replaces the Python
reader (`cov usblink`, `cov acqstream run`) where the reader's own
speed decides the answer; the Python tools stay for the checks, which run
afterwards on a recording, or in another process as each block arrives
(`cov blocks`).

Measured on the board on 2026-12-19: [`MEASURED.md`](../../MEASURED.md),
"the link read in C".

## The split

The C side does, per transfer: record it, verify its frames, match replies
to the call waiting for one, and count each chunk of the chosen stream by
number. For the converter stream it also reads each block's header, the
measured interval and the per-set flags, because that costs a few bytes per
block. It never looks at a sample.

Everything else is a later pass over the recording:

```sh
covlink acq --rate 400000 --seconds 5 --record run.cap
cov acqstream check run.cap      # every sample against the triangle
cov linkcap summary run.cap      # transfer sizes and gaps
```

`cov acqstream check` judges each recorded run with the same function that
judges a live one (`verdict()`), so the two cannot drift into different
rules. `covlink acq` lines say `shape=deferred` for that reason, and the
line of whoever judged the samples, `cov blocks` or `cov acqstream check`,
says `shape=checked` or `shape=unchecked`. `covlink`'s `LOSSLESS` means
every numbered block arrived with a plausible header and the MCU counted no
overrun, which is the part the reader's speed decides.

The recording format is in `host/linkhost.h` ("THE RECORDING"): an 8-byte
magic, then per transfer a length with the direction in bit 31, the time
covlink saw it in nanoseconds, and the bytes, both directions. Every byte is
kept, frames or not, so a later reader decodes the stream this one did.
`tools/test_host_c.py` writes a scripted session from the C side and reads
it with `python/cov/linkcap.py`, so the two ends of the format are checked
against each other on every run of the selftests.

## Many transfers queued

`cov usblink` reads with one synchronous bulk call at a time: between
one transfer completing and the next call, nothing is queued, so the MCU's
next transfer waits for Python. `host/usbfs.c` queues `--urbs` receive
requests, USB request blocks (URBs), default 32, with the kernel from the
start and queues each one again as soon as its bytes are handed on. In
megabytes (MB) per second:

| Reader, MCU to Linux, 1011-byte chunks | MB/s |
|---|---|
| Python, one request at a time (Phase 4 re-check, kernel 1093) | 0.728 |
| C, one request at a time | 2.78 to 2.94 |
| C, 32 queued | 4.79 |

With 32 queued, 20000 chunks of 507 or 64 bytes took 2.498 s each: 8000
transfers a second, one per 125-microsecond USB microframe. With requests
always waiting on Linux, the limit is on the MCU's side, which sends one
transfer at a time (`mcu/src/usb_link.c`, `ONE TRANSFER IN FLIGHT`). Why
that comes to exactly one per microframe was not traced.

## Ending a send

From MCU image 0.6.5 the MCU receives into buffers of eight packets, 4096
bytes, and its USB controller hands one on when it fills or when a packet
shorter than the endpoint's maximum ends the transfer. A send whose length
is a whole number of packets has no short packet at its end, so its last
bytes would wait in the MCU until the next send arrived, and a request sent
that way would get its reply only then. Linux's synchronous bulk call
(`USBDEVFS_BULK`) adds no zero-length packet of its own.

So both senders follow such a send with a zero-length one: `t_send()` in
`host/usbfs.c` and `Link.write()` in `python/cov/usblink.py`. Each reads
the packet size of the endpoint it sends on from sysfs
(`ep_XX/wMaxPacketSize`, in hexadecimal) when it finds the interface.
When it cannot, every multiple of 64 bytes counts as whole packets: the
MCU's bulk endpoints are 64 bytes at full speed and 512 at high speed, and
512 is a multiple of 64. An image before 0.6.5, whose receive buffers are
one packet each, takes the zero-length packet as an empty transfer and
feeds nothing, so the senders went onto the board before the image did.

The zero-length packet is a second synchronous call, and it costs nearly
as much as the first: a send of one 512-byte frame took 780 µs with it,
one of 520 bytes 389 µs without. Carrying it in the same request, with
`USBDEVFS_URB_ZERO_PACKET` set on a request submitted with
`USBDEVFS_SUBMITURB`, saved 30 to 100 µs of that when tried from Python;
neither sender does it yet. Both are in `docs/MEASURED.md`, "2026-12-20,
image 0.6.5: deeper buffers on the link".

## A stream chosen at the reply

`lh_stream_on_reply()` exists because the reply to `acq start` and the run's
first blocks can arrive in the same batch of completed transfers. Choosing
the stream before the call would count leftovers from an earlier run as
this run's; choosing it after the call returns would lose the blocks that
came with the reply. So the stream is chosen at the moment the reply is
decoded, and chunks before it count as stale.

## Judged against zero (2026-12-19)

The first build checked each block's interval inside the chunk callback,
against the expected span it read from the start reply. Because the stream
is chosen when the reply is decoded, a block in the same batch as the reply
reached the callback before `lh_call()` had returned the reply, and was
judged against an expected span of zero. It reported one or two bad
intervals in 4 of 10 runs at 120 kHz.

That first looked like the MCU's converter interrupt running late under
2500 USB transfers a second. The recording said otherwise: decoded in
Python, every block of six recorded runs measured 399 to 403 microseconds
against the expected 400, and `cov acqstream check` found no bad interval in
a run where covlink had reported one. The intervals are now judged after the
run, and `host/linkhost.h` says that a stream callback can run before its
reply is returned. Every run since, live and recorded, has agreed between
the two readers.

## Blocks for another process

`covlink acq --blocks FILE` also writes each block as it arrives, for a
reader in another process. With `--blocks -` the blocks go to standard
output, and covlink's text moves to standard error. `cov.blocks` is that
reader ([`../python/cov.md`](../python/cov.md), "Blocks from C"). The
format is written above `BLK_MAGIC` in `host/covlink.c`: an 8-byte magic,
then one record per event, each with the time covlink saw it, on the clock
Python's `time.monotonic_ns()` reads. The events are a run's start reply,
each block with its number, and the run's stop reply followed by the
number of blocks covlink dropped in that run.

**The link is never left waiting on the reader.** Records go into a ring
`--queue-mib` long, 32 mebibytes (MiB) unless set, about ten seconds at
550 kHz. From there they go to the reader with writes that do not wait:
what a full pipe refuses stays in the ring for the next try. A block that
finds the ring full is dropped and counted. The count goes in the run's
stop record and in covlink's `blocks` line, which then says `INCOMPLETE`,
and covlink exits 1. Start and stop records have 4096 bytes of the ring to
themselves, so every run still closes. When the runs are over, covlink
waits for the reader to take everything. A second interrupt gives up on a
reader that has stopped reading.

The first version wrote through C's buffered output instead. A pipe that
stayed full would have stopped covlink inside a write, and the link with
it: no transfer handed on and no receive request queued again, until the
MCU's own queue overflowed. That version was replaced before any run
filled its pipe, so this was never measured.

**`--flush-ms`**, 0 unless set, is how long covlink may hold blocks before
writing them; 0 writes after every transfer from the link. Measured with
`cov blocks run` for 5 s, every run lossless, the delay from covlink seeing
a block to Python taking it:

| Rate | Period 0: median, 99th percentile | Period 10 ms: median, 99th percentile |
|---|---|---|
| 100 kHz | 0.65 ms, 0.89 ms | 6.6 ms, 11.4 ms |
| 550 kHz | 0.68 ms, 1.7 ms | 9.5 ms, 11.3 ms |

At 100 kHz, period 0 cost the most processor time of the four periods
tried (0, 1, 2 and 10 ms): up to 0.15 s more for covlink and 0.34 s more
for Python over the 5 s. At 550 kHz it cost the least. A full pipe is
tried again within 10 ms whatever the period, because trying it at once
would keep covlink's loop running on its core until the reader caught up.

**C's buffered output had not buffered what it was asked to.** The first
version flushed every 10 ms, which predicts a median delay near 5 ms at
every rate. The board measured 3.9 ms at 100 kHz, falling to 1.5 ms at
550 kHz. glibc ignores `setvbuf()`'s size when it is given no buffer, and
uses the file's block size instead. On the bench computer's Linux
(glibc 2.35), 1000 records of 268 bytes, written with a 64 KiB request and
no buffer, went out in 65 writes of 4096 bytes and one of the rest; with a
buffer of its own, in 4 of 65536 and one of the rest. So that version
wrote every 4 KiB, which comes sooner at higher rates.

`--record` had asked for 1 MiB the same way, and too late as well: after
`lh_record()` had written the recording's magic, where the C standard
allows `setvbuf()` only before a stream's first use. So every recording
until 2026-12-20 was written 4 KiB at a time, all of them lossless. Now
`rec_open()` hands `setvbuf()` a buffer of its own before anything is
written, `--record-kib` long, 1024 unless set. At 550 kHz for 5 s, two
rounds of each, every recording lossless when checked:

| `--record-kib` | Write calls, rounds 1 and 2 | covlink processor time, s |
|---|---|---|
| 4 | 3804, 3804 | 1.54, 1.00 |
| 64 | 239, 238 | 0.74, 0.76 |
| 1024 | 15, 15 | 0.76, 0.73 |
| 16384 | 1, 1 | 0.77, 0.77 |

The calls are covlink's, read from `/proc/PID/io` every 50 ms, the last
reading before it exited. One of them is covlink's own text, and a
buffer's last flush can come after the last reading: with 16384 KiB the
whole 15.6 MB recording was still in the buffer then. A buffer of the
file's block size, as every recording before this had, cost the most
processor time in both rounds.

## Building and running

```sh
python tools/covlinkbuild.py --wsl Ubuntu-22.04 --push
```

builds one static aarch64 binary with warnings as errors, copies it to
`/tmp/cov-host/covlink` on the board over Android Debug Bridge (adb), and
compares the board's SHA-256 of it with the one built. On the board, as user
`arduino`:

```sh
covlink whoami
covlink stream --count 20000 --size 1011
covlink sink --count 20000 --size 1011 --batch 16
covlink acq --rates 120000,400000,550000,600000 --seconds 5 --record run.cap
cov blocks run --rate 400000 --seconds 5     # the same, judged in Python as it arrives
```

`--cpu N` keeps it on one core, `--idle-off` holds Linux's deep idle states
off while it runs (root), `--urbs` and `--urb-bytes` set the receive
queue, and `--record-kib` sets the recording's write buffer.

## What the selftests cover

`tools/test_host_c.py` builds covlink with the host's Linux compiler (inside
Windows Subsystem for Linux on Windows) and runs:

- `linkhost` against a scripted transport: replies matched by number, a
  stale reply not taken for the current one, a timeout reached by the clock,
  failed sends and receives, chunks counted lost and late, frames split
  across transfers and joined, a corrupted frame refused, a stream chosen at
  the reply, and the recording's layout byte by byte;
- `usbfs` interface lookup against a made-up sysfs tree with four decoy
  interfaces;
- the C-to-Python recording check above;
- the same for the blocks stream. covlink writes a known stream through a
  ring of the reserve plus 100 bytes: 1000 blocks that wrap it five times,
  then a burst with nothing delivered, of which it must drop exactly 6 and
  say so in the stop record. `cov.blocks` must read back exactly those
  records.

Four deliberate defects were planted while writing them, one at a time, and
each made its case fail: a reply matched without its number, a stream
chosen before the reply, the direction bit left out of a record, and an
interface matched without its protocol. The first of those passed until the
stale reply was given a body of its own. The blocks comparison was given a
stream with one byte changed, one with a block missing, and one whose stop
record counted 5 drops instead of 6, and refused each.

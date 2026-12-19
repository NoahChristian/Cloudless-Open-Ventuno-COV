# Protocol

The wire formats this project defines. The transports that carry them
arrive in Phase 4 and later; the formats exist now, and their selftests run
in continuous integration (CI).

## Layers

```
verbs          linkverb      request / reply by verb number, a status byte
frames         linkframe     self-delimiting frames with a CRC-16 check
byte pipe      transport     USB bulk
```

CRC is cyclic redundancy check; USB is Universal Serial Bus.

One framing layer and one verb layer, independent of the byte pipe, so
everything above it is portable C tested once on the host.

## Frames: `shared/linkframe.h`

```
short form      A5 5A | type | len        | payload | crc16
extended form   A5 5A | type | FF | lo hi | payload | crc16
```

`len` counts only the payload; `0xFF` escapes to a 16-bit little-endian
length. The check is CRC-16/CCITT-FALSE, little-endian, over the type, the
length field as sent and the payload. A frame is at most 1024 bytes.
Resynchronization advances one byte; unknown types are counted. The
reasoning is in [`notes/shared/linkframe.md`](notes/shared/linkframe.md).

`tools/linkframe.py` is a Python mirror for host tools and is tested
against vectors from the C code, which is the reference.

Frame types: the high bit set means host to device, clear means device to
host.

| Type | Direction | Meaning |
|---|---|---|
| 0x83 | host to device | verb request |
| 0x04 | device to host | verb reply |
| 0x05 | device to host | stream chunk |
| 0x85 | host to device | stream chunk |

## Verbs: `shared/linkverb.h`

A request names a verb and carries arguments; a reply carries a status byte
and a body. Verbs are a table, so adding one is a row. See
[`notes/shared/linkverb.md`](notes/shared/linkverb.md).

## Identity: `whoami`

The first verb on every image. The report format is the whoami
specification, vendored under `vendor/whoami-spec/`; `shared/whoami_app.c`
fills in this project's fields. Each microcontroller image reports for
itself, with its own appid token. The Ventuno Q's own image answers as
`ventunoq-mcu-whoami`, registered 2026-12-18 and defined by
`mcu/CMakeLists.txt`.

## Pages: `shared/linkpage.h`

Verb 0x02, `page`. The device renders a Hypertext Markup Language (HTML)
template with its own live values; the host reads the result in chunks.

| Direction | Bytes after verb and sequence | Notes |
|---|---|---|
| request | render(2) offset(2) name | little-endian; render 0 means "render now" and needs offset 0; name is 1 to 32 of `[a-z0-9-]` |
| reply, status 0 | render(2) total(2) offset(2) then page bytes | at most 1000 page bytes per reply; render is never 0 |

A host reads offset 0 with render 0, then each later offset under the
render number it was given, until it holds `total` bytes. A chunk naming a
render or page that is no longer current is refused with status 5, and the
host starts again from render 0. The refusals, and why a page is a
snapshot, are in [`notes/shared/linkpage.md`](notes/shared/linkpage.md).

## Transport status: `shared/linkstatus.h`

A transport describes itself as text `key=value` lines, so a host can read
what it is talking to without a version table. See
[`notes/shared/linkstatus.md`](notes/shared/linkstatus.md).

## Transport: the Ventuno Q's USB device

One high-speed USB device, 1209:0001, with three interfaces. Frames cross
both the serial port and the bulk interface; the verbs are the same on
each, except `stream`, which only the bulk interface answers.

| Interface | Class, subclass, protocol | Carries |
|---|---|---|
| 0 | 0xFF, 0x00, 0x00 | CAN, as `gs_usb`; not frames |
| 1, 2 | USB communications device class, abstract control model (CDC-ACM) | frames |
| 3 | 0xFF, 0xC0, 0x01 | frames, over bulk endpoints of 512 bytes |

A host finds the bulk interface by class, subclass and protocol, never by
number. On it, each frame from the device is one transfer, ended by a
zero-length packet when its length is a multiple of 512; frames from the
host may be written in any split, since the device reads a byte stream.
The layout, its order and the reasons are in
[`notes/mcu/usb_link.md`](notes/mcu/usb_link.md).

## Test verbs and streams: `shared/linkstream.h`

| Verb | Request after verb and sequence | Reply, status 0 |
|---|---|---|
| 0x03 `echo` | any bytes | the same bytes; status 4 if they cannot fit one reply |
| 0x04 `stream` | count(4) size(2) flags(1) | sent(4) dropped(4) elapsed_us(4), after the chunks |
| 0x05 `sinkstat` | flags(1); bit 0 resets after reading | received(4) lost(4) late(4) bytes(4) bad_data(4) crc_errors(4) replies_dropped(4) |

A stream chunk is a frame whose payload is `stream(1) seq(4)` then data,
the sequence little-endian. Type 0x05 carries chunks from the device, sent
by `stream`; type 0x85 carries chunks from the host, counted by the device
and read with `sinkstat`. In both directions a test chunk's data byte `j`
is the low byte of its sequence number plus `j`, so the receiver checks
the bytes as well as the count. `stream` flag bit 0 waits for room to send
each chunk and ends the stream at the first wait that times out; without
it a chunk with no room is dropped and its number skipped. How the counts
add up is in [`notes/shared/linkstream.md`](notes/shared/linkstream.md).

## Handshake verbs: `mcu/src/handshake.h`

Blocks behind the attention line, on stream 2, answered on the bulk link
only. All integers little-endian.

| Verb | Request after verb and sequence | Reply, status 0 |
|---|---|---|
| 0x06 `pend` | count(4) interval_ms(2) size(2) | nothing; empties the queue, restarts the numbering, then makes `count` blocks, one every `interval_ms`, all at once for 0 |
| 0x07 `take` | max(1), 0 for no limit | taken(2) remaining(2), after the blocks as type 0x05 chunks; status 5 if asked on the serial port |
| 0x08 `hsstat` | flags(1); bit 0 resets after reading | levels(1: bit 0 ready, 1 wake, 2 attention) then eleven u32: attention raises, wake rises, wake falls, made, dropped, taken, takes, send failures, ready changes, main-loop wakes, queued |

`take` lowers the attention line before its reply leaves when nothing
remains. The lines and why: [`notes/mcu/handshake.md`](notes/mcu/handshake.md).

## Acquisition verb: `mcu/src/acq_run.h`

Converter samples as `acq` blocks (`shared/acq.h`), on stream 3, answered on
the bulk link only (status 5 on the serial port). All integers
little-endian.

| Verb | Request after verb and sequence | Reply, status 0 |
|---|---|---|
| 0x09 `acq`, op 1 start | 1, rate_hz(4), blocks(4, 0 for no limit) | tim_hz(4) prescaler(4) reload(4) sets(2) a0_at_base(2) dac_base(2); stops any run, reads A0 once with the digital-to-analog converter (DAC) held at `dac_base`, then starts. Status 3 below 10 Hz or above 800 kHz. |
| 0x09 `acq`, op 0 stop | 0 | as op 2, after stopping |
| 0x09 `acq`, op 2 status | 2 | running(1), then twelve u32: made, sent, dropped with the queue full, rejected on interval, direct memory access (DMA) overruns, converter overruns, send failures, DMA errors, clipped sets, gap_us (low 32 bits), blocks numbered, the queue's high-water mark |

The actual rate is `tim_hz / ((prescaler + 1) * (reload + 1))`. Each block
is one chunk numbered by production, so a missing number is a block the
reader did not get. Blocks queued when a stop arrives are still sent after
its reply. How it works: [`notes/mcu/acq_run.md`](notes/mcu/acq_run.md).

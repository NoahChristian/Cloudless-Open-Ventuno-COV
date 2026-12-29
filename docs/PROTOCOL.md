<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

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

`python/cov/linkframe.py` is a Python mirror for host tools and is tested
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
[`notes/shared/linkverb.md`](notes/shared/linkverb.md), and for adding a
verb of your own, [`VERBS.md`](VERBS.md).

| Status | Name | Meaning |
|---|---|---|
| 0 | `LINKV_S_OK` | the body is the answer |
| 1 | `LINKV_S_UNKNOWN` | no row has that verb number |
| 2 | `LINKV_S_DENIED` | the verb needs authorization this image does not give |
| 3 | `LINKV_S_BAD_ARGS` | the arguments have the wrong length or a value out of range |
| 4 | `LINKV_S_TOO_BIG` | the answer does not fit a frame |
| 5 | `LINKV_S_FAILED` | the arguments were understood and the work failed |

A reply with status 3 or 5 may carry a reason as plain text in its body;
`gpio`, the general-purpose input/output (GPIO) verb, always gives one when
it refuses a pin.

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
| 0x04 `stream` | count(4) size(2) flags(1); from image 0.6.12 then optionally xfer(2) inflight(1) burst(1): the most bytes a transfer, 0 for 4096; the transfers in flight, 1 to 4, 0 for 4; the USB controller's direct memory access (DMA) burst as the `HBSTLEN` code of `OTG_GAHBCFG` (0, 1, 3, 5, 7), 0xFF to leave it | sent(4) dropped(4) elapsed_us(4), after the chunks; with the longer request, after the last transfer completes, then transfers(4) build_us(4) send_us(4) |
| 0x05 `sinkstat` | flags(1); bit 0 resets after reading; from image 0.6.12 then optionally out_bytes(2), which bit 1 sets as the size of each receive buffer queued from then on, 512 to 4096 in steps of 512 | received(4) lost(4) late(4) bytes(4) bad_data(4) crc_errors(4) replies_dropped(4); with the longer request then out_transfers(4), receive buffers completed since the last reset, and out_bytes(4) |

A stream chunk is a frame whose payload is `stream(1) seq(4)` then data,
the sequence little-endian. Type 0x05 carries chunks from the device, sent
by `stream`; type 0x85 carries chunks from the host, counted by the device
and read with `sinkstat`. In both directions a test chunk's data byte `j`
is the low byte of its sequence number plus `j`, so the receiver checks
the bytes as well as the count. `stream` flag bit 0 waits for room to send
each chunk and ends the stream at the first wait that times out; without
it a chunk with no room is dropped and its number skipped. How the counts
add up is in [`notes/shared/linkstream.md`](notes/shared/linkstream.md).
The longer forms are for measuring the link
([`notes/mcu/usb_link.md`](notes/mcu/usb_link.md), "Setup and transfer");
a host that sends the short forms gets the short replies.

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
| 0x09 `acq`, op 1 start, the legacy form | 1, rate_hz(4), blocks(4, 0 for no limit), then from image 0.6.6 channels(1), 1 or 2, 1 if absent | tim_hz(4) prescaler(4) reload(4) sets(2) a0_at_base(2) dac_base(2); from 0.6.6 then channels(1) layout(1), and per channel at_base(2) triangle_amplitude(2); from 0.6.7 then per_trigger(1), the samples each timer trigger yields, 2 while the converters take turns on one channel, else 1. Samples A0 (and A1), and takes the digital-to-analog converter (DAC) over: stops op 5's test signal, reads each channel's pin once with the DAC held at `dac_base`, then starts, stepping the DAC's triangle on the pins it reads. Status 3 below 10 Hz, for another channel count, or above about 6.4 MHz on one channel to 0.6.9 and 3.158 MHz on two (2 MHz on 0.6.6, 800 kHz before it). On 0.6.8 and 0.6.9, one channel above 3.158 MHz delivers 6.32 MHz whatever was asked (notes/mcu/acq_run.md, "Two converters on one pin"). From 0.6.10 that pair is clocked for the rate asked, 2 x 240 MHz divided by a whole number, to 7.869 MHz; 7.9 MHz rounds to it, and status 3 comes from 7.934 MHz (the same note, "The converters' clock"). |
| 0x09 `acq`, op 4 collect, from 0.6.14 | 4, rate_hz(4), blocks(4), channels(1), then pins(1 a channel), Arduino numbers | op 1's reply to a request with a channel count; then pins(channels), the pins sampled; then the DAC's state as op 5 gives it. A channel's `triangle_amplitude` is nonzero only while op 5's triangle steps on that pin, and `dac_base` is 0 while it is stopped. Stops any run, then starts one that never starts, stops or changes the DAC. Status 3 with a reason for a pin it cannot sample or pair, or a rate its converters cannot reach (see below); status 5 with a reason for a pin the `gpio` verb holds, or while a legacy run holds the DAC. |
| 0x09 `acq`, op 5 test signal, from 0.6.14 | 5 for its state; 5, 0 to stop it; or 5, mask(1), bit 0 A0 and bit 1 A1, rate_hz(4), steps a second, then A0's and A1's amplitude(2), each 2^n - 1 from 1 to 2047 | the DAC's state: mask(1) stepping(1) tim_hz(4) prescaler(4) reload(4) base(2), then A0's and A1's amplitude(2), 20 bytes. A start replaces whatever was running. Status 3 for a mask past 3, an amplitude not 2^n - 1, or a rate below 10 Hz or above 3.158 MHz; status 5 while a legacy run holds the DAC |
| 0x09 `acq`, op 0 stop | 0 | as op 2, after stopping; a legacy run's DAC keeps driving its last value, and op 5's test signal keeps running |
| 0x09 `acq`, op 3 release, from 0.6.14 | 3 | as op 2, after stopping, stopping the test signal and turning both DAC channels off |
| 0x09 `acq`, op 2 status | 2 | running(1), then twelve u32: made, sent, dropped with every buffer waiting, rejected on interval, direct memory access (DMA) overruns, converter overruns, send failures, DMA errors, clipped sets, gap_us (low 32 bits), blocks numbered, the most blocks ever waiting |

The actual rate is `tim_hz / ((prescaler + 1) * (reload + 1))`. Each block
is one chunk numbered by production, so a missing number is a block the
reader did not get. Blocks waiting when a stop arrives are still sent after
its reply. In the legacy form channel 0 is A0 and channel 1 is A1; in a
collect, the pins in the order named. `layout` is the byte every block of
the run carries in its header (`shared/acq.h`). How it works:
[`notes/mcu/acq_run.md`](notes/mcu/acq_run.md).

The legacy form is every image's start before 0.6.14, kept byte for byte:
it drives the DAC's test triangle onto A0 (and A1) itself, and a reader
checks every sample against it. It leaves the DAC driving after it stops,
until op 3; connect nothing to A0 or A1 before then.

From 0.6.14 the test signal is its own call, op 5, and a collect, op 4,
only collects. The DAC's two channels reach A0 and A1 and no other pin, so
those are the only pins op 5 drives. To check another pin, wire it to A0 or
A1 and start the test signal there; to read your own signal on A0 or A1,
stop the test signal first. A reader judges a channel's samples against
the triangle when the test signal steps on that channel's pin and each of
its steps lasts a whole number of the run's timer periods, both read from
the collect's reply: `(prescaler + 1) x (reload + 1)` of the DAC's state is
k times the run's, so each step lasts k timer periods and the reader
predicts the triangle from block numbers. That holds for
`cov dac start --pins A0 --rate R` and a collect at `--rate N x R`, for any
whole N, up to 3.158 MHz; while the converters take turns, above 3.158 MHz,
the run's timer triggers once every two samples, so R is the collect's
rate over an even number. `cov acqstream` and `cov blocks` then say
`shape=checked` and count `bad_shape`; otherwise `shape=unchecked`, or
`shape=partial` when only some channels are judged, and the rest are
judged on their counts alone. `covlink` alone does not look at samples and
always says `shape=unchecked`. A collect's probe reads the pin as it is,
and is reported, not judged. A DAC still at a legacy run's last value is
`test=held:A0`, until op 3.

A collect may name these pins, by Arduino number; the reasons are in
[`notes/mcu/acq_run.md`](notes/mcu/acq_run.md), "Choosing the pins".

| Pins | Converters | One pin, fastest | Two pins, fastest |
|---|---|---|---|
| A0, A1, D2, D3, D41, D44, D46, D48, D50, D51, D52, D53 | ADC1 and ADC2 | 7.869 MHz, the two taking turns above 3.158 MHz | 3.158 MHz, any two different pins of this row |
| A2, A3, A4, A5, D6, D36, D38 | ADC3 alone | 3.158 MHz | none: ADC3 has no partner |

Any other pin is status 3. A pin the `gpio` verb holds in any mode but
released is status 5, "held by the gpio verb; release it first"; the `gpio`
verb refuses to change a pin a live run samples, with status 5, "is sampled
by a live acq run; stop it first". A run leaves its pins in analog mode,
which is what the `gpio` verb's released means, so either may take a pin
once the other has let it go.

## GPIO verb: `mcu/src/gpio_verb.h`

From image 0.6.14. The board's header pins, read and driven. Answered on
the bulk link and on the serial port alike.
A pin is named by its Arduino number, one byte.

| Verb | Request after verb and sequence | Reply, status 0 |
|---|---|---|
| 0x0A `gpio`, op 0 list | 0 | count(1), then number(1) mode(1) level(1) for each pin the image drives |
| 0x0A `gpio`, op 1 mode | 1, number(1), mode(1), then for an output level(1), 0 or 1, 0 if absent | number(1) mode(1) level(1): the mode after the change; the level read at once, so for an input with a pull it can be the level before the pull took hold, and an op 2 read gives the settled one |
| 0x0A `gpio`, op 2 read | 2, number(1) | number(1) mode(1) level(1); status 5 while the pin is released |
| 0x0A `gpio`, op 3 write | 3, number(1), level(1), 0 or 1 | number(1) mode(1) level(1), after the write; status 5 unless the pin is an output |

Modes: 0 released, 1 input, 2 input with pull-up, 3 input with pull-down,
4 output, push-pull, 5 output, open-drain. Released is analog mode with the
input off, as the chip leaves every pin at reset; a released pin reports
level 0xFF. An output takes its first level as it becomes one, so it never
shows the other level on the way. A pin keeps its mode until another mode
request or a restart of the microcontroller unit (MCU). A mode request for
a pin a live `acq` collect samples is status 5, "is sampled by a live acq
run; stop it first"; see the acquisition verb above for the other side.
A running reader holds the bulk link, so `cov gpio` asks over the serial
port when the bulk link is busy, or with `--serial`.

The pins are the 57 in `header-gpios` under `zephyr,user` in
`boards/cov/ventunoq_mcu/ventunoq_mcu.dts`, each with its number in
`header-pins`: D0 to D13, A2 to A5 (16 to 19) and D20 to D58, in Arduino's
numbering for this board ([`PROVENANCE.md`](PROVENANCE.md)). Any other
number is status 3 with the reason in the body, and so is every pin this
image uses for something else: A0 and A1 (14 and 15) for the converters and
the DAC, the link's and the handshake's lines, USB, Serial Wire Debug
(SWD), CAN, Inter-Integrated Circuit (I2C), the fan, the lights and the
power button. None of those is on the list, and `tools/gpiocheck.py`, run
in CI, fails if one ever is. `cov gpio` is the command-line client:

```
cov gpio list
cov gpio mode D25 output --level 1
cov gpio write D25 0
cov gpio mode A2 pull-up
cov gpio read A2
```

This project has not measured what the header pins drive or what the board
puts between them and the MCU. Check what a pin is connected to before
making it an output.

## Board verb: `mcu/src/board_verb.h`

From image 0.6.16. What the fan and the lights are really doing, in plain units.
Linux's own drivers reach them through the registers of chips this board does not
have, and see only what those registers can hold. It only reads. Answered on the
bulk link and on the serial port alike.

| Verb | Request after verb and sequence | Reply, status 0 |
|---|---|---|
| 0x0B `board` | none; anything more is status 3 | 32 bytes, below |

| Offset | Bytes | Meaning |
|---|---|---|
| 0 | 1 | layout, 1 |
| 1 | 1 | bit 0: Linux has set the fan. Bit 1: Linux never did, and the fan runs at the fallback speed. Bit 2: a light is dimmed |
| 2 | 8 | milliseconds since the microcontroller unit (MCU) started |
| 10 | 1 | the fan's drive, 0 to 255 |
| 11 | 4 | the fan's speed in revolutions per minute, counted from its pulses, two a revolution assumed; 0 when stopped |
| 15 | 4 | pulses counted since the MCU started; wraps around |
| 19 | 1 | who decides what the lights show: 0 Linux, 1 the missing-supply signal, 2 the power button, 3 the starting signal |
| 20 | 12 | the level of each line, 0 to 255: red, green and blue of light 0, then of lights 1 to 3 |

Numbers are little-endian. `cov board` is the command-line client.

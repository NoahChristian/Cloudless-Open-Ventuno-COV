# Protocol

The wire formats this project defines. The transports that carry them
arrive in Phases 4 and 4b; the formats exist now, and their selftests run
in continuous integration (CI).

## Layers

```
verbs          linkverb      request / reply by verb number, a status byte
frames         linkframe     self-delimiting frames with a CRC-16 check
byte pipe      transport     USB bulk (Ventuno Q) or SPI exchanges (UNO Q)
```

CRC is cyclic redundancy check; USB is Universal Serial Bus; SPI is Serial
Peripheral Interface.

One framing layer and one verb layer, shared by both boards. Only the byte
pipe differs, so everything above it is tested once.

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

## Verbs: `shared/linkverb.h`

A request names a verb and carries arguments; a reply carries a status byte
and a body. Verbs are a table, so adding one is a row. See
[`notes/shared/linkverb.md`](notes/shared/linkverb.md).

## Identity: `whoami`

The first verb on every image. The report format is the whoami
specification, vendored under `vendor/whoami-spec/`; `shared/whoami_app.c`
fills in this project's fields. Each microcontroller image reports for
itself, with its own appid token. Tokens are not registered yet
(`tools/linkgaps.py`, `whoami-tokens`).

## Transport status: `shared/linkstatus.h`

A transport describes itself as text `key=value` lines, so a host can read
what it is talking to without a version table. See
[`notes/shared/linkstatus.md`](notes/shared/linkstatus.md).

## Not yet defined

- The USB descriptors and endpoint layout of the Ventuno Q's vendor
  interface (Phase 4).
- The SPI exchange format on the UNO Q (Phase 4b).
- The `page` verb's request and stream format (Phase 3).

Each is specified here before its first image is flashed.

<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# linkstream: numbered chunks

`shared/linkstream.h`. A stream is a run of frames of one type whose
payloads begin `stream(1) seq(4)`, the sequence number little-endian.

## Why number what was not sent

The producer gives a number to every chunk it meant to send, including the
ones it had to drop because the transport had no room. A dropped chunk
therefore leaves a gap in the numbers, and a reader that never talks to the
producer can still say how much it did not get. Numbering only the chunks
that were sent would make a drop invisible at the far end.

## Two counts

The producer counts `sent` and `dropped`; the reader counts `received`,
`lost` (numbers skipped over), `late` (numbers behind the newest one seen)
and `foreign` (another stream's payloads, or ones too short to be a chunk).
For a clean run over a transport that neither loses nor reorders:

- `received` equals `sent`;
- `lost` equals `dropped`, except for drops after the last chunk the reader
  received, which no later number reveals;
- `late` is 0.

`cov usblink stream` checks exactly that against the producer's own
counts, which the microcontroller unit (MCU) returns in its reply.

## The first chunk sets the origin

A reader that joins partway has lost nothing it was present for, so the
first number it sees is where its counting starts. A lost first chunk
shows as `received` below `sent`, not as a gap.

## Wrap

Numbers are 32-bit and compared by unsigned difference, so the wrap at
2^32 needs no special case; a difference of 2^31 or more counts as late.

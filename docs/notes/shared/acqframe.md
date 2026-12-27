<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `shared/acqframe.h`

Design reasoning moved out of the source's comments; each heading here is
the name a comment in the source cites.

## Why a second writer

`acq_encode()` serializes a `struct acq_block`, whose samples are 32-bit
values added one at a time by `acq_push()`. Image 0.6.5 of the
microcontroller unit (MCU) made every block that way. Each sample was
loaded from the direct memory access (DMA) buffer and passed to
`acq_push()`, which stored it 4 bytes wide. `acq_encode()` then wrote it
again a byte at a time. linkstream copied the block into a chunk, and
linkframe copied the chunk into the transfer while computing the check.

The converter's DMA buffer already holds the samples in the wire's layout:
16-bit, little-endian, interleaved by set. So the frame can be built around
them. `acqf_open()` writes the headers, the caller copies the samples in a
word at a time and writes the flags, and `acqf_seal()` writes the check
field. The frame that results is an ordinary one, and nothing that reads it
can tell how it was written.

## Where everything lands

Offsets from the frame's first byte:

| Part | Short header (payload up to 254 bytes) | Long header |
|---|---|---|
| Frame header | 0 to 3 | 0 to 5 |
| Chunk header | 4 to 8 | 6 to 10 |
| Block header | 9 to 24 | 11 to 26 |
| Padding | 25 to 27, 3 bytes | 27, 1 byte |
| First sample | 28 | 28 |

The first sample is at byte 28 with either header. The samples are rounded
up to whole words, so the flags start on a word. After the flags, zero bytes
make the whole frame - header, payload and the 2-byte check field - a
multiple of four, and a reader ignores them. Frames written one after
another from a word boundary therefore all keep their samples on one.

## When the long header's payload would fit the short one

linkframe chooses the header by the payload's length. A payload just past
254 bytes with the short header's 3 bytes of padding can come out at 253 or
254 with the long header's 1 byte, and linkframe would give that payload
the short header. Then everything after the header would sit two bytes from
where the plan put it. The plan adds zero bytes after the flags, 4 at a
time, until the payload is past 254. The selftest checks every shape's header
against the size `linkf_encoded_size()` gives its payload.

## The two shapes the MCU sends

| Shape | Most sets | Frame | Sample bytes |
|---|---|---|---|
| One channel, unsigned 16-bit | 330 | 1020 bytes | 660 |
| Two channels, unsigned 16-bit | 198 | 1020 bytes | 792 |

Four 1020-byte frames fill a 4096-byte transfer to 4080 bytes. The selftest
asserts both rows, so a change to the layout that moves them fails there
first.

## How it is checked

`acqframe_selftest.c` plans and writes a frame for every channel count, width
and signedness, at every set count from one to the most, and reads each back
through linkframe's parser, the chunk header and `acq_decode()`. Every frame
must be whole words with its samples and flags on a word, carry the header
linkframe would give it, and give back every value and flag written. Two
frames written back to back must both arrive.

On 2026-12-20 four faults were planted in copies of the code outside the
tree, one at a time: padding forced to zero, frames not made whole words,
16-bit samples read without their sign, and nonzero padding accepted. The
selftests failed on each.

<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `shared/acq.h`

Design reasoning and history moved out of the source's comments. The source
keeps what each piece does and the constraint that keeps it correct; each
heading here is the name a comment in the source cites.

**Carried over with the code** (see `docs/PROVENANCE.md`). Dated
measurements below were taken on the board this library was written for.
They explain why the code looks the way it does; they are not claims about
either board here, and nothing in `STATUS.md` rests on them.

## The seam and its four invariants

**This is the slot a later project fills.** Everything above it - the framing, the
verbs, the identity report - is finished and does not know what a sample is.
Everything below it is one converter's driver. The whole value of the boundary
is that a block says enough about itself that a consumer never has to ask the
producer a question.

**Four invariants.** Each one exists because the obvious alternative has already
cost somebody real time, on this bench or a neighboring one.

1. **The interval is measured, not nominal.** A block carries the span it actually
   covered, taken from a counter, not the span it was supposed to cover. A
   consumer integrating energy, or deriving a rate, is wrong by exactly the
   clock error if it trusts the nominal figure - and a drifting boundary once
   over-reported an integral by a fifth without anything looking broken.

2. **A missing conversion is represented, not skipped.** Every position in a block
   has a sample and a provenance flag. A consumer can then treat consecutive
   samples as consecutive in time, which is the whole point. A stream that
   silently closes gaps cannot be asked "was there a gap here", because the
   question has already been answered wrongly.

3. **An implausible interval is rejected, not scaled.** A span outside the
   configured bounds is refused and the time is added to a visible gap total.
   Scaling it would invent data; dropping it silently would make the gap
   invisible. A clock step must not be able to manufacture samples that were
   never acquired.

4. **The producer never waits for the consumer.** Blocks cross a depth-one slot
   that overwrites, and counts what it overwrote. A slow consumer loses
   intermediate blocks and says so; it cannot stall the converter.

**And one rule about what must not cross.** Anything with memory - a filter, an
integrator, a running statistic - is computed where the samples are produced,
in order, and only its result crosses the slot. A filter fed from an
overwriting slot silently changes its own time constant whenever a block is
dropped, which is a wrong answer that looks like a right one.

**No allocation, no clock, no input or output.** Same rule as everything else in
this directory, so this compiles for the microcontroller and the Linux side
alike. Time arrives as an argument.

## Block sizing

**Sized to fit one frame**, which is a measured constraint rather than a round
number. A frame's payload is at most LINKF_MAX_PAYLOAD, 1016 bytes, and a
stream chunk's header takes 5 of them, so a block's whole encoding is at most
ACQ_MAX_BYTES, 1011 bytes.

**The bound is on bytes, since 2026-12-20.** A block is full when one more set
would take its encoding past 1011 bytes with 3 bytes of padding, the most
there can be. A set costs its samples at the block's width and one flag
byte, and the samples are rounded up to whole words:

```
16 + 3 + (sets x channels x width, rounded up to 4) + sets <= 1011
```

So the most sets depend on the shape, as `acq_sets_for()` computes them:

| Channels | 4-byte samples | 2-byte | 1-byte |
|---|---|---|---|
| 1 | 198 | 330 | 496 |
| 2 | 110 | 198 | 330 |
| 4 | 58 | 110 | 198 |
| 8 | 30 | 58 | 110 |

ACQ_MAX_SETS (496) and ACQ_MAX_SAMPLES (880, eight channels of 110) are the
largest of these, and size the arrays in `struct acq_block`. The selftest
checks that both are exactly what the bound allows, and that every shape's
most sets fit and one more does not.

**Before, the bound was on samples.** It was 192 samples of 4 bytes and at
most 48 sets, so 832 bytes at most. Until 2026-12-08 it was 4 channels by 48
sets, the same 192 samples; the converter that arrived that day is eight
analog inputs, and 8 x 48 is 1552 bytes, which no frame carries. Bounding the
product kept every block that could be built inside one frame. Bounding the
bytes does the same at every width, and lets a block of narrow samples be
larger. A block of 4-byte samples on one channel now holds 198 sets, where it
held 48.

48 sets was also far above the floor the link measurement set: at four
channels and 4 kSPS, one exchange per sample set would need 4000 exchanges
per second and the link sustains about 2380. Batching is not an optimization
here, it is the only thing that works.

## Sample width and alignment

**The layout byte.** Byte 15 of the header was reserved and always zero.
Since 2026-12-20 it says how the samples are stored: their width (4, 2 or 1
bytes), whether they are unsigned, and how many zero bytes of padding sit
between the header and the first sample. Every field zero is the layout
blocks always had, so a block from an image before 0.6.6 decodes as it did,
and the two blocks captured before then in `tests/linkframe/blocks.txt` are
unchanged.

**Why a narrower width.** The microcontroller unit's (MCU's) converter is
12-bit, and the 4-byte layout sent each code with two bytes that are always
zero. Two 16-bit samples fit the word one 4-byte sample took, so a second
channel costs no more of the link than the first did. Widening was not free
on the MCU either. Image 0.6.5 made every sample a 32-bit value through
`acq_push()` and wrote it again in `acq_encode()`. At 800 kHz those two were
17.7% of the MCU's time, 11.3 and 6.4 (`docs/MEASURED.md`, "2026-12-20, image
0.6.5: deeper buffers on the link").

**Why unsigned.** The converter's codes are unsigned. Twelve bits fit a
signed 16-bit sample, but a code from the converter's own oversampling can
reach 65535, and a signed 16-bit sample stops at 32767.

**Why the padding is a field.** A writer copies samples a word at a time when
they land on a word boundary in its buffer. Where they land depends on the
layers around the block: the frame's 4- or 6-byte header, the chunk's 5 and
the block's own 16 put the first sample 25 or 27 bytes past the frame's
start. A fixed rule in the format for those layers would break when any of
them changed. Instead the writer chooses the padding for where its block
lands, and the layout byte tells the reader. No reader needs to know where
the block was.

**The rest is whole words.** The samples are rounded up to a multiple of 4
bytes with zeros, so the flags start on a word too. A reader ignores bytes
after the flags, which lets a writer make each frame whole words; see
`docs/notes/shared/acqframe.md`.

**Zero means zero.** The padding and the bytes that round the samples up
must be zero, and a reader refuses a block where they are not. A writer whose
samples are one byte from where its layout byte says then produces a block
that is refused, where it would otherwise produce samples that are all wrong
by the same shift.

**A value that does not fit is refused.** `acq_push()` and `acq_encode()`
both return ACQ_E_RANGE for a value the block's width cannot hold. Cutting it
down to fit would send a different number under a correct check field.

## Starting a block

`acq_begin()` sets the header - start time, a zero span and set count, the
channel count and the sample width - and leaves the samples and flags as
they were. Until image 0.6.3 it cleared the whole `struct acq_block`, all
832 bytes, every block.

`acq_decode()` does the same since 2026-12-20. It cleared the whole struct
first, which was 832 bytes and is now 4040, for every block covlink reads.

Nothing reads past `sets`. `acq_push()` writes at `sets` and then counts it
up; `acq_close()`, `acq_encode()` and `acq_encoded_size()` read the first
`sets` flags and the first `sets` times `channels` samples. So the cleared
bytes beyond that were never read, and dropping the clear changes no output.
The selftests (`shared/acq_selftest.c`) ran unchanged against it. One
channel at 48 sets, the converter's block, fills 256 of the 832 bytes.

Measured on 0.6.2 (`docs/MEASURED.md`, "2026-12-20, processor load from
link transfers"): `memset` was 24.7% of the time of the microcontroller unit
(MCU) with the converter at
550 kHz. This clear is the only large `memset` on that path, and the C
library's `memset` in that image wrote one byte a loop.

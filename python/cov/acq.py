#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""acq - the host and Linux-side reader for acquisition blocks.

MIRROR, NOT REFERENCE. shared/acq.{c,h} is the reference and compiles for the
Linux side too, so production code there should link that object. This exists
for host tooling, where linking C is friction.

tools/test_acq.py checks this against blocks the C implementation actually
encoded, captured in tests/linkframe/blocks.txt. A disagreement is therefore a
test failure here rather than a block that one end reads differently from the
other.

THE COUNTS IN A BLOCK ARE INPUT. A block arrives over a link from firmware
that may be a different version, so the set and channel counts are checked
against what this build will accept BEFORE they are used to size anything. The
invariants the format rests on are documented once, in shared/acq.h.
"""

import struct

# The bound is on bytes: see shared/acq.h, where the same numbers are
# defined and the reason is written down.
MAX_BYTES = 1011
MAX_CHANNELS = 8
MAX_SETS = 496
MAX_SAMPLES = 880
HDR_BYTES = 16
MAX_PAD = 3

# The layout byte, the header's last, defined in shared/acq.h. Every field
# zero is the original layout: 4-byte signed samples straight after the
# header.
L_WIDTH = 0x03
L_UNSIGNED = 0x04
L_PAD = 0x18
L_PAD_SHIFT = 3
L_KNOWN = 0x1F

_CODE = {4: 0, 2: 1, 1: 2}
_FORMAT = {(4, False): "i", (2, False): "h", (2, True): "H", (1, False): "b", (1, True): "B"}


def shape_ok(channels, width, unsigned=False):
    return 1 <= channels <= MAX_CHANNELS and (width, bool(unsigned)) in _FORMAT


def layout(width, unsigned=False, pad=0):
    """The layout byte for this width, signedness and padding."""
    if (width, bool(unsigned)) not in _FORMAT or not 0 <= pad <= MAX_PAD:
        raise ValueError("no layout has %d-byte %s samples after %d byte(s) of padding"
                         % (width, "unsigned" if unsigned else "signed", pad))
    return _CODE[width] | (L_UNSIGNED if unsigned else 0) | (pad << L_PAD_SHIFT)


def wire_size(sets, channels, width=4, pad=0):
    """The bytes a block of this shape encodes to."""
    return HDR_BYTES + pad + (sets * channels * width + 3) // 4 * 4 + sets


def sets_for(channels, width=4):
    """The most sets a block of this shape can hold, at the most padding."""
    n = (MAX_BYTES - HDR_BYTES - MAX_PAD) // (channels * width + 1)
    while n > 0 and wire_size(n, channels, width, MAX_PAD) > MAX_BYTES:
        n -= 1
    return n


def fits(value, width, unsigned=False):
    """Whether `value` crosses at this width unchanged."""
    bits = 8 * width
    if unsigned:
        return 0 <= value < (1 << bits)
    return -(1 << (bits - 1)) <= value < (1 << (bits - 1))

F_GOOD = 0x00
F_FILLED = 0x01
F_CLIPPED = 0x02
F_SUSPECT = 0x04

FLAG_NAMES = ((F_FILLED, "filled"), (F_CLIPPED, "clipped"),
              (F_SUSPECT, "suspect"))


class BlockError(Exception):
    """A block that cannot be trusted. Never a partially decoded one."""


def flag_text(flag):
    if flag == F_GOOD:
        return "good"
    names = [name for bit, name in FLAG_NAMES if flag & bit]
    unknown = flag & ~(F_FILLED | F_CLIPPED | F_SUSPECT)
    if unknown:
        # An unrecognized provenance bit is reported, not dropped. A newer
        # firmware marking samples in a way this build does not understand
        # must not have that marking silently become "good".
        names.append("unknown:0x%02X" % unknown)
    return "+".join(names)


class Block(object):
    __slots__ = ("t_start_us", "interval_us", "sets", "channels", "width",
                 "unsigned", "pad", "sample", "flag")

    def __init__(self):
        self.t_start_us = 0
        self.interval_us = 0
        self.sets = 0
        self.channels = 0
        self.width = 4           # bytes a sample takes on the wire: 1, 2 or 4
        self.unsigned = False    # widths 1 and 2 only
        self.pad = 0             # as decoded; encode() writes the pad it is given
        self.sample = []     # flat, interleaved by set
        self.flag = []

    def set_values(self, index):
        """The channel values of one sample set."""
        base = index * self.channels
        return self.sample[base:base + self.channels]

    def channel(self, ch):
        """One channel across the whole block."""
        return [self.sample[i * self.channels + ch] for i in range(self.sets)]

    def good_sets(self):
        return sum(1 for f in self.flag if f == F_GOOD)

    def filled_sets(self):
        return sum(1 for f in self.flag if f & F_FILLED)

    def __repr__(self):
        return ("Block(t_start_us=%d, interval_us=%d, sets=%d, channels=%d, "
                "filled=%d)" % (self.t_start_us, self.interval_us, self.sets,
                                self.channels, self.filled_sets()))


def encoded_size(sets, channels, width=4, pad=0):
    return wire_size(sets, channels, width, pad)


def encode(block, pad=0):
    """The block's bytes, with `pad` zero bytes before its samples. A value
    its width cannot hold is refused, never cut down to fit."""
    lay = layout(block.width, block.unsigned, pad)
    if not shape_ok(block.channels, block.width, block.unsigned):
        raise ValueError("no block has %d channel(s)" % block.channels)
    for v in block.sample:
        if not fits(v, block.width, block.unsigned):
            raise ValueError("%d does not fit a %d-byte %s sample"
                             % (v, block.width, "unsigned" if block.unsigned else "signed"))
    out = bytearray(struct.pack("<QIHBB", block.t_start_us, block.interval_us,
                                block.sets, block.channels, lay))
    out += bytes(pad)
    count = len(block.sample)
    out += struct.pack("<%d%s" % (count, _FORMAT[(block.width, bool(block.unsigned))]),
                       *block.sample)
    out += bytes(-(count * block.width) % 4)
    out += bytes(block.flag)
    return bytes(out)


def decode(data):
    data = bytes(data)
    if len(data) < HDR_BYTES:
        raise BlockError("%d bytes is too short to hold a block header (%d)"
                         % (len(data), HDR_BYTES))

    t_start, interval, sets, channels, lay = struct.unpack_from(
        "<QIHBB", data, 0)

    # A layout this build does not know is refused rather than read as the
    # nearest one it does: read at the wrong width, every sample after the
    # first is a different number.
    if lay & ~L_KNOWN or lay & L_WIDTH == 3:
        raise BlockError("layout byte 0x%02X is not one this build reads" % lay)
    width = 4 >> (lay & L_WIDTH)
    unsigned = bool(lay & L_UNSIGNED)
    pad = (lay & L_PAD) >> L_PAD_SHIFT
    if unsigned and width == 4:
        raise BlockError("layout byte 0x%02X asks for unsigned 4-byte samples" % lay)

    # Bounds before arithmetic. A count trusted without a bound is not a
    # count; it is whatever the sender decided this reader should allocate.
    if channels == 0 or channels > MAX_CHANNELS:
        raise BlockError("channel count %d is outside 1..%d"
                         % (channels, MAX_CHANNELS))
    if sets > MAX_SETS:
        raise BlockError("set count %d exceeds the %d this build accepts"
                         % (sets, MAX_SETS))
    if sets * channels > MAX_SAMPLES:
        raise BlockError("%d sets x %d channels is %d samples, past the %d "
                         "this build accepts" % (sets, channels,
                                                 sets * channels, MAX_SAMPLES))

    need = wire_size(sets, channels, width, pad)
    if need > MAX_BYTES:
        raise BlockError("block claims %d sets x %d channels of %d byte(s), %d bytes, "
                         "past the %d one frame carries" % (sets, channels, width,
                                                            need, MAX_BYTES))
    if len(data) < need:
        raise BlockError("block claims %d sets x %d channels, needing %d bytes, "
                         "but only %d arrived" % (sets, channels, need, len(data)))

    count = sets * channels
    n = HDR_BYTES + pad
    flags_at = need - sets
    # The padding must be zero, as in shared/acq.c: a writer that put its
    # samples somewhere its layout byte does not say shows up here.
    if any(data[HDR_BYTES:n]) or any(data[n + count * width:flags_at]):
        raise BlockError("padding that is not zero, in a block of layout 0x%02X" % lay)

    b = Block()
    b.t_start_us = t_start
    b.interval_us = interval
    b.sets = sets
    b.channels = channels
    b.width = width
    b.unsigned = unsigned
    b.pad = pad
    b.sample = (list(struct.unpack_from("<%d%s" % (count, _FORMAT[(width, unsigned)]), data, n))
                if count else [])
    b.flag = list(data[flags_at:flags_at + sets])
    return b


def describe(block):
    """A readable rendering, for a console or a capture."""
    lines = ["t_start %d us   interval %d us   %d set(s) x %d channel(s)   %d-byte %s"
             % (block.t_start_us, block.interval_us, block.sets, block.channels,
                block.width, "unsigned" if block.unsigned else "signed")]
    if block.interval_us and block.sets:
        lines.append("  mean set spacing %.1f us"
                     % (block.interval_us / float(block.sets)))
    lines.append("  provenance: %d good, %d filled"
                 % (block.good_sets(), block.filled_sets()))
    for i in range(block.sets):
        lines.append("  [%2d] %-18s %s"
                     % (i, flag_text(block.flag[i]),
                        " ".join("%11d" % v for v in block.set_values(i))))
    return "\n".join(lines)

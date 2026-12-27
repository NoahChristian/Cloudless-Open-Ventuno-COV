<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Why the matrix unit is not measured yet

The Ventuno Q's compute digital signal processor (DSP) has a matrix unit,
the Hexagon matrix extensions (HMX). Phase 8 measured every other compute
engine on the board. HMX is not measured yet:

- **Open compiler support is new and unreleased.** LLVM added the HMX
  instructions to its main branch in November and December 2026. No LLVM
  release has them yet, so HMX code needs a clang built from that branch;
  the rest of this project's DSP code builds with a released clang.
- **The request that powers HMX up has no open definition found.**
  Qualcomm's own open code powers HMX up through the DSP's runtime before
  using it, and takes that request's layout from Qualcomm's Hexagon software
  development kit (SDK). The SDK is available only under Qualcomm's license
  agreement, which makes it confidential, so nothing built with it can be
  published here and no reader could rebuild it.
- **An unsigned DSP session is not what stops it.** Another open project,
  built with the SDK, reports HMX results on this board from an unsigned
  session.

Qualcomm has been asked, in its open FastRPC repository, to publish the
two headers HMX needs, one for the power request and one for reserving and
locking HMX:
[`qualcomm/fastrpc#451`](https://github.com/qualcomm/fastrpc/issues/451).

The SDK was also set aside for a reason of this project's own: it is built
with an artificial intelligence (AI) assistant, and where the assistant
processes what it reads could not be confirmed. Reading the SDK through it
was stopped when that was found, and nothing from the SDK is in this
repository.

Qualcomm's GenieX, whose DSP code comes already built, has a setting for the
matrix unit. With it at the default, a 4-billion-parameter language model read
its prompt at about 1,520 tokens a second, against 46 with the setting on the
vector unit ([`MEASURED.md`](MEASURED.md#2026-12-25-geniex-on-the-npu-the-same-4b-file-and-a-mixture-of-experts-model)).
That shows what the unit is worth to this board. It does not make the unit
open: the code cannot be rebuilt without the SDK.

HMX results measured by someone working under Qualcomm's agreement could
still be added, as results only. The record is in `MEASURED.md`:
["An open route to the matrix extensions"](MEASURED.md#2026-12-19-an-open-route-to-the-matrix-extensions).

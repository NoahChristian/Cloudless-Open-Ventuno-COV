<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The neural processing unit, through Qualcomm's C API

`bench/npu/qnnbench.c` builds a synthetic network at run time through the
C API of Qualcomm AI Engine Direct (QNN), runs it on the neural processing
unit (NPU) and on the central processing unit (CPU), times both, and
compares their outputs. Measured results are in
[`MEASURED.md`](../../MEASURED.md), "the NPU on synthetic networks".

## Why it builds its own network

Qualcomm's archive for Ubuntu, `ppa:ubuntu-qcom-iot/qcom-ppa`, carries the
QNN runtime (`qairt-libs`), its digital signal processor (DSP) side
(`qairt-dsp-binaries`), headers (`qairt-headers`) and tools
(`qairt-tools`). The tools include `qnn-net-run`, which runs a model, and
`qairt-converter`, which makes one from an Open Neural Network Exchange
(ONNX) file; but the converter is a Python script that imports
`qti.aisw`, which no package in that archive provides. It ships with the full Qualcomm AI Runtime (QAIRT) software
development kit from Qualcomm's own site, under terms this project has not
read. So with the archive alone there is no model to hand `qnn-net-run`.

QNN's C API needs none: `graphCreate`, `tensorCreateGraphTensor`,
`graphAddNode` and `graphFinalize` describe a network op by op, and the
Hexagon Tensor Processor (HTP) backend prepares it for the NPU on the board
itself through `libQnnHtpPrepare.so`, which `qairt-libs` installs.

## What it runs

Two shapes, both made of the operations every network leans on most:

- `--net mlp`: a `B x K` input through `L` fully connected layers, `K` to
  `K`, each followed by a ReLU.
- `--net conv`: a `1 x H x H x C` input (channels last) through `L` 3x3
  convolutions, `C` to `C`, stride 1, padding 1, each followed by a ReLU.

Weights and inputs come from a fixed-seed generator, so every run sees the
same network and the same synthetic dataset of `--samples` inputs. Weights
are scaled by the layer's fan-in so values keep their size through the
ReLUs, which is what lets the comparison mean something: about half of
every output is non-zero.

The NPU runs the graph in 16-bit floating point, set by the HTP backend's
precision option; the CPU backend runs it in 32-bit. `match` gives the
largest difference between the two over every sample, relative to the
largest CPU output.

Floating-point operations are counted as two per multiply-add, from the
layer sizes; the bias and ReLU are left out.

## Building and running

The headers are Qualcomm's and their license allows no redistribution, so
this repository carries none. On the board, `apt-get download
qairt-headers` and `dpkg -x` it anywhere; copy `usr/include/QNN` to the
computer that builds, outside the repository. Then, with gcc's aarch64
Linux cross compiler:

```sh
aarch64-linux-gnu-gcc -O2 -Wall -Wextra -std=c11 -I<QNN headers> \
    -o build/qnnbench bench/npu/qnnbench.c -ldl -lm
```

On the board, with `qairt-libs` installed (`sudo apt install qairt-libs`
from Qualcomm's archive; installing it accepts Qualcomm's AI Stack
License, see [`LEDGER.md`](../../../LEDGER.md)):

```sh
ADSP_LIBRARY_PATH=/usr/lib/dsp/cdsp ./qnnbench --net conv --hw 56 --channels 64 --layers 8
```

It runs as the ordinary user: no root, no container. The program loads
`libQnnHtp.so` and `libQnnCpu.so` with `dlopen` and links neither, so the
closed runtime stays a separate library loaded at run time
([`LICENSING.md`](../../LICENSING.md)).

## Teardown

The first version left the context, device and backend for the process's
exit to clean up. The HTP backend then printed a page of errors as it
exited, naming an undefined mutex handle and ending "Failed to clean up
hexNNGraph"; why was not traced. Freeing them in reverse order before exit
leaves the error log empty, which is how every run in MEASURED was made.

## The performance vote

Without one, the runtime's default policy picks the NPU's clock, and on
this board it picked one about as slow as the lowest corner tried.
`--perf svs|nom|turbo|max` asks for more, through the interface Qualcomm
documents in `HTP/QnnHtpPerfInfrastructure.h`: `deviceGetInfrastructure`
gives the HTP's `createPowerConfigId`, `setPowerConfig` and
`destroyPowerConfigId`, and the vote is one dynamic clock and voltage
scaling (DCVS) configuration, version 3:

- automatic scaling off, and performance mode;
- sleep off, with a sleep latency of 40 us;
- the core's and the bus's voltage corners, minimum, target and maximum,
  all the one named;
- with it, a remote procedure call (RPC) control latency of 100 us and
  the longest RPC polling time the header allows, 9999 us.

The vote is made after the device is opened and before the graph is
built, and destroyed before the device is freed. Whether a vote outlives
a process that exits without destroying it has not been tried.

## 8-bit integers

`--dtype int8` builds the NPU's graph with every tensor in 8 bits: the
input, the weights, each layer's output before and after its ReLU, and
the graph's output, all unsigned with a scale and an offset
(`float = (q + offset) * scale`, as `QnnTypes.h` defines it), and the
biases in 32 bits at the input's scale times the weights'. The CPU still
runs the same network in 32-bit floating point, so `match` measures what
8 bits cost.

The ranges are fixed, not calibrated from data:

- the inputs, [-1, 1], which is what the generator makes;
- each layer's output, [-6, 6] before the ReLU and [0, 6] after, set by
  `ACT_RANGE` from the largest output the float runs gave, 4.24;
- each weight tensor across its own largest value.

A real model would calibrate each tensor's range from data, which usually
lowers the error. The program quantizes the inputs before the timing and
turns the outputs back into floats after it, so neither is timed.

Operations are counted the same way in both types, two per multiply-add;
for 8-bit the printed `gflops` is integer operations.

## Power and a sustained load

`--hold SECONDS` runs inferences back to back for that long after the
timed ones, reading the board's input power through `bench/power.h`, as
the other benchmarks do ([power.md](power.md)). Before opening any
backend the program takes the idle reading: readings 50 ms apart for 5 s,
asleep. It prints the rise over that, the energy per inference, and the
operations a second per watt of rise. `--window SECONDS`, 10 unless set,
prints each window's rate, board power and the hottest of the kernel's
thermal zones as the hold goes, which is how a clock that does not hold
under load would show. The fan's own power is part of the board's, and
its state is not printed; read it from Linux's `emc2305` hardware
monitor alongside.

## Not done

- A real model through QNN. A small language model runs on the NPU through
  llama.cpp instead ([MEASURED](../../MEASURED.md#2026-12-21-a-language-model-on-the-npu-and-the-cpu-through-llamacpp)).
- Calibrated 8-bit ranges.
- Holds longer than eight minutes, and at a known room temperature.

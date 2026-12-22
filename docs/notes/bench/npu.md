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

## Not done

- No power vote: the NPU ran at whatever clock the runtime's default
  policy chose. QNN's HTP performance infrastructure can request a higher
  one, which may raise the figures.
- No quantized (8-bit integer) graph, the form the NPU is fastest at.
- No measurement of power drawn.

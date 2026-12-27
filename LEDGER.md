<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Openness ledger

One row per software component on the Arduino Ventuno Q (ABX00181): what it
is, where it runs, its license, whether its source is published, whether
this project replaces it, whether it needs a cloud service or a container,
and what the closed part costs. Rows marked `UNO Q` or `both` also cover the
Arduino UNO Q (ABX00162), which was in scope until 2026-12-18; its parts are
kept as read and are not maintained.

**Facts, not accusations.** A row records what was read, where, and when.
`unverified` means nobody has checked it yet; the row says what is missing,
and names the phase or part of the plan that will check it, if one does. A
cost is a measurement in `docs/MEASURED.md` or it is `not measured`.

`tools/ledgercheck.py` refuses a row without a license, a known tier, a
known board or a date, and runs in continuous integration (CI).

## Columns

- **Board**: `Ventuno Q`, `UNO Q` or `both`.
- **License**: the SPDX identifier, as read from the source's own license
  file on the date checked; `proprietary` and where that was read, when the
  source grants no license; or `unverified` and the reason.
- **Source**: the published repository, or `no`.
- **Replaced here**: `no`, or the phase that provides an open alternative.
  Replacing is never the same as removing: the vendor path keeps working
  unless the README says what it costs.
- **Cloud / container**: whether the component needs an online service or
  a container runtime to do its job.
- **Closed-part cost**: what the closed part costs in time, throughput or
  capability, measured, with a pointer into `docs/MEASURED.md`.
- **Tier**:
  - `open`: published source under an open license; nothing to do.
  - `1`: open but awkward. The license or the packaging makes reuse harder
    than it needs to be: strong copyleft, per-file mixes, container-only.
  - `2`: closed, and replaceable by a third party.
  - `3`: closed in the vendor's default, with an open stack that already
    exists upstream.
  - `4`: closed, and only Qualcomm can open it.
  - `unverified`: not classified until the row's license is read.

## Components

| Component | Board | Runs on | License | Source | Replaced here | Cloud / container | Closed-part cost | Tier | Checked |
|---|---|---|---|---|---|---|---|---|---|
| Arduino Zephyr core and board variants (`arduino_ventuno_q_stm32h5f5xx`, `arduino_uno_q_stm32u585xx`) | both | microcontroller | Apache-2.0 | [arduino/ArduinoCore-zephyr](https://github.com/arduino/ArduinoCore-zephyr) | Phase 3, on the Ventuno Q: `mcu/` replaces its bootloader (2026-12-18) | no | not measured | open | 2026-12-18 |
| Zephyr real-time operating system (RTOS) | both | microcontroller | Apache-2.0 | [zephyrproject-rtos/zephyr](https://github.com/zephyrproject-rtos/zephyr) | no; this project builds on it | no | none | open | 2026-12-10 |
| CANnectivity, a USB-to-CAN firmware module (the `gs_usb` class) | Ventuno Q | microcontroller | Apache-2.0 (its `LICENSE`) | [CANnectivity/cannectivity](https://github.com/CANnectivity/cannectivity) | no; this project's own image builds on it, v1.5.0, for `can0` to `can2` | no | none | open | 2026-12-18 |
| STM32 hardware abstraction layer (HAL) module, `hal_stm32` | both | microcontroller | BSD-3-Clause, Apache-2.0, MIT and ST SLA0044, per file (its `LICENSE`) | [zephyrproject-rtos/hal_stm32](https://github.com/zephyrproject-rtos/hal_stm32) | no | no | not measured | 1 | 2026-12-10 |
| Bridge, microcontroller side (`Arduino_RouterBridge`) | both | microcontroller | MPL-2.0 | [arduino-libraries/Arduino_RouterBridge](https://github.com/arduino-libraries/Arduino_RouterBridge) | Phase 4, 2026-12-18: this project's bulk link, `mcu/src/usb_link.c` (MIT), on the own image | no | no closed part; 0.4.3 on the Ventuno Q: 2.8 to 4.8 ms median per call from Linux, payloads capped at 232 bytes, and a burst of notifications from Linux stops it until the MCU is reset ([MEASURED, 2026-12-18](docs/MEASURED.md#2026-12-18-stock-bridge-calls-to-the-mcu-both-directions)) | 1 | 2026-12-18 |
| Bridge router daemon (`arduino-router`) | both | Linux | GPL-3.0-or-later (its README, read 2026-12-27) | [arduino/arduino-router](https://github.com/arduino/arduino-router) | Phase 4, 2026-12-18: `python/cov/usblink.py` (MIT), a user-space client for this project's bulk link | no | no closed part; its own cost on the Ventuno Q, Linux to Linux through the router, is 0.9 to 4.6 ms median per call, most of it deep-idle wake-up ([MEASURED, 2026-12-17 and 2026-12-18](docs/MEASURED.md)) | 1 | 2026-12-18 |
| App manager (`arduino-app-cli`) | both | Linux | GPL-3.0-or-later (its README, read 2026-12-27) | [arduino/arduino-app-cli](https://github.com/arduino/arduino-app-cli) | no | container: on the Ventuno Q its unit starts after `docker.service`, and the stock image holds eight container images, five from `ghcr.io/arduino/app-bricks`; none was running. Cloud: unverified | not measured | 1 | 2026-12-18 |
| App Lab desktop application | both | PC | GPL-3.0 | [arduino/arduino-app-lab](https://github.com/arduino/arduino-app-lab) | no | unverified: not checked | not measured | 1 | 2026-12-21 |
| Python `arduino.app_utils` and Bricks (`app-bricks-py`) | both | Linux | MPL-2.0 | [arduino/app-bricks-py](https://github.com/arduino/app-bricks-py) | optional: a `call` / `notify` / `provide` compatibility shim (`docs/PLAN.md`) | unverified: not checked | not measured | 1 | 2026-12-10 |
| Large language and vision model service (`genie`) container image | Ventuno Q | Linux, in a container | unverified: the image's license has not been read | no published source found | no | yes: distributed as a container image | not measured | unverified | 2026-12-10 |
| FastRPC user-space library (`libcdsprpc`) | Ventuno Q | Linux | BSD-3-Clause (its `LICENSE.txt`) | [qualcomm/fastrpc](https://github.com/qualcomm/fastrpc), formerly `quic/fastrpc`; its headers are vendored in `vendor/fastrpc/` | no | no | none | open | 2026-12-19 |
| Hexagon digital signal processor (DSP) runtime: QuRT and FastRPC skeleton libraries; the Hexagon software development kit (SDK) carries them too | Ventuno Q | Hexagon DSP | proprietary: the board's copies come from Ubuntu's `linux-firmware-dragonwing` 20260612, whose copyright file marks the Qualcomm files "All Rights Reserved. Confidential and Proprietary" ([PROVENANCE](docs/PROVENANCE.md)); the SDK is confidential under Qualcomm's license agreement | no | no | no | not measured. Loading code does not need the SDK: an unsigned module built with upstream clang runs in the stock image's unsigned DSP process, `fastrpc_shell_unsigned_3` ([MEASURED, 2026-12-18](docs/MEASURED.md)). One FastRPC call costs 143 to 697 us, at least as long as the HVX filter's own work ([MEASURED, 2026-12-18](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine)). The Hexagon matrix extensions (HMX) are not usable without the request that powers them up, whose only definition found is in the SDK ([MEASURED, 2026-12-19](docs/MEASURED.md#2026-12-19-asking-qualcomm-for-the-two-headers)) | 4 | 2026-12-19 |
| Qualcomm AI Engine Direct (QNN) / QAIRT neural processing unit (NPU) libraries | Ventuno Q | Linux and Hexagon | proprietary: Qualcomm's "AI Stack License", read from `qairt-libs` 2.49.0 in Qualcomm's Ubuntu package archive; revocable at any time without cause; distribution only in object code built into one's own application, never on its own; no reverse engineering; benchmarking allowed ([PROVENANCE](docs/PROVENANCE.md#neural-processing-unit-runtime-license-read-2026-12-21)) | [`ppa:ubuntu-qcom-iot/qcom-ppa`](https://launchpad.net/~ubuntu-qcom-iot/+archive/ubuntu/qcom-ppa), object code only | no: not installed on the board's Linux as shipped; Arduino ships them inside its `ei-qnn-models-runner` container. `bench/npu/qnnbench.c` drives them from the board's own Linux, loaded at run time, after the owner installs `qairt-libs` | as shipped, only inside an App Lab container; installed from the archive they need neither a container nor a cloud service, and run as the ordinary user ([MEASURED](docs/MEASURED.md#2026-12-21-the-npu-on-synthetic-networks)) | the only route to the NPU. No model converter in the archive: `qairt-converter` needs a Python package only Qualcomm's full kit carries, so networks are built through the C API. This project cannot ship them in its package or releases; each user installs them and accepts the terms. They cannot be studied for the HMX power request, which section 2a rules out | 4 | 2026-12-21 |
| Hexagon compiler toolchain (`toolchain_for_hexagon`) | Ventuno Q | build host | BSD-3-Clause (as GitHub reports it) | [qualcomm/toolchain_for_hexagon](https://github.com/qualcomm/toolchain_for_hexagon) | no | no | none | open | 2026-12-10 |
| FastRPC interface compiler (`QAIC`), which generates the DSP calls' stub and skel from interface files | Ventuno Q | build host | BSD-3-Clause-Clear (its `LICENSE.txt`) | [qualcomm/QAIC](https://github.com/qualcomm/QAIC) | no | no | none | open | 2026-12-19 |
| clang and lld built from LLVM's main branch (`f55a4524915`), the only open compiler with the Hexagon matrix extensions (HMX) so far | Ventuno Q | build host | Apache-2.0 with LLVM exception | [llvm/llvm-project](https://github.com/llvm/llvm-project) | no | no | none | open | 2026-12-19 |
| llama.cpp | both | Linux | MIT | [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) | no | no | none | open | 2026-12-10 |
| hexagon-qwen4-v75, a language model engine for this board's DSP | Ventuno Q | Linux and Hexagon | MIT | [zenodante/hexagon-qwen4-v75](https://github.com/zenodante/hexagon-qwen4-v75) | no | no | its optional matrix unit path needs Qualcomm's Hexagon SDK and was left out; its vector path builds with upstream clang and writes 11.3 to 15.4 tokens a second on a 35-billion-parameter model ([MEASURED, 2026-12-24](docs/MEASURED.md#2026-12-24-a-35-billion-parameter-model-on-the-dsps-vector-unit-with-open-tools)) | open | 2026-12-24 |
| llama.cpp NPU runner container image (`llamacpp-npu-runner`) | Ventuno Q | Linux, in a container, and Hexagon | MPL-2.0 by the image's label; the llama.cpp inside is MIT, at upstream commit `f113e02d5` | [arduino/app-bricks-py](https://github.com/arduino/app-bricks-py), [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) | no | yes: distributed as a container image; its llama.cpp reaches the NPU through FastRPC, with no QNN | building its DSP half needs Qualcomm's Hexagon SDK, not done here. On the NPU it writes 2.7 times slower than 4 central processing unit (CPU) threads ([MEASURED, 2026-12-21](docs/MEASURED.md#2026-12-21-a-language-model-on-the-npu-and-the-cpu-through-llamacpp)) | 1 | 2026-12-21 |
| GenieX, Qualcomm's application for language models | Ventuno Q | Linux and Hexagon | BSD-3-Clause (its `LICENSE`); its README adds that use is also subject to Qualcomm's website terms, and its download carries QNN's closed libraries with no license file for them ([PROVENANCE](docs/PROVENANCE.md#geniex-licenses-read-2026-12-25)) | [qualcomm/GenieX](https://github.com/qualcomm/GenieX) | no | no | its llama.cpp comes with the DSP half already built, and rebuilding that needs Qualcomm's Hexagon SDK, not done here. Through it the NPU writes 14.1 to 14.3 tokens a second on a 4-billion-parameter model, against 5.2 through Arduino's image ([MEASURED, 2026-12-25](docs/MEASURED.md#2026-12-25-geniex-on-the-npu-the-same-4b-file-and-a-mixture-of-experts-model)) | 1 | 2026-12-25 |
| LiteRT | both | Linux | Apache-2.0 | [google-ai-edge/LiteRT](https://github.com/google-ai-edge/LiteRT) | no | no | none | open | 2026-12-10 |
| ONNX Runtime | both | Linux | MIT | [microsoft/onnxruntime](https://github.com/microsoft/onnxruntime) | no | no | none | open | 2026-12-10 |
| Adreno 623 graphics processing unit (GPU) driver stack in the stock image | Ventuno Q | Linux | unverified: Mesa's license file not yet read | [mesa/mesa](https://gitlab.freedesktop.org/mesa/mesa) | no: the stock image already runs Mesa 25.2.8 on the kernel's `msm` driver; Phase 8 added its OpenCL driver, Rusticl (`mesa-opencl-icd`) | no | no closed driver; at 4096-sample blocks a launch costs more than the work ([MEASURED, 2026-12-18](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine)) | unverified | 2026-12-18 |
| Adreno GPU microcode: `qcom/a650_sqe.fw` and `qcom/a623_gmu.bin`, with `qcom/qcs8300/a623_zap.mbn` present | Ventuno Q | GPU | unverified: shipped in Ubuntu's `linux-firmware`; terms not yet read | no | no | no | not separable: every GPU kernel in Phase 8 ran with it ([MEASURED, 2026-12-18](docs/MEASURED.md#2026-12-18-phase-8-the-reference-kernels-on-each-compute-engine)) | 4 | 2026-12-18 |
| QCS8275 boot firmware and secure-world firmware | Ventuno Q | system on chip (SoC) | unverified: not read; the images are in the Phase 1 storage backup | unverified: not checked | no | no | not measured | unverified | 2026-12-10 |
| QRB2210 boot firmware and secure-world firmware | UNO Q | SoC | unverified: Phase 1 reads the image | unverified: Phase 1 | no | no | not measured | unverified | 2026-12-10 |
| Linux kernel in the stock image | both | SoC | unverified: the source package's license file not yet read. On the Ventuno Q the kernel is Ubuntu's `linux-qcom` 6.8.0-1093.98 since the 2026-12-18 updates, 6.8.0-1078.83 before, and on both no loaded module carries the out-of-tree or proprietary taint ([MEASURED, 2026-12-19](docs/MEASURED.md#2026-12-19-the-ledgers-kernel-row-on-kernel-1093)) | unverified: where Ubuntu publishes `linux-qcom` not yet checked | no | no | not measured | unverified | 2026-12-19 |
| Open On-Chip Debugger (OpenOCD), the microcontroller flasher | both | Linux | GPL-2.0-or-later (its `COPYING`) | [openocd-org/openocd](https://github.com/openocd-org/openocd); the Ventuno Q image ships Arduino's fork in `/opt/openocd`, 0.12.0+dev-g41b6a6ea4, from [arduino/OpenOCD](https://github.com/arduino/OpenOCD) | no; Phase 2 drives it as a separate program | no | none | open | 2026-12-18 |
| Python `cryptography` package, the signature check in the MCU flasher | Ventuno Q | Linux | Apache-2.0 OR BSD-3-Clause | [pyca/cryptography](https://github.com/pyca/cryptography); the image ships it as `python3-cryptography` 41.0.7 | no; Phase 2 calls it, and installs nothing | no | none | open | 2026-12-18 |
| Python's package installer `pip`, with `wheel`, which installs this project's `cov` package on the board | Ventuno Q | Linux | MIT (Debian's copyright files call it `Expat`) | [pypa/pip](https://github.com/pypa/pip), [pypa/wheel](https://github.com/pypa/wheel); installed from Ubuntu's archive as `python3-pip` 24.0+dfsg-1ubuntu1.3 and `python3-wheel` 0.42.0-2 | no; added to the image on 2026-12-20, without recommended packages | no | none | open | 2026-12-20 |
| This project: transport, tools and firmware | both | all | MIT | this repository | n/a | no | none | open | 2026-12-10 |

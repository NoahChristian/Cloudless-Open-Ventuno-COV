<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Terms used in this repository

**Abbreviations are expanded on first use in each file and then used in short
form.** The file is the unit, because a reader opens one file. This list is
where a term can be looked up when that fails, and it is what
`tools/acrocheck.py` reads:

```
python tools/acrocheck.py                     every tracked .md
python tools/acrocheck.py --list              undefined terms, with counts
python tools/acrocheck.py --first-use README.md
python tools/acrocheck.py --selftest          both directions
```

The check asks only whether a term is defined here, which is a fact about
this file rather than a judgment about prose. Identifiers as written in code,
part numbers and register names are exempt by pattern.

## The gate, in a fresh clone

`--staged` runs from `.git/hooks/pre-commit`. A hook is per-clone and is not
tracked, so a fresh clone has the checker and no gate until these lines are
added to that hook, above every `exit` in it:

```sh
if [ ! -f "tools/acrocheck.py" ]; then
  echo "pre-commit: checker missing, refusing the commit: tools/acrocheck.py" >&2
  exit 1
fi
python tools/acrocheck.py --staged || exit 1
```

## Abbreviations

| Term | Meaning |
|---|---|
| `ADC` | analog-to-digital converter |
| `AHB` | Advanced High-performance Bus, the STM32's main on-chip bus; `APB1` to `APB3` are its slower peripheral buses |
| `AI` | artificial intelligence |
| `API` | application programming interface |
| `CAN` | Controller Area Network, a vehicle and industrial bus; `gs_usb` carries it over USB |
| `CANH` | CAN high, one wire of the CAN bus pair |
| `CANL` | CAN low, the other wire of the CAN bus pair |
| `CCITT-FALSE` | the CRC-16 variant with polynomial 0x1021 and initial value 0xFFFF, named after the standards body that defined the polynomial |
| `CDC` | communications device class, a USB device class |
| `CDC-ACM` | USB communications device class, abstract control model: a device that presents as a serial port |
| `CI` | continuous integration |
| `CMSIS` | Common Microcontroller Software Interface Standard, Arm's headers for Cortex-M cores; Zephyr pins a copy |
| `CPU` | central processing unit |
| `CRC` | cyclic redundancy check |
| `CRC-CCITT` | the CRC with polynomial 0x1021; `binascii.crc_hqx` computes it from a given initial value |
| `CRLF` | carriage return then line feed, the Windows line ending |
| `DAC` | digital-to-analog converter |
| `DCVS` | dynamic clock and voltage scaling, how Qualcomm's Hexagon processors set their clocks |
| `DFU` | device firmware upgrade, the USB class ST's built-in bootloader presents |
| `DMA` | direct memory access: a controller that moves data between a peripheral and memory without the processor |
| `DSP` | digital signal processor |
| `DWT` | Data Watchpoint and Trace, the Arm debug unit whose sample register gives a running core's program counter |
| `ECDSA` | Elliptic Curve Digital Signature Algorithm |
| `EEPROM` | electrically erasable programmable read-only memory; in Zephyr's I2C target of that name, a register file another chip reads and writes |
| `ELF` | executable and linkable format, the object file format the sketch is built as |
| `FD` | flexible data rate, as in CAN FD |
| `FFT` | fast Fourier transform |
| `FIFO` | first in, first out: a buffer read in the order it was written, such as a USB controller's packet buffers |
| `FIR` | finite impulse response, a filter type |
| `GB` | gigabyte, a billion bytes |
| `GCC` | the GNU Compiler Collection |
| `GFLOP` | a billion floating-point operations; `GFLOP/s`, a billion a second |
| `GGUF` | the model file format llama.cpp reads, holding the weights and the settings that go with them |
| `GHC` | Glasgow Haskell Compiler, which builds QAIC |
| `GPDMA` | general-purpose direct memory access, the STM32H5's DMA controller |
| `GPIO` | general-purpose input/output |
| `GPL` | GNU General Public License |
| `LGPL` | GNU Lesser General Public License, the GNU C Library's license |
| `GPU` | graphics processing unit |
| `HAL` | hardware abstraction layer |
| `HCLK` | the STM32's AHB clock, as ST's headers name it; 240 MHz on this board |
| `HMX` | Hexagon matrix extensions, the matrix unit in Qualcomm's Hexagon processor |
| `HSE` | high-speed external oscillator, an STM32 clock source |
| `HTML` | Hypertext Markup Language |
| `HTP` | Hexagon Tensor Processor, QNN's name for the backend that runs on the NPU |
| `HTTP` | Hypertext Transfer Protocol |
| `HVX` | Hexagon vector extensions |
| `I2C` | Inter-Integrated Circuit, a two-wire bus |
| `IEEE` | Institute of Electrical and Electronics Engineers; IEEE 754 is its floating-point standard |
| `ID` | identifier |
| `IDL` | interface definition language: the description of a remote interface that a compiler turns into stubs and skels |
| `LED` | light-emitting diode |
| `LF` | line feed, the Unix line ending; CRLF is carriage return then line feed |
| `LL` | low layer: ST's thin register-level helper functions, beside its HAL |
| `LTO` | link-time optimization: the compiler optimizing across all files at link time |
| `MB` | megabyte, 10^6 bytes; `MiB` and `KiB` are the powers of two |
| `MCU` | microcontroller unit; here, the STM32 on each board |
| `MISO` | master in, slave out: the SPI line carrying data to the master |
| `MIT` | the MIT License, named after the Massachusetts Institute of Technology |
| `MOSI` | master out, slave in: the SPI line carrying data from the master |
| `MPU` | memory protection unit, the Arm core's per-region access control |
| `NAK` | not acknowledged, a USB handshake that tells the host to try again later |
| `NPU` | neural processing unit |
| `NXP` | NXP Semiconductors, a chip maker; the letters are its name |
| `ONNX` | Open Neural Network Exchange, a model format |
| `OTG` | on-the-go, the USB controller type that can act as device or host |
| `PLL` | phase-locked loop, the clock multiplier |
| `PMU` | performance monitoring unit, a processor core's event counters |
| `PC` | personal computer |
| `PCD` | peripheral control driver, ST's name for its USB device driver in the HAL |
| `PDF` | Portable Document Format |
| `PEP` | Python Enhancement Proposal, the numbered specifications of Python and its packaging |
| `PHY` | physical layer transceiver |
| `PWM` | pulse-width modulation |
| `QAIRT` | Qualcomm AI Runtime, the software development kit that ships QNN |
| `QEMU` | the Quick Emulator, a machine emulator |
| `QNN` | Qualcomm AI Engine Direct, Qualcomm's neural network runtime |
| `RCC` | reset and clock control, the STM32's clock-enable registers |
| `RDP` | Remote Desktop Protocol |
| `RDY` | ready, as a signal name |
| `RPC` | remote procedure call |
| `RMS` | root mean square |
| `RPM` | revolutions per minute |
| `RTOS` | real-time operating system |
| `RX` | receive |
| `SCL` | serial clock, the I2C clock line |
| `SDA` | serial data, the I2C data line |
| `SDK` | software development kit |
| `CTS` | clear to send, a UART flow-control line |
| `RTS` | request to send, a UART flow-control line |
| `SPDX` | Software Package Data Exchange: the standard license identifiers, such as `MIT` |
| `SPI` | Serial Peripheral Interface |
| `SRAM` | static random-access memory |
| `ST` | STMicroelectronics, the maker of the STM32 |
| `STM` | STMicroelectronics, as its own USB devices name it |
| `SWD` | Serial Wire Debug, the two-wire Arm debug port |
| `TCM` | tightly-coupled memory |
| `TCP` | Transmission Control Protocol |
| `TLS` | Transport Layer Security |
| `TX` | transmit |
| `UART` | universal asynchronous receiver-transmitter |
| `UNO` | the Arduino UNO board family name; not an abbreviation |
| `URB` | USB request block, one transfer queued with the Linux kernel's USB core |
| `USB` | Universal Serial Bus |
| `UTC` | Coordinated Universal Time |
| `USB-C` | the USB Type-C connector |
| `VREF` | voltage reference: the STM32 converters' reference input; `VREF+` is its positive pin |
| `VTCM` | tightly-coupled vector memory: the Hexagon DSP's on-chip memory that HVX and HMX read and write directly |
| `WFI` | wait for interrupt: the Arm instruction, and the shallowest CPU idle state named after it |
| `WSL` | Windows Subsystem for Linux |

## Names, not expanded

Project names that began as abbreviations and are now used only as names.
`--first-use` skips this section, because expanding one would misname the
project.

| Term | Meaning |
|---|---|
| `GNOME` | the desktop Ubuntu ships; the name is no longer an abbreviation |
| `GNU` | the free software project behind GCC, the GNU C Library and the GPL; its expansion, "GNU's Not Unix", contains the name, so it is used as a name |
| `LLVM` | the compiler infrastructure project; the name is no longer an abbreviation |
| `QAIC` | Qualcomm's interface definition language (IDL) compiler, `qualcomm/QAIC`; its own expansion, "Qaic's Another IDL Compiler", contains the name, so it is used as a name |

## Not abbreviations

Capitalized words the checker sees as candidates. Listed here because the
checker is kept identical across repositories, and this glossary is where a
repository adds its own exceptions.

| Term | Why it is capitalized |
|---|---|
| `TOP` | the name of sheet 1 of the Ventuno Q schematic |
| `NAME` | a placeholder for a name, as in `<!--#echo var="NAME" -->` |
| `GET`, `HEAD` | HTTP request methods, written as the protocol spells them |
| `NULL` | the C null pointer, as the language spells it |
| `ACTION` | from the MIT License text in `vendor/whoami-spec/LICENSE.md`, which is written in capitals and is quoted unmodified |
| `AN` | MIT License text, as above |
| `ARISING` | MIT License text, as above |
| `AUTHORS` | MIT License text, as above |
| `CLAIM` | MIT License text, as above |
| `DAMAGES` | MIT License text, as above |
| `EVENT` | MIT License text, as above |
| `EXPRESS` | MIT License text, as above |
| `FITNESS` | MIT License text, as above |
| `HOLDERS` | MIT License text, as above |
| `IMPLIED` | MIT License text, as above |
| `JSON` | JavaScript object notation: a plain-text format for structured data |
| `KIND` | MIT License text, as above |
| `LIABLE` | MIT License text, as above |
| `LIMITED` | MIT License text, as above |
| `OUT` | MIT License text, as above; also part of `bulk IN and OUT` |
| `PURPOSE` | MIT License text, as above |
| `SHALL` | MIT License text, as above |
| `TORT` | MIT License text, as above |
| `USE` | MIT License text, as above |
| `WHETHER` | MIT License text, as above |

# Provenance

Where every piece of this repository, and every fact it relies on, came
from, with the license it came under. A fact used anywhere in this tree and
missing from here is a defect.

## Code copied in

### From `NoahChristian/portenta-x8-m7`, MIT, commit `6028a42`

Copied 2026-12-10, MIT header kept, then adapted. Adaptations are listed so
a reader can diff against the source and see nothing else changed.

| Here | Source path | Adaptation |
|---|---|---|
| `shared/linkframe.{c,h}`, `shared/linkframe_selftest.c` | same | The Zephyr tightly-coupled memory section tags moved out of `linkframe.c` into the new `shared/linkframe_port.h`, empty by default, because neither microcontroller (MCU) here has that memory |
| `shared/linkverb.{c,h}`, `shared/linkverb_selftest.c` | same | none |
| `shared/linkstatus.{c,h}`, `shared/linkstatus_selftest.c` | same | none |
| `shared/acq.{c,h}`, `shared/acq_synth.c`, `shared/acq_selftest.c` | same | none |
| `shared/whoami_app.{c,h}`, `shared/whoami_app_selftest.c` | same | Per-chip appid tokens removed until registered; default project name; the `link` field defaults to `unreported`; selftest identity strings |
| `docs/notes/shared/*.md` | same | A notice that dated measurements in them belong to the source board; board-specific passages rewritten |
| `tools/selftests.py` | same | The extra-command list; the gaps printed at the end of every run |
| `tools/buildpins.py`, `tools/acrocheck.py`, `tools/aphorismcheck.py`, `tools/commentcheck.py` | same | `commentcheck.py`: the directories it checks |
| `tools/linkframe.py`, `tools/test_linkframe.py`, `tools/acq.py`, `tools/test_acq.py` | same | none |
| `tools/linkgaps.py` | same | The mechanism kept; the list of gaps written for this project; a board field |

Not copied, by design: the source's SPI exchange layer and its kernel
driver, which are specific to that board's link. They are reference only.

### From `NoahChristian/whoami-spec`, MIT, commit `240a6d6`, schema revision 1.0005

Vendored unmodified under `vendor/whoami-spec/`, with the upstream layout
kept so the specification's own test runners work unchanged:

- `ref/c/whoami_core.{c,h}`, `ref/c/whoami_parse.{c,h}`
- `ref/python/whoami.py`
- `tests/run_c.c`, `tests/run_c_emit.c`, `tests/run_python.py`,
  `tests/corpus/`
- `LICENSE.md`

`vendor/whoami-spec/VENDORED` records the full commit and the SHA-256 of
every file, and `tools/whoami_vendor_check.py` fails continuous integration
(CI) when any of them drifts, goes missing, or a file appears that it does
not list. On 2026-12-10 it was also run with `--upstream` against a checkout
at that commit, and all 46 files matched.

### Written fresh for this repository

`mcu/` (the own image and its page templates), `boards/cov/ventunoq_mcu/`
(its board definition), `tools/mcuwhoami.py`, `shared/linkpage.*`,
`tools/pageproxy.py`,
`mcu/src/usb_link.*` (the bulk link class), `shared/linkstream.*`,
`tools/usblink.py`, `tools/canloop.py`, `board/udev/60-cov-mcu.rules`,
`mcu/src/handshake.*`, `tools/handshake.py`, `mcu/src/acq_run.*`,
`tools/acqstream.py`, `bench/hvx/`, `bench/gpu/`, `bench/power.h`,
`tools/enginebench.py`,
`bench/bridge_echo/` (the sketch and `sketchflash.cfg`),
`tools/mcuimg.py`, `tools/mcuflash.py`, `keys/mcu-sketch-p256.pub.pem`
(this project's own key, made with `mcuimg.py keygen`),
`board/systemd/cov-mcu-resync.service`, `board/logind/60-cov-ignore-sleep-key.conf`,
`shared/linkframe_port.h`, `tests/host/main.c`, `tools/test_shared_c.py`,
`tools/ledgercheck.py`, `tools/whoami_vendor_check.py` (replacing the
source's version, which compared against a neighboring checkout), and every
document at the top level and in `docs/` except `docs/notes/shared/`.

## Facts read from published sources

Each row is one fact, where it was read, under what license, and when.
Arduino's schematics are published documents; the facts taken from them
are net names and connections, not reproduced drawings.

### Ventuno Q (ABX00181), schematic V1.0 dated 07/09/2026

Published at
<https://docs.arduino.cc/resources/schematics/ABX00181-schematics.pdf>.
Sheet 1 (TOP) and sheet 11 (MICROCONTROLLER).

Read from the PDF on 2026-12-10, net by net; page numbers are the PDF's.

| Link | QCS8275 net | STM32H5F5 pin | Path |
|---|---|---|---|
| Universal Serial Bus (USB) 2.0 high speed | `USB1_HS_DP/DM` (`MD_USB1_2.0`) | `USB_HS` (`USB1_HS_D_P/N`) to `OTG_HS_DP` / `OTG_HS_DM` | direct, through 0 ohm R383 / R382 |
| Serial Wire Debug (SWD) data | `MD_GPIO_70` | `PA13` | 1.8 V to 3.3 V translator (TXS0104E) |
| SWD clock | `MD_GPIO_71` | `PA14` | same translator |
| Reset | `MD_GPIO_78` | `NRST` | same translator |
| Boot select | `MD_GPIO_47` | `BOOT0` | same translator |
| General-purpose input/output (GPIO), six lines | `MD_GPIO_69, 92, 42, 63, 95, 96` | `PG9, PG10, PG11, PG12, PG13, PG14`, in that order | direct, 0 ohm, 1.8 V bank (`VDDIO2`) |
| Inter-Integrated Circuit (I2C) | `MD_CCI_I2C3` | `I2C1_1V8`: SDA `PB9`, SCL `PB8` | camera-control bus |

The `NRST` and `BOOT0` nets are also tied to the 3.3 V header nets
`NRST_3V3` and `BOOT_3V3`.

No universal asynchronous receiver-transmitter (UART) and no dedicated
Serial Peripheral Interface (SPI) between the two chips: the MCU's UARTs,
`SPI2` and `SPI3` go only to the headers. Three MCU control lines do reach
the SoC side:

| MCU pin | Net | Goes to |
|---|---|---|
| `PK10` | `uC_PK10_3V3` to `FORCE_BOOT_3V3` | through Q4 to the SoC's `MD_FORCE_USB_BOOT_1V8` and `RTSS_FORCE_USB_BOOT_1V8` |
| `PK11` | `uC_PK11_3V3` | the Q7A gate that pulls `POWER_DISABLE_7-24V`, the board's cold-reboot line |
| `PK13` | `uC_PK13_3V3` | the vertical pushbutton; the resistor to `MD_GPIO_103` is not populated |

The MCU has a `VDD11USB` supply pin, consistent with an embedded high-speed physical layer
(PHY). It enumerates at high speed, 480 Mbit/s (`docs/MEASURED.md`,
2026-12-18, Bridge link survey).

### UNO Q (ABX00162), schematic dated 30/09/2025

Kept for reference: the UNO Q has been outside this project since
2026-12-18 ([`PLAN.md`](PLAN.md)), and what follows is not maintained.

Published at
<https://docs.arduino.cc/resources/schematics/ABX00162-schematics.pdf>.
Read from the PDF on 2026-12-10. **The PDF holds two schematic sets:** pages
1 to 24 dated 30/09/2025, and pages 25 to 48 dated 01/10/2025. They agree on
every row below except the forced USB boot line. The QRB2210 GPIO sheet is
PDF page 9 (33 in the second set), the MCU sheet page 19 (43). MCU port G
runs at 1.8 V on `VDDIO2`.

| Link | QRB2210 | STM32U585 | Path |
|---|---|---|---|
| SPI3 clock | `GPIO_16` | `PG9` | direct, 0 ohm |
| SPI3 MISO | `GPIO_14` | `PG10` | direct |
| SPI3 MOSI | `GPIO_15` | `PB5` (3.3 V) | TXS0101 level shifter |
| SPI3 chip select | `GPIO_17` | `PG12` | direct |
| SPI3 ready | `GPIO_70` | `PG13` | direct |
| Low-power UART 1 (LPUART1), SoC TX to MCU RX | `GPIO_71` | `PG8` | direct |
| LPUART1, MCU TX to SoC RX | `GPIO_80` | `PG7` | direct |
| LPUART1, SoC RTS to MCU CTS | `GPIO_7` | `PG5` | direct |
| LPUART1, SoC CTS from MCU RTS | `GPIO_6` | `PG6` | direct |
| SWD data / clock | `GPIO_25` / `GPIO_26` | `PA13` / `PA14` | TXS0104E level shifter |
| Boot select / reset | `GPIO_37` / `GPIO_38` | `BOOT0` / `NRST` | same TXS0104E |
| Forced USB boot (`FORCED_USB_BOOT_N`) | `GPIO_95` | `PG15` in the 30/09/2025 set; `PG15` not connected in the 01/10/2025 set | direct |

RTS and CTS are request-to-send and clear-to-send. Each line pair crosses,
as a UART should. The plan this repository started from listed TX/RX as
`PG7` / `PG8`, reversed; the table above is the schematic's. Which of the
two sets matches a given board, and so whether `PG15` is wired, is settled
on the board in Phase 1.

MISO and MOSI are master-in slave-out and master-out slave-in. No USB
between the chips on the UNO Q: the SoC's USB goes to the USB-C connector,
and the MCU's `PA11` / `PA12` go to the headers.

Cross-check: upstream Zephyr's `arduino_uno_q-common.dtsi` (below) assigns
the MCU's LPUART1 TX to `PG7`, RX to `PG8`, request-to-send to `PG6` and
clear-to-send to `PG5`, which agrees with the schematic on all four.

### Upstream Zephyr v4.5.0 (`41d10b5`), Apache-2.0, read 2026-12-10

| Fact | File |
|---|---|
| The STM32H5F5 is supported: `stm32h5f5.dtsi` includes `stm32h5e5.dtsi` | `dts/arm/st/h5/` |
| `stm32h5e5.dtsi` gives the H5E5/H5F5 an OTG_HS controller (`st,stm32-otghs`) with an embedded high-speed PHY (`st,stm32-usbphyc`), clocked from HSE | `dts/arm/st/h5/stm32h5e5.dtsi` |
| An `arduino_uno_q` board exists upstream | `boards/arduino/uno_q/` |
| It assigns LPUART1 to `PG7`/`PG8` with flow control on `PG6`/`PG5`, and SPI3 to `PG9`, `PG10`, `PB5`, `PG12` | `boards/arduino/uno_q/arduino_uno_q-common.dtsi` |
| The STM32 SPI driver supports slave mode (`LL_SPI_MODE_SLAVE`) | `drivers/spi/spi_stm32.c` |
| No Ventuno Q board exists upstream | `boards/arduino/` |

### `arduino/ArduinoCore-zephyr`, Apache-2.0, commit `a4381d2` (2026-12-09), read 2026-12-10

From `variants/arduino_ventuno_q_stm32h5f5xx/`. Read for facts only; nothing
copied.

| Fact | File |
|---|---|
| Bridge runs over USB CDC-ACM: `arduino,router-serial = <&board_cdc_acm_uart>` | `.overlay` |
| The USB stack is Zephyr's `device_next`, vendor ID `0x1209`, product ID `0xca01` | `.conf` |
| A `gs_usb` Controller Area Network (CAN) interface, up to 3 channels, with CAN FD, shares the device | `.overlay`, `.conf` |
| `PG13` is labeled "Internal SPI RDY, connected to GPIO_MD_95", as one of the board's control lines | `.overlay` |
| `PG9` is listed among the power-button lines, commented "Should follow vertical button" | `.overlay` |
| `spi3` is enabled with deferred init and GPIO-controlled chip select; the overlay assigns it no pins | `.overlay` |
| `PK10` reads 0 in USB flashing mode | `.overlay` |
| The MCU is flashed with OpenOCD, `connect_assert_srst`, writing two images (the second at `0x8100000`) | `flash_sketch.cfg` |

The `PG9` power-button entry bore on Phase 7, where `PG9` to `PG14` might
have formed an SPI. That phase found they cannot
([`MEASURED.md`](MEASURED.md), Phase 7), so the entry stays a record only.

### The board's own Arduino core and Bridge libraries, read 2026-12-18

The copies installed on the Ventuno Q: the core `arduino:zephyr`
`0.56.3-0.head.monza-1.0.1.62+fcf3e1ab` (Apache-2.0), `Arduino_RPClite`
0.3.0 and `Arduino_RouterBridge` 0.4.3 (MPL-2.0) and `MsgPack` 0.4.2 (MIT).
Read for facts only; nothing copied. `bench/bridge_echo/sketchflash.cfg`
was written from the first three facts.

| Fact | File |
|---|---|
| The sketch upload resets with `srst_only srst_nogate srst_push_pull connect_assert_srst`, then halts | `variants/arduino_ventuno_q_stm32h5f5xx/flash_sketch.cfg` |
| It writes the sketch at `0x8100000`, and writes the bootloader whenever the bootloader verify fails | same |
| After the final reset it writes `0xCAFFEEEE` to `0x40036400` | same |
| The upload image is the build's `.elf-zsk.bin` | `boards.txt`, `platform.txt` |
| The Bridge's request buffer is 256 bytes, a quarter of the 1024-byte decoder buffer | `Arduino_RPClite/src/request.h`, `Arduino_RPClite.h` |
| At start the Bridge sends that size to the router as `$/setMaxMsgSize` | `Arduino_RouterBridge/src/bridge.h` |
| Provided methods run in the library's own update thread, which also reads replies to the MCU's own calls | `Arduino_RouterBridge/src/bridge.h`, `README.md` |
| An unsigned integer parameter accepts every MessagePack unsigned form no wider than itself, fixint included | `MsgPack/MsgPack/Unpacker.h` |

The last fact disagrees with what the board did, recorded in
[`docs/notes/bench/bridge.md`](notes/bench/bridge.md): what ran refused
fixint arguments.

### Board definition facts, read 2026-12-18

The values in `boards/cov/ventunoq_mcu/` and where each came from. Read
for facts only; the board definition and `mcu/` were written fresh.

| Fact | Source |
|---|---|
| The crystal is 48 MHz, not bypassed (`hse-bypass` 0) | the board's own Arduino core (above), `llext-edk/.../devicetree_generated.h` for `arduino_ventuno_q_stm32h5f5xx` |
| The main phase-locked loop (PLL) is M 4, N 40, P 2, Q 2, R 2 from the crystal; the system clock is 240 MHz; Advanced High-performance Bus (AHB) 1, APB1 2, APB2 1, APB3 2 | same |
| The flash is 4 MiB at 0x08000000; the static random-access memory (SRAM) Arduino's image runs in is 256 KiB at 0x20000000 | same |
| The high-speed on-the-go (OTG) port (`otghs@42040000`) is enabled, with its PHY `otghs_phy` | same |
| Arduino's image selects the port clock with `OTGHS_SEL(0)` and leaves the PHY reference at its reset value | same, decoded against `include/zephyr/dt-bindings/clock/stm32h5_clock.h` and `stm32_common_clocks.h` in Zephyr v4.5.0 |
| The part's own device tree file sets the PHY clocks for a 24 MHz crystal | Zephyr v4.5.0, `dts/arm/st/h5/stm32h5e5.dtsi` |
| ST's STM32H5F5J-DK, also a 48 MHz crystal, selects `OTGHS_SEL(2)` and `OTGPHYREFCK_SEL(10)`: the crystal divided by 2, a 24 MHz reference | Zephyr v4.5.0, `boards/st/stm32h5f5j_dk/stm32h5f5j_dk-common.dtsi` |
| `0x40036400`, where Arduino's upload writes `0xCAFFEEEE`, is the backup SRAM | Zephyr v4.5.0, `dts/arm/st/h5/stm32h5.dtsi` |
| A NULL destination makes `ring_buf_get()` discard only with `CONFIG_RING_BUFFER` | Zephyr v4.5.0, `include/zephyr/sys/ring_buffer.h` |
| The CDC-ACM class sends a zero-length packet first and waits `CONFIG_USBD_CDC_ACM_TX_DELAY_MS` (100) before data, so a Linux tty can turn echo off | Zephyr v4.5.0, `subsys/usb/device_next/class/usbd_cdc_acm.c` |

### USB and CAN facts for Phase 4, read 2026-12-18

Read for facts only; `mcu/src/usb_link.c`, the CAN glue in `mcu/src/main.c`
and the udev rule were written fresh. CANnectivity is built from its own
source as a west module, not copied.

| Fact | Source |
|---|---|
| A `device_next` class is a `struct usbd_class_api` with `request`, `get_desc`, `enable`, `disable` and `init`, defined by `USBD_DEFINE_CLASS`, with separate full- and high-speed descriptor lists | Zephyr v4.5.0, `subsys/usb/device_next/class/loopback.c` |
| `udc_ep_buf_set_zlp()` asks the controller to end a transfer with a zero-length packet | Zephyr v4.5.0, `include/zephyr/drivers/usb/udc.h` |
| `handle_msg_data_in()` marks an IN endpoint not busy before removing the finished buffer, and `udc_stm32_ep_enqueue()` starts a new buffer whenever the endpoint is not busy | Zephyr v4.5.0, `drivers/usb/udc/udc_stm32.c` |
| `gs_usb_register(dev, channels, n, ops, user_data)` registers the CAN channels; `ops.event` may be NULL; a request for a channel uses that channel's device | CANnectivity v1.5.0 (`fe5e830`), Apache-2.0, `subsys/usb/device_next/class/gs_usb.c`, `include/cannectivity/usb/class/gs_usb.h` |
| CANnectivity's own application registers `gs_usb` before any other class | same, `app/src/usb.c` |
| v1.5.0 targets Zephyr's v4.5 branch | same, `west.yml` |
| Linux's `gs_usb` driver knows CANnectivity's identity from 6.15; before that a udev rule adds it with `new_id` | same, `99-cannectivity.rules` at its top level, and the copy Arduino installed on the board at `/etc/udev/rules.d/` |
| `fdcan1` is on `PD0`/`PD1` with transceiver `can_phy0` (`nxp,tja1051`, `can-transceiver-gpio`, enable `PI11` active low, 5 Mbit/s); `fdcan2` on `PD9`/`PA10`; `fdcan3` on `PF7`/`PF6`; the CAN kernel clock is the crystal | the board's own Arduino core, `llext-edk/.../devicetree_generated.h` for `arduino_ventuno_q_stm32h5f5xx` |
| Arduino's build enables three `gs_usb` channels and CAN FD | same, the variant's `.conf` |
| The MCU is STM32H5F5LJH7Q, so its pin file is `stm32h5f5ljhxq-pinctrl.dtsi`; the CAN transceiver is an ATA6563 (U7) with split termination of two 60.4 ohm resistors; terminal J8, `TERMINAL_CAN_PHY`, carries CANH and CANL | schematic V1.0: the MCU (PDF page 12), sheet 48 "CAN PHY" (PDF page 64), the power sheet (PDF page 50) |
| `binascii.crc_hqx(data, crc)` is CRC-CCITT with polynomial 0x1021 and the initial value given, no reflection, so with 0xFFFF it is CRC-16/CCITT-FALSE: check value 0x29B1 over `123456789` | the Python documentation for `binascii`, and computed |

The interface-0 behavior of Linux 6.8's `gs_usb` driver was found by
experiment on the board ([`MEASURED.md`](MEASURED.md)); the driver's
source is GPL and was not read.

### Linux user-space interfaces, read 2026-12-18

`tools/handshake.py` and `tools/usblink.py` call two kernel interfaces with
`ioctl`. The kernel's own headers are GPL and were not read; the numbers and
layouts come from these, and each tool's selftest checks the numbers.

| Fact | Source |
|---|---|
| `GPIO_V2_GET_LINE_IOCTL` 3260068871, `GPIO_V2_LINE_GET_VALUES_IOCTL` 3222320142, `GPIO_V2_LINE_SET_VALUES_IOCTL` 3222320143, `USBDEVFS_BULK` 3222820098, `USBDEVFS_CLAIMINTERFACE` 2147767567, `USBDEVFS_RELEASEINTERFACE` 2147767568, all for aarch64 | `sunfishcode/linux-raw-sys` 0.12.1, commit `3b15c17`, Apache-2.0 WITH LLVM-exception OR Apache-2.0 OR MIT, `src/aarch64/ioctl.rs` |
| The line request: 64 offsets (u32), a 32-byte consumer name, the line configuration (flags u64, attribute count u32, 5 u32 of padding, 10 attributes of 24 bytes: id u32, padding u32, value u64, mask u64), line count u32, event buffer size u32, 5 u32 of padding, then the returned descriptor; flag bits in the order used, active low, input, output, rising edge, falling edge, open drain, open source, pull-up, pull-down, bias disabled, realtime clock; attribute id 2 is output values; an edge event is timestamp u64, id u32 (1 rising, 2 falling), offset u32, sequence u32, line sequence u32, 6 u32 of padding; the get and set values argument is bits u64 then mask u64 | `warthog618/go-gpiocdev`, commit `97ceabb`, MIT, `uapi/uapi.go` and `uapi/ioctl.go` |

**Open:** the field order of the usbfs bulk-transfer argument in
`tools/usblink.py` (endpoint, length, timeout as u32, then the data
pointer) has no permissive source recorded. Its size, 24 bytes, is the size
field of the `USBDEVFS_BULK` number above, and the tool works on the board;
the order itself was written in Phase 4 and its source was not logged.
`linux-raw-sys` gives numbers only, and `kevinmehall/nusb` (MIT or
Apache-2.0), read for this, submits transfers through a different call.

### Handshake line facts, read 2026-12-18

| Fact | Source |
|---|---|
| `PG9_1V8` to `PG14_1V8` each pass through a 0 ohm resistor, R365, R366, R408, R409, R410 and R411 | schematic V1.0, PDF page 11 |
| `PG13` is "Internal SPI RDY, connected to GPIO_MD_95"; `PG9` "Should follow vertical button" | the board's own Arduino core, the variant overlay for `arduino_ventuno_q_stm32h5f5xx`, `control-gpios` and `power-button-gpios` |
| Zephyr turns on the H5's separate supply for port G when `gpiog` is enabled | Zephyr v4.5.0, `soc/st/stm32/common/gpioport_mgr.c`, `stm32_gpioport_init` |
| Port G, `GPIOG`, is at 0x42021800, clocked by bit 6 of the reset and clock control (RCC) register at offset 0x08C from 0x44020C00 | Zephyr v4.5.0, `dts/arm/st/h5/stm32h562.dtsi`, `include/zephyr/dt-bindings/clock/stm32h5_clock.h` |

Which pin reaches which GPIO, and which GPIOs interrupt Linux, were
measured ([`MEASURED.md`](MEASURED.md), Phase 5).

### Pin functions for Phase 7, read 2026-12-18

| Fact | Source |
|---|---|
| On the board's package, `PG9` carries SPI1 MISO, `PG10` SPI1 chip select, `PG11` SPI1 clock, `PG12` SPI6 MISO, `PG13` SPI6 clock and `PG14` SPI6 MOSI, with no other SPI function on the six | `zephyrproject-rtos/hal_stm32`, commit `c955019`, `dts/st/h5/stm32h5f5ljhxq-pinctrl.dtsi` (generated by ST's `genpinctrl.py`; Apache-2.0), the file `boards/cov/ventunoq_mcu/ventunoq_mcu.dts` includes |
| Which QCS8275 functions each of GPIO 42, 63, 69, 92, 95 and 96 can take | read from the running board's pin controller, `/sys/kernel/debug/pinctrl/f100000.pinctrl/pinmux-functions`: a measurement, recorded in [`MEASURED.md`](MEASURED.md), Phase 7. The kernel source that builds that table was not read |
| GPIO 41 and 91 appear only on the module's pages; GPIO 89 and 90 also reach the 40-pin header through a level translator; none appears on the MCU's page | schematic V1.0, PDF pages 1, 2, 3, 11 and 27, as text |

### Acquisition facts, read 2026-12-18

`mcu/src/acq_run.c` sets up the timer, converter and DAC with ST's
low-layer (LL) helpers, which it calls rather than copies, and the
transfers through Zephyr's driver.

| Fact | Source |
|---|---|
| The LL helper names and constants used: GPDMA1 request 0 is ADC1; TIM6's trigger output as the ADC's and the DAC's external trigger; the DAC's triangle generation and its 1023-step amplitude; 12.5-cycle sampling; the synchronous ADC clock at a quarter of the bus clock; the LL clock-enable bits for the ADC, DAC1 and TIM6 | `zephyrproject-rtos/hal_stm32`, commit `c955019`, `stm32cube/stm32h5xx` (its `README`: BSD-3-Clause), `drivers/include/stm32h5xx_ll_dma.h`, `_ll_adc.h`, `_ll_dac.h`, `_ll_tim.h`, `_ll_bus.h` |
| Register addresses and bits read over SWD while diagnosing: ADC1 at 0x42028000, its common block at 0x42028300, DAC1 at 0x42028400, TIM6 at 0x40001000, GPDMA1 channel 7 at 0x400203D0 with its registers' offsets; the bits `ADRDY`, `OVR`, `ADEN`, `ADSTART`, `ADVREGEN`, `IDLEF`, `TCF`, `HTF` | the same module, `stm32cube/stm32h5xx/soc/stm32h5f5xx.h` |
| The GPDMA driver counts burst length in bytes and refuses one that is not a whole number of data items; it builds its circular linked list, and enables the half-transfer interrupt, only when the block's `source_reload_en` is set; a half transfer is reported as `DMA_STATUS_BLOCK` and a full one as `DMA_STATUS_COMPLETE`; `dma_get_status` gives the bytes left in the block | Zephyr v4.5.0, Apache-2.0, `drivers/dma/dma_stm32u5.c` |
| ADC1 channel 18 and DAC1 channel 1 are both on `PA4`, the header's A0; `PI8` drives an analog switch named "for VREF" | the board's own Arduino core, the variant overlay for `arduino_ventuno_q_stm32h5f5xx` |
| The analog switch on `PI8` is an SGM3157 with one input and two outputs | schematic V1.0, PDF page 20 |

What the switch connects was not traced, and `acq_run.c` does not touch
`PI8`. That A0 reads back the DAC's code was measured
([`MEASURED.md`](MEASURED.md), Phase 6).

### Compute engine facts for Phase 8, read 2026-12-18

| Fact | Source |
|---|---|
| The HVX vector types `HVX_Vector` and `HVX_UVector`, and the intrinsics `bench/hvx/covhvx_skel.c` calls: `Q6_Vsf_vmpy_VsfVsf`, `Q6_Vsf_vadd_VsfVsf`, `Q6_Vsf_vsub_VsfVsf`, `Q6_Vsf_equals_Vw`, `Q6_Vw_vasl_VwR`, `Q6_Vw_vasr_VwR`, `Q6_V_vsplat_R`; they are included, not copied | clang 21's own `hexagon_types.h` and `hvx_hexagon_protos.h` (Apache-2.0 with LLVM exception) |
| Upstream clang 21 has no Hexagon matrix extensions (HMX) target feature: `+hmx` is refused, and no header names HMX | measured with `llc -march=hexagon -mattr=help` and a compile, 2026-12-18 |
| llama.cpp's Hexagon backend uses HMX and builds its DSP code only with Qualcomm's Hexagon SDK and its `hexagon-clang` with `-mhmx` | `ggml-org/llama.cpp`, MIT, `ggml/src/ggml-hexagon/CMakeLists.txt`, `htp/CMakeLists.txt` and `htp/cmake-toolchain.cmake`, read 2026-12-18 |
| The OpenCL calls and constants `bench/gpu/covcl_bench.c` uses; the headers are used at build time and are not in this repository | Khronos `OpenCL-Headers`, Apache-2.0, as Ubuntu 22.04's `opencl-c-headers` 3.0~2022.01.04-1 |
| OpenCL C requires single-precision add, subtract and multiply to be correctly rounded, and `FP_CONTRACT OFF` forbids fusing them | the Khronos OpenCL C specification |
| The Linux input device interface `tools/handshake.py` uses: an event is a time value of two longs, then a 16-bit type, a 16-bit code and a 32-bit value; `EV_KEY` is 1, `KEY_SLEEP` 142; `EVIOCGKEY` is a read ioctl of type `'E'`, number `0x18`, over a bitmap of `KEY_MAX` (`0x2ff`) bytes | `holoplot/go-evdev`, MIT, `types.go`, `codes.go` and `ioctl.go` on `master`, read 2026-12-18 |
| The board's input power is `power1_input` of the hardware monitor named `ina232`, in microwatts, readable without root | measured on the board, 2026-12-18 |

### Matrix extension facts, read 2026-12-19

| Fact | Source |
|---|---|
| LLVM's main branch added the HMX instructions, intrinsics, builtins and `hmx_hexagon_protos.h` in commits `96b0a96f1a` (2026-11-19) and `72a04b85b2` (2026-12-15); release `llvmorg-23.1.8` has neither that header nor the HMX assembler tests; clang enables HMX with `-mhmx`, which defines `__HMX__` and `__HMX_ARCH__` | `llvm/llvm-project`, Apache-2.0 with LLVM exception, its commit history and `clang/lib/Basic/Targets/Hexagon.cpp`, `clang/include/clang/Options/Options.td` and `llvm/lib/Target/Hexagon/Hexagon.td` at `f55a4524915` |
| Qualcomm's `toolchain_for_hexagon` follows LLVM releases; its newest is 23.1.6 | its GitHub releases |
| Ubuntu's clang 21.1.8 refuses `bias = mxmem2(...)` as an unrecognized instruction and has no `-mhmx` option | measured 2026-12-19 |
| The HMX instruction forms used in this project's assembler check: `bias = mxmem2(Rs)`, `activation.hf = mxmem(Rs,Rt):deep`, `weight.hf = mxmem(Rs,Rt)` and `mxmem(Rs,Rt):after.hf = acc` | `afsozer/hexagon-qwen4`, MIT, `src/qwen4_hmx.h` at `36a88451d` |
| Qualcomm's open code powers HMX up with an HMX request to `HAP_power_set` after a core clock vote, because an HMX-only vote drops the core clock on v75; it takes the request's layout from the SDK's `HAP_power.h` rather than defining it | `qualcomm/hexagon-mlir`, BSD-3-Clause, `qcom_hexagon_backend/bin/runtime/include/HMXPower.h` |
| Qualcomm's open stand-in `HAP_power.h` for unit tests defines no HMX request | `qualcomm/QcNode`, BSD-3-Clause-Clear, `tests/unit_test/Library/FadasIfaceCore/Mock/HAP_power.h` |
| A port of `afsozer/hexagon-qwen4` to this board reports HMX results, opens its DSP session with `DSPRPC_CONTROL_UNSIGNED_MODULE`, and builds its HMX code with Qualcomm's `hexagon-clang` 19.0.07 and the Hexagon SDK 6.6 headers from the Docker image `ghcr.io/snapdragon-toolchain/arm64-linux:v0.7`; the original project builds its HVX code with upstream clang | `zenodante/hexagon-qwen4-v75`, MIT, `README.md`, `src/qwen4_engine.c` and `scripts/build_ventuno_v75.sh` at `d3d965e4f`; `afsozer/hexagon-qwen4`, MIT, `README.md` at `36a88451d` |

### Server-side include syntax, read 2026-12-18

`shared/linkpage.c` follows Apache httpd 2.4's `mod_include` for the parts
it implements. Read for facts only, from
<https://httpd.apache.org/docs/2.4/mod/mod_include.html>:

| Fact | Section |
|---|---|
| An element is `<!--#element attribute=value ... -->`, and `<!--#` is one token with no whitespace in it | "Available Elements" |
| `echo` prints the variable named by `var` | "The echo Element" |
| An unset variable echoes as `(none)` by default | "SSIUndefinedEcho Directive" |
| A failed directive prints `[an error occurred while processing this directive]` by default | "SSIErrorMsg Directive" |

### Licenses read 2026-12-10

From each repository's own license file, or as GitHub reports it where
marked. These feed [`LEDGER.md`](../LEDGER.md).

| Repository | License |
|---|---|
| `arduino/ArduinoCore-zephyr` | Apache-2.0 |
| `arduino-libraries/Arduino_RouterBridge` | MPL-2.0 |
| `arduino/arduino-router` | GPL-3.0 |
| `arduino/arduino-app-cli` | GPL-3.0 |
| `arduino/app-bricks-py` | MPL-2.0 |
| `quic/fastrpc` | BSD-3-Clause (`LICENSE.txt`; GitHub reports no identifier) |
| `qualcomm/toolchain_for_hexagon` | BSD-3-Clause (as GitHub reports it) |
| `ggml-org/llama.cpp` | MIT |
| `google-ai-edge/LiteRT` | Apache-2.0 |
| `microsoft/onnxruntime` | MIT |
| `zephyrproject-rtos/zephyr` | Apache-2.0 |
| `zephyrproject-rtos/hal_stm32` | BSD-3-Clause, Apache-2.0, MIT and ST SLA0044, per file (`LICENSE`) |
| `openocd-org/openocd` | GPL-2.0-or-later (`COPYING`) |

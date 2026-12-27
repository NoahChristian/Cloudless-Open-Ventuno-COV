<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The Universal Serial Bus (USB) controller's own direct memory access engine

Code: `mcu/src/usb_dma.c`, `mcu/Kconfig` (`COV_USB_DMA`, off unless set),
and `ram-size` on the USB node in `boards/cov/ventunoq_mcu/ventunoq_mcu.dts`.

**On from image 0.6.9, with this repository's patch 0004 to Zephyr v4.5.0's
driver.** Without it, an image with DMA on did not enumerate (see "Tried on
2026-12-20"); "Why it did not enumerate" has the cause, worked out from the
source of Zephyr's driver and of the layer below it. On the board, 0.6.9
enumerated with every interface, Linux's CAN driver bound to it, and the
link streamed 21 megabytes (MB) a second ([`MEASURED.md`](../../MEASURED.md), "2026-12-20,
image 0.6.9").

The high-speed USB controller in the microcontroller unit (MCU) is a
Synopsys on-the-go (OTG) core with a direct memory access (DMA) engine of
its own, separate from the chip's general-purpose direct memory access
(GPDMA) controller. With the engine off, the processor copies every packet
word by word between memory and the controller's first in, first out
(FIFO) buffers: on an interrupt each time a transmit
FIFO has room, and on each packet received. With it on, the controller
reads and writes the transfer buffers in static random-access memory
(SRAM) itself.

## Why it was off

Zephyr's STM32 USB driver (`drivers/usb/udc/udc_stm32.c`) zeroes the
handle of STMicroelectronics' (ST) peripheral control driver (PCD), fills
in the speed, physical layer
transceiver (PHY) and endpoint count, and calls `HAL_PCD_Init()`. It never
sets `Init.dma_enable`, and the driver has no mention of DMA in any Zephyr
release from v4.2.0 to v4.5.0. Arduino's stock image was built with the
same driver (`CONFIG_UDC_STM32=y`) from Zephyr
`v4.2.0-18152-g4e0f133b7dd8`; that commit is not in the workspace here, so
that it too ran with the engine off is inferred from the releases on
either side of it, not read from its source.

## How it is turned on

ST's hardware abstraction layer (HAL), `stm32h5xx_hal_pcd.c`, calls
`HAL_PCD_MspInit()` from `HAL_PCD_Init()` while the handle is still in its
reset state, before `USB_CoreInit()` reads `Init.dma_enable`. The HAL
defines that hook weak, for the application, and Zephyr does not define it.
`mcu/src/usb_dma.c` defines it and sets the flag for the high-speed
controller. The driver zeroes the handle on every controller
initialization, and the hook runs on each of them.

With the flag set, `USB_CoreInit()` (`stm32h5xx_ll_usb.c`) sets the
controller's burst length to four words and its DMA enable bit, and
writes 1006 as the start of the controller's per-endpoint DMA state (see
below). From then on the HAL takes its DMA path everywhere it reads the
flag: it hands the controller each transfer's buffer address, and no longer
fills transmit FIFOs or empties the receive FIFO with the processor. The
Zephyr driver above it is unchanged: it passes whole buffers down and reads
back only how many bytes arrived.

## What DMA mode needs, and where each need is met

- **Buffers on 4-byte boundaries, in whole 4-byte words**, since the
  controller writes words. Zephyr's USB buffer pool aligns buffers and
  rounds their sizes to `CONFIG_DCACHE_LINE_SIZE`, 16 bytes in this build
  (`include/zephyr/drivers/usb/usb_buf.h`).
- **The processor sees what the controller writes.** Zephyr turns on the
  STM32H5's data cache, but its own STM32 cache code
  (`soc/st/stm32/common/stm32_cache.c`) says that cache does not cover
  internal SRAM. The converter's GPDMA path writes SRAM with no cache
  maintenance and every sample checks out (`docs/MEASURED.md`).
- **The FIFOs stay clear of the controller's DMA state.** See the next
  section.

## The controller's memory, read from 0.6.1

Read over the Serial Wire Debug (SWD) port while image 0.6.1 ran, without
halting it (`docs/MEASURED.md`, "2026-12-20, image 0.6.2: lost receive
buffers fixed, direct memory access (DMA) tried"):

| Register | Value | Meaning |
|---|---|---|
| `GSNPSID` | 0x4F54430A | Synopsys core 4.30a |
| `GHWCFG2` | 0x228FE052 | architecture field 2: internal DMA; 8 endpoints besides endpoint 0 |
| `GHWCFG3` | 0x03B882E8 | FIFO depth 952 words |
| `GDFIFOCFG` | 0x03B80400 | 1024 words in all; per-endpoint DMA state from word 952 |
| `GAHBCFG` | 0x00000001 | interrupts on, DMA off |
| `GRXFSIZ` | 0x000000AA | receive FIFO: words 0 to 169 |
| `DIEPTXF0` to `DIEPTXF4` | 0x001000AA, 0x008000BA, 0x0008013A, 0x00800142, 0x008001C2 | transmit FIFOs end at word 577 |

The controller's memory is 4096 bytes, 1024 words, which is what the
part's devicetree gives Zephyr's FIFO allocator as `ram-size`. The words
from 952 up are where the controller keeps per-endpoint DMA state at
reset, and `USB_CoreInit()` moves that start to 1006 when it turns DMA on.
Zephyr's allocator places a FIFO anywhere below `ram-size`, so the board
file sets `ram-size` to 3808 bytes, 952 words, below both. The FIFOs in
use end at word 577, so the limit costs nothing now; it rules out a
later endpoint's FIFO landing on that state.

## Checking it on the chip

With DMA on, `GAHBCFG` should read 0x00000027: interrupts, a burst of four
words, DMA enabled. `GDFIFOCFG` should read 0x03EE0400. Both can be read
over SWD while the image runs, the same way as the table above.

## Tried on 2026-12-20

An image built with `CONFIG_COV_USB_DMA=y` (otherwise the 0.6.2 source)
was flashed through `mcuflash.py`. It read back intact, gave no working
USB device within the 20 s health window, and the flasher put 0.6.1 back
by itself, which answered after 0.6 s. Linux's kernel log for that window:

```
usb 3-1: new high-speed USB device number 9 using xhci-hcd
usb 3-1: unable to read config index 0 descriptor/start: -110
usb 3-1: can't read configurations, error -110
usb 3-1: new high-speed USB device number 10 using xhci-hcd
usb 3-1: device descriptor read/64, error -110
usb 3-1: unable to read config index 0 descriptor/start: -110
usb 3-1: can't read configurations, error -110
usb usb3-port1: attempt power cycle
usb 3-1: new high-speed USB device number 11 using xhci-hcd
usb 3-1: device descriptor read/all, error -71
```

Device 9 answered the device descriptor and its address, then timed out on
the configuration descriptor: control transfers on endpoint 0 worked a few
times and then stopped. The cause was not found. A candidate, from the
source only: in DMA mode ST's HAL keeps endpoint 0's receive address on its
setup-packet buffer (`USB_EP0_OutStart()`), and arms a status stage with no
buffer, leaving that address alone. Zephyr's driver arms every endpoint 0
receive, the status stage included, with a buffer of its own, and
`USB_EPStartXfer()` then writes that buffer's address into the endpoint's
DMA address register, at times while the endpoint is already enabled for
setup packets. Upstream Zephyr's driver had no DMA support as of
2026-12-16, its latest change then.

Turning it on is therefore a change to Zephyr's driver, not a setting.

## Why it did not enumerate

Worked out from the source on 2026-12-20, and consistent with every step
of the kernel log above. Seen on the chip only as its result: 0.6.9, with
patch 0004, enumerates with DMA on, and endpoint 0 was armed when read over
SWD afterward.

A control read is a setup packet, data from the device, and a zero-length
status packet from the host. Without DMA, the processor takes every setup
packet from the receive FIFO whether endpoint 0 is armed or not. With DMA,
the controller writes a setup packet to memory only while endpoint 0 is
enabled with an address to write it to, and ST's hardware abstraction
layer (HAL) keeps it enabled itself, at three points
(`stm32h5xx_hal_pcd.c`):

1. on a bus reset;
2. after a send of zero bytes on endpoint 0 completes, the status stage
   of a request with no data or of a control write;
3. after a receive on endpoint 0 completes, **only if it was armed for
   zero bytes** (`PCD_EP_OutXfrComplete_int()`:
   `this is ZLP, so prepare EP0 for next setup`).

ST's own device library arms the status stage of a control read for zero
bytes, so point 3 covers it. Zephyr's common code gives that stage a buffer
of one maximum packet (`udc_ctrl_status_alloc()`:
`Allocate bMaxPacketSize0 despite Status being ZLP`), and v4.5.0's `udc_stm32_initiate_ep_rx()` armed
the receive for all 64 bytes. After the first control read, endpoint 0 was
left disabled, and nothing enabled it again until a bus reset.

Linux's enumeration of device 9 in the log, step by step:

| Request | Status stage | Endpoint 0 after it |
|---|---|---|
| device descriptor, 64 bytes | from the host, armed for 64 | disabled |
| (port reset) | | enabled, point 1 |
| set address | from the device, zero bytes | enabled, point 2 |
| device descriptor, 18 bytes | from the host, armed for 64 | disabled |
| configuration descriptor | never starts: its setup packet is not delivered | |

The last row is where the log first fails, with -110, a timeout. What made
the later attempts fail sooner, device 10 at its first request, was not
traced.

Patch 0004 arms the status stage for zero bytes. The controller still
accepts up to one packet there, since `USB_EPStartXfer()` sets endpoint 0's
transfer size to its maximum packet size whatever length is asked, so a
receive armed for zero takes everything one armed for 64 did. Without DMA
the change makes the HAL also reset endpoint 0's setup packet count, as it
does under ST's library.

Two things are left as they were, from the source alone:

- Zephyr hands the status stage a buffer of its own, so the controller's
  DMA address for endpoint 0 points there, not at the HAL's setup buffer,
  until that stage completes. A host that abandons a control read and
  sends a new setup packet before the status stage would have it written
  into that buffer while the driver reads the HAL's. Linux does not do
  this in an enumeration that succeeds.
- With DMA, the HAL drops the completion of a receive on endpoint 0 if
  the status-phase-received flag is already set when it handles it.
  Linux's driver for the same Synopsys core (`drivers/usb/dwc2/gadget.c`,
  read at commit 232ff0632f) unmasks that interrupt in either DMA mode and acts
  on it only in descriptor DMA mode, which this HAL does not use. Whether
  the core sets it, in the buffer DMA mode the HAL uses, before the HAL has
  handled the receive was not established. The receive would be the data
  stage of a control write, such as `GS_USB_BREQ_HOST_FORMAT`, which
  Linux's CAN driver sends as it binds (`drivers/net/can/usb/gs_usb.c`);
  one that never completes would show as that driver failing to bind.
  On 0.6.9 it bound all three channels, so there the receive completed.

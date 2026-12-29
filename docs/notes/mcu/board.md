<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# The board definition: `boards/cov/ventunoq_mcu`

The Ventuno Q's STM32H5F5 microcontroller unit (MCU), as this project runs
it. Upstream Zephyr v4.5.0 has the part (`stm32h5f5Xj.dtsi`, 4 MiB of
flash) and no Ventuno Q board, so this one is written here. Each value
below is recorded with its source in `docs/PROVENANCE.md`, "Board
definition facts".

## What it holds, and what it leaves out

Only what the first image uses: the clock tree, the static random-access
memory (SRAM) the image runs in, and the USB high-speed port wired to the
Linux processor. Pins arrive with the verbs that need them, so nothing here
is a guess about a pin nobody has driven. The pins of the stock firmware's
board duties, the fan, the lights, the power button and their
inter-integrated circuit (I2C) bus, are
the ones Arduino's image uses, from the devicetree it ships
([`board-duties.md`](board-duties.md)).

## Clocks

The crystal is 48 MHz (`clk_hse`, not an external clock signal). The main
phase-locked loop (PLL) divides it by 4 and multiplies by 40, then divides
by 2: 240 MHz, the rate Arduino's own image runs. The two slower peripheral
buses (APB1, APB3) run at half that. These are Arduino's values, read from
the device tree its core ships for this board.

## The USB port

The STM32H5F5 has an on-the-go (OTG) high-speed controller with its own
physical layer transceiver (PHY). The part's own device tree file sets
PHY clocking that assumes a 24 MHz crystal. This board's is 48 MHz, so
the port takes the crystal divided by 2 and the PHY is told its reference
is 24 MHz: the selection ST's own STM32H5F5 board makes, which has the
same 48 MHz crystal.

Arduino's device tree names only the port's clock source and leaves the
PHY reference at its reset value. That works only while nothing else on
the chip changes it, so this board states both.

## Where the image goes

`CONFIG_XIP` with the flash base at 0x08000000: the image starts there,
in place of Arduino's bootloader, with nothing in front of it. It must end
below 0x08100000, where the factory sketch stays (`tools/mcuimg.py`
refuses one that does not), so that writing Arduino's bootloader back is
the whole of a revert.

/*
 * The USB controller's own DMA engine: with it on, the controller moves each
 * packet between its FIFOs and SRAM itself instead of the processor. Built
 * only with CONFIG_COV_USB_DMA, which prj.conf sets from image 0.6.9. It
 * needs zephyr/patches 0004: with Zephyr v4.5.0's driver unchanged, an
 * image with it on did not enumerate.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Zephyr's STM32 driver zeroes ST's handle and never sets Init.dma_enable.
 * ST's HAL_PCD_Init() calls this weak hook before USB_CoreInit() reads the
 * flag, and the driver zeroes the handle on every init, so the hook sets it
 * again each time. The controller's FIFOs are kept clear of the memory it
 * uses for this by ram-size in the board's devicetree.
 * See docs/notes/mcu/usb_dma.md.
 */

#include <errno.h>

#include <soc.h>
#include <stm32cube_hal.h>

#include "usb_dma.h"

void HAL_PCD_MspInit(PCD_HandleTypeDef *hpcd)
{
	if (hpcd->Instance == USB_OTG_HS) {
		hpcd->Init.dma_enable = 1U;
	}
}

int usb_dma_burst(unsigned int code)
{
	uint32_t v = USB_OTG_HS->GAHBCFG;

	if (code != 0u && code != 1u && code != 3u && code != 5u && code != 7u) {
		return -EINVAL;
	}
	USB_OTG_HS->GAHBCFG = (v & ~USB_OTG_GAHBCFG_HBSTLEN) |
			      ((uint32_t)code << USB_OTG_GAHBCFG_HBSTLEN_Pos);
	return (int)((v & USB_OTG_GAHBCFG_HBSTLEN) >> USB_OTG_GAHBCFG_HBSTLEN_Pos);
}

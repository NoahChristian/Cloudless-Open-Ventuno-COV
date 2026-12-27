/*
 * The Universal Serial Bus (USB) controller's own direct memory access
 * (DMA) engine. See usb_dma.c.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef USB_DMA_H
#define USB_DMA_H

/* OTG_GAHBCFG's HBSTLEN, the controller's burst on the
 * Advanced High-performance Bus (AHB): 0 single words, 1 unspecified
 * length, 3, 5 and 7 four, eight and sixteen words (RM0517, 67.14).
 * STMicroelectronics' driver sets 3. */
#define USB_DMA_BURST_KEEP 0xFFu

/* Sets HBSTLEN and returns what it was, or -EINVAL for a code RM0517 marks
 * reserved. Only while no transfer is moving: the stream verb calls it
 * holding every send slot (docs/notes/mcu/usb_link.md, "Setup and
 * transfer"). */
int usb_dma_burst(unsigned int code);

#endif /* USB_DMA_H */

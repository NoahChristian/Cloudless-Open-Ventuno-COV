/*
 * The link's own USB interface. See usb_link.c and docs/notes/mcu/usb_link.md.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef USB_LINK_H
#define USB_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>

/* How Linux tells this interface from the CAN interface, which is also
 * vendor class: subclass and protocol, docs/PROTOCOL.md "Transport". */
#define USB_LINK_SUBCLASS 0xC0
#define USB_LINK_PROTOCOL 0x01

struct usb_link_counters {
	uint32_t out_transfers;
	uint32_t out_bytes;
	uint32_t in_transfers;
	uint32_t in_bytes;
	uint32_t in_errors;
	uint32_t in_busy;        /* sends that found every IN slot taken */
	uint32_t alloc_failures; /* the controller's buffer pool was empty */
	uint32_t rx_queue_full;  /* a received buffer with nowhere to go */
};

/* Given each time received bytes are waiting. */
void usb_link_set_wake(struct k_sem *sem);

/* Hand every received buffer to feed(), in order, then queue it again.
 * Main thread only. Returns the bytes handed over. */
size_t usb_link_poll(void (*feed)(const uint8_t *data, size_t n));

/* Queue n bytes as one transfer. Waits up to `wait` for a free slot.
 * 0, or -ENOTCONN, -EAGAIN (no slot in time), -ENOMEM. The semaphore given
 * to usb_link_set_wake() is given whenever a slot frees, so a caller can
 * pass K_NO_WAIT and try again when woken. */
int usb_link_send(const uint8_t *data, size_t n, k_timeout_t wait);

const struct usb_link_counters *usb_link_counters(void);

/* The sends that may be in flight at once. */
#define USB_LINK_IN_INFLIGHT 4u

/* Take n of the send slots, so that at most USB_LINK_IN_INFLIGHT - n
 * transfers are in flight, or all of them, which also waits for every
 * transfer in flight to complete. 0, or -EAGAIN with none taken.
 * usb_link_release() gives them back. For the stream verb's sweeps
 * (docs/notes/mcu/usb_link.md, "Setup and transfer"). */
int usb_link_hold(unsigned int n, k_timeout_t wait);
void usb_link_release(unsigned int n);

/* Size of each receive buffer queued from now on: a whole number of
 * 512-byte packets, to OUT_BUF_BYTES. Buffers already queued keep theirs
 * until they complete. 0, or -EINVAL. */
#define USB_LINK_OUT_BYTES_MAX 4096u
int usb_link_set_out_bytes(size_t n);
size_t usb_link_out_bytes(void);

/* Whether the host has configured the device and this interface is up. */
bool usb_link_enabled(void);

#endif /* USB_LINK_H */

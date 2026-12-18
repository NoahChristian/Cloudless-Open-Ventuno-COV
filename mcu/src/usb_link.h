/*
 * The link's own USB interface. See usb_link.c and docs/notes/mcu/usb_link.md.
 *
 * SPDX-License-Identifier: MIT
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
 * 0, or -ENOTCONN, -EAGAIN (no slot in time), -ENOMEM. */
int usb_link_send(const uint8_t *data, size_t n, k_timeout_t wait);

const struct usb_link_counters *usb_link_counters(void);

/* Whether the host has configured the device and this interface is up. */
bool usb_link_enabled(void);

#endif /* USB_LINK_H */

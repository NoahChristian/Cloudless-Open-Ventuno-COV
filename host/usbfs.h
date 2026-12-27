/*
 * usbfs - the link's USB interface from Linux user space, with many receive
 *         transfers queued at once.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * No kernel module and no library: the interface is claimed through usbfs
 * (/dev/bus/usb), as python/cov/usblink.py does. The difference is the receive
 * side. cov.usblink asks for one transfer and waits for it, so between one
 * transfer and the next request nothing is queued and the MCU's next
 * transfer waits for Linux. Here `nurbs` receive requests (USB request
 * blocks, URBs) are queued with the kernel from the start and each is queued
 * again as soon as its bytes are handed on, so the host controller always
 * has somewhere to put the next transfer.
 * See docs/notes/host/covlink.md, "Many transfers queued".
 */

#ifndef USBFS_H
#define USBFS_H

#include <stddef.h>
#include <stdint.h>

#include "linkhost.h"

struct ufs_iface {
	char node[64];        /* /dev/bus/usb/BBB/DDD */
	int ifnum;
	int ep_in;            /* -1 when the interface has none */
	int ep_out;
	int out_mps;          /* the OUT endpoint's wMaxPacketSize; 0 when unread */
	char speed[16];       /* sysfs "speed", in Mbit/s */
};

/*
 * Find the interface by vendor and product, and by vendor class, subclass
 * and protocol, under a sysfs devices directory (normally
 * /sys/bus/usb/devices). 0 when found.
 */
int ufs_find(const char *root, unsigned vid, unsigned pid, unsigned subclass,
             unsigned protocol, struct ufs_iface *out);

struct usbdevfs_urb;

struct ufs_link {
	int fd;
	struct ufs_iface ifc;
	int nurbs;
	size_t urb_bytes;
	struct usbdevfs_urb *urb; /* nurbs receive requests, then the one send */
	uint8_t *buf;
	int queued;           /* receive requests with the kernel now */
	int *held;            /* receive requests a send reaped, oldest first */
	int nheld;
	int sending;          /* the send request is with the kernel */
	int closing;
	uint32_t urb_errors;  /* requests that came back with an error status */
	int last_error;       /* the last such status, a negative errno */
};

/* Open and claim, then queue every receive request. 0 or a negative errno. */
int ufs_open(struct ufs_link *l, const struct ufs_iface *ifc, int nurbs, size_t urb_bytes);
void ufs_close(struct ufs_link *l);

/* The transport linkhost wants, over an open link. */
struct lh_transport ufs_transport(struct ufs_link *l);

int ufs_selftest(void);
extern const char *ufs_selftest_failed_case;

#endif /* USBFS_H */

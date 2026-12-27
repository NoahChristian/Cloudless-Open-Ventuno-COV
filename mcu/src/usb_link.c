/*
 * The link's own USB interface: one vendor interface, a bulk endpoint each
 * way, carrying linkframe frames as a byte stream.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Phase 4 in docs/PLAN.md. OUT: receive buffers of eight packets stay
 * queued with the controller. One completes when it fills or when a packet
 * shorter than the endpoint's maximum ends the host's write, so the host
 * ends a write whose length is a multiple of the packet size with a
 * zero-length packet. A completed one is handed to the main thread, which
 * feeds the frame reader and queues it again, so a slow reader makes the
 * host wait (the controller answers NAK) instead of losing bytes. IN: a
 * transfer carries one frame or several, ending in a short packet or, at a
 * multiple of the packet size, a zero-length one, so the host's read always
 * completes.
 *
 * See docs/notes/mcu/usb_link.md.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/drivers/usb/udc.h>
#include <zephyr/kernel.h>
#include <zephyr/net_buf.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/usbd.h>

#include "usb_link.h"

#define OUT_BUFS     4
/* Eight high-speed packets. Before 0.6.5 a buffer was one packet, so a
 * send of 16 frames came in as 32 completions; see docs/notes/mcu/usb_link.md,
 * "Receive buffers of eight packets". */
#define OUT_BUF_BYTES USB_LINK_OUT_BYTES_MAX

/*
 * SEVERAL TRANSFERS IN FLIGHT NEED zephyr/patches 0001. Unpatched, Zephyr's
 * STM32 driver starts the zero-length packet that ends a whole-packet
 * transfer and leaves the endpoint marked idle, so a buffer queued before
 * that packet completes is started on top of it. With eight in flight,
 * streams of 1024-byte frames stopped for good, intermittently; image 0.6.8
 * and earlier kept one. With four, the driver starts the next transfer as
 * soon as one completes, without waiting for this code to queue it.
 * See docs/notes/mcu/usb_link.md, "Several transfers in flight".
 */
#define IN_INFLIGHT  USB_LINK_IN_INFLIGHT
/* The largest send: the converter's and the stream verb's transfers. */
#define IN_BUF_BYTES 4096u

/* The sends come from the link's own pool, as CDC-ACM's and CANnectivity's
 * do, not the controller's shared one: four of 4 KiB beside the four
 * receive buffers would leave the shared pool, which Zephyr caps at 32 KiB,
 * nothing for control transfers. */
UDC_BUF_POOL_DEFINE(link_in_pool, IN_INFLIGHT, IN_BUF_BYTES,
		    sizeof(struct udc_buf_info), NULL);

struct link_desc {
	struct usb_if_descriptor if0;
	struct usb_ep_descriptor fs_out;
	struct usb_ep_descriptor fs_in;
	struct usb_ep_descriptor hs_out;
	struct usb_ep_descriptor hs_in;
	struct usb_desc_header nil;
};

static struct link_desc desc = {
	.if0 = {
		.bLength = sizeof(struct usb_if_descriptor),
		.bDescriptorType = USB_DESC_INTERFACE,
		.bInterfaceNumber = 0,
		.bAlternateSetting = 0,
		.bNumEndpoints = 2,
		.bInterfaceClass = USB_BCC_VENDOR,
		.bInterfaceSubClass = USB_LINK_SUBCLASS,
		.bInterfaceProtocol = USB_LINK_PROTOCOL,
		.iInterface = 0,
	},
	.fs_out = {
		.bLength = sizeof(struct usb_ep_descriptor),
		.bDescriptorType = USB_DESC_ENDPOINT,
		.bEndpointAddress = 0x01,
		.bmAttributes = USB_EP_TYPE_BULK,
		.wMaxPacketSize = sys_cpu_to_le16(64U),
		.bInterval = 0,
	},
	.fs_in = {
		.bLength = sizeof(struct usb_ep_descriptor),
		.bDescriptorType = USB_DESC_ENDPOINT,
		.bEndpointAddress = 0x81,
		.bmAttributes = USB_EP_TYPE_BULK,
		.wMaxPacketSize = sys_cpu_to_le16(64U),
		.bInterval = 0,
	},
	.hs_out = {
		.bLength = sizeof(struct usb_ep_descriptor),
		.bDescriptorType = USB_DESC_ENDPOINT,
		.bEndpointAddress = 0x01,
		.bmAttributes = USB_EP_TYPE_BULK,
		.wMaxPacketSize = sys_cpu_to_le16(512U),
		.bInterval = 0,
	},
	.hs_in = {
		.bLength = sizeof(struct usb_ep_descriptor),
		.bDescriptorType = USB_DESC_ENDPOINT,
		.bEndpointAddress = 0x81,
		.bmAttributes = USB_EP_TYPE_BULK,
		.wMaxPacketSize = sys_cpu_to_le16(512U),
		.bInterval = 0,
	},
	.nil = { 0, 0 },
};

static const struct usb_desc_header *const fs_desc[] = {
	(struct usb_desc_header *)&desc.if0,
	(struct usb_desc_header *)&desc.fs_in,
	(struct usb_desc_header *)&desc.fs_out,
	(struct usb_desc_header *)&desc.nil,
};

static const struct usb_desc_header *const hs_desc[] = {
	(struct usb_desc_header *)&desc.if0,
	(struct usb_desc_header *)&desc.hs_in,
	(struct usb_desc_header *)&desc.hs_out,
	(struct usb_desc_header *)&desc.nil,
};

static struct usbd_class_data *link_c_data;
static atomic_t enabled;
static atomic_t out_held;     /* receive buffers queued, or waiting in rx_q */
static struct k_sem *wake;
K_MSGQ_DEFINE(rx_q, sizeof(struct net_buf *), OUT_BUFS + 1, 4);
static K_SEM_DEFINE(in_slots, IN_INFLIGHT, IN_INFLIGHT);
static struct usb_link_counters counters;
static atomic_t out_bytes = ATOMIC_INIT(OUT_BUF_BYTES);

static bool is_hs(struct usbd_class_data *c)
{
	return usbd_bus_speed(usbd_class_get_ctx(c)) == USBD_SPEED_HS;
}

static uint8_t ep_out(struct usbd_class_data *c)
{
	return is_hs(c) ? desc.hs_out.bEndpointAddress : desc.fs_out.bEndpointAddress;
}

static uint8_t ep_in(struct usbd_class_data *c)
{
	return is_hs(c) ? desc.hs_in.bEndpointAddress : desc.fs_in.bEndpointAddress;
}

static int queue_out(struct usbd_class_data *c)
{
	struct net_buf *buf = usbd_ep_buf_alloc(c, ep_out(c), (size_t)atomic_get(&out_bytes));
	int err;

	if (buf == NULL) {
		counters.alloc_failures++;
		return -ENOMEM;
	}
	atomic_inc(&out_held);
	err = usbd_ep_enqueue(c, buf);
	if (err != 0) {
		atomic_dec(&out_held);
		net_buf_unref(buf);
		return err;
	}
	return 0;
}

/* Back up to OUT_BUFS held. A buffer stays held until usb_link_poll() has
 * fed it, so no more than OUT_BUFS can wait in rx_q and none is dropped
 * there. A buffer that could not be queued is tried again on the next poll,
 * so a failed allocation never loses one for good.
 * See docs/notes/mcu/usb_link.md, "Receive buffers". */
static void top_up_out(struct usbd_class_data *c)
{
	while (atomic_get(&enabled) && atomic_get(&out_held) < OUT_BUFS) {
		if (queue_out(c) != 0) {
			break;
		}
	}
}

static int on_request(struct usbd_class_data *const c, struct net_buf *buf, int err)
{
	struct udc_buf_info *bi = udc_get_buf_info(buf);

	if (bi->ep == ep_out(c)) {
		if (err == 0 && atomic_get(&enabled)) {
			counters.out_transfers++;
			counters.out_bytes += buf->len;
			if (k_msgq_put(&rx_q, &buf, K_NO_WAIT) == 0) {
				if (wake != NULL) {
					k_sem_give(wake);
				}
				return 0;
			}
			counters.rx_queue_full++;
		}
		atomic_dec(&out_held);
		net_buf_unref(buf);
		return 0;
	}
	if (err == 0) {
		counters.in_transfers++;
		counters.in_bytes += buf->len;
	} else {
		counters.in_errors++;
	}
	net_buf_unref(buf);
	k_sem_give(&in_slots);
	/* A sender that found the slot taken and did not wait for it is woken
	 * here, now that it is free (mcu/src/acq_run.c). */
	if (wake != NULL) {
		k_sem_give(wake);
	}
	return 0;
}

static const void *get_desc(struct usbd_class_data *const c, const enum usbd_speed speed)
{
	ARG_UNUSED(c);
	return speed == USBD_SPEED_HS ? (const void *)hs_desc : (const void *)fs_desc;
}

/* Both wake the main thread, which drives the ready line from
 * usb_link_enabled(). */
static void on_enable(struct usbd_class_data *const c)
{
	atomic_set(&enabled, 1);
	top_up_out(c);
	if (wake != NULL) {
		k_sem_give(wake);
	}
}

static void on_disable(struct usbd_class_data *const c)
{
	ARG_UNUSED(c);
	atomic_set(&enabled, 0);
	if (wake != NULL) {
		k_sem_give(wake);
	}
}

static int on_init(struct usbd_class_data *c)
{
	link_c_data = c;
	return 0;
}

static const struct usbd_class_api link_api = {
	.request = on_request,
	.get_desc = get_desc,
	.enable = on_enable,
	.disable = on_disable,
	.init = on_init,
};

USBD_DEFINE_CLASS(cov_link, &link_api, NULL, NULL);

void usb_link_set_wake(struct k_sem *sem)
{
	wake = sem;
}

bool usb_link_enabled(void)
{
	return atomic_get(&enabled) != 0;
}

size_t usb_link_poll(void (*feed)(const uint8_t *data, size_t n))
{
	struct net_buf *buf;
	size_t total = 0;

	while (k_msgq_get(&rx_q, &buf, K_NO_WAIT) == 0) {
		feed(buf->data, buf->len);
		total += buf->len;
		net_buf_unref(buf);
		atomic_dec(&out_held);
	}
	if (link_c_data != NULL) {
		top_up_out(link_c_data);
	}
	return total;
}

int usb_link_send(const uint8_t *data, size_t n, k_timeout_t wait)
{
	struct usbd_class_data *c = link_c_data;
	struct net_buf *buf;
	uint16_t mps;
	int err;

	if (c == NULL || !atomic_get(&enabled)) {
		return -ENOTCONN;
	}
	if (n > IN_BUF_BYTES) {
		return -EMSGSIZE;
	}
	if (k_sem_take(&in_slots, wait) != 0) {
		counters.in_busy++;
		return -EAGAIN;
	}
	/* in_slots lets no more senders past than the pool has buffers, and
	 * on_request() frees a buffer before it gives its slot back, so this
	 * finds one free. A failure is counted all the same. */
	buf = net_buf_alloc(&link_in_pool, K_NO_WAIT);
	if (buf == NULL) {
		counters.alloc_failures++;
		k_sem_give(&in_slots);
		return -ENOMEM;
	}
	udc_get_buf_info(buf)->ep = ep_in(c);
	net_buf_add_mem(buf, data, n);
	mps = is_hs(c) ? 512u : 64u;
	if (n == 0u || (n % mps) == 0u) {
		udc_ep_buf_set_zlp(buf);
	}
	err = usbd_ep_enqueue(c, buf);
	if (err != 0) {
		net_buf_unref(buf);
		k_sem_give(&in_slots);
	}
	return err;
}

const struct usb_link_counters *usb_link_counters(void)
{
	return &counters;
}

int usb_link_hold(unsigned int n, k_timeout_t wait)
{
	for (unsigned int i = 0; i < n; i++) {
		if (k_sem_take(&in_slots, wait) != 0) {
			usb_link_release(i);
			return -EAGAIN;
		}
	}
	return 0;
}

void usb_link_release(unsigned int n)
{
	for (unsigned int i = 0; i < n; i++) {
		k_sem_give(&in_slots);
	}
}

int usb_link_set_out_bytes(size_t n)
{
	if (n < 512u || n > OUT_BUF_BYTES || (n % 512u) != 0u) {
		return -EINVAL;
	}
	atomic_set(&out_bytes, (atomic_val_t)n);
	return 0;
}

size_t usb_link_out_bytes(void)
{
	return (size_t)atomic_get(&out_bytes);
}

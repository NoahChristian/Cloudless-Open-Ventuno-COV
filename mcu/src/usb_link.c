/*
 * The link's own USB interface: one vendor interface, a bulk endpoint each
 * way, carrying linkframe frames as a byte stream.
 *
 * SPDX-License-Identifier: MIT
 *
 * Phase 4 in docs/PLAN.md. OUT: receive buffers one packet long stay
 * queued with the controller, so every packet completes a transfer and the
 * host never has to end a write with a zero-length packet. A filled one is
 * handed to the main thread, which feeds the frame reader and queues it
 * again, so a slow reader makes the host wait (the controller answers NAK)
 * instead of losing bytes. IN: each frame is
 * one transfer, ending in a short packet or, at a multiple of the packet
 * size, a zero-length one, so the host's read always completes.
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

/*
 * ONE TRANSFER IN FLIGHT. Zephyr's STM32 driver, in handle_msg_data_in(),
 * marks the endpoint idle before it removes the finished buffer; a buffer
 * queued in that window is started at once by udc_stm32_ep_enqueue(), and
 * if the finished one still carries its zero-length-packet flag the driver
 * then starts a zero-length send on an endpoint already sending. With eight
 * in flight, streams of 1024-byte frames stopped for good, intermittently
 * (2026-12-18, docs/MEASURED.md). With one, the next buffer can only be
 * queued after the stack has handed this one back, which is after removal.
 */
#define IN_INFLIGHT  1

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
static atomic_t out_queued;   /* receive buffers with the controller now */
static struct k_sem *wake;
K_MSGQ_DEFINE(rx_q, sizeof(struct net_buf *), OUT_BUFS + 1, 4);
static K_SEM_DEFINE(in_slots, IN_INFLIGHT, IN_INFLIGHT);
static struct usb_link_counters counters;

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
	struct net_buf *buf = usbd_ep_buf_alloc(c, ep_out(c), is_hs(c) ? 512u : 64u);
	int err;

	if (buf == NULL) {
		counters.alloc_failures++;
		return -ENOMEM;
	}
	err = usbd_ep_enqueue(c, buf);
	if (err != 0) {
		net_buf_unref(buf);
		return err;
	}
	atomic_inc(&out_queued);
	return 0;
}

/* Back up to OUT_BUFS queued. A buffer that could not be queued is tried
 * again on the next poll, so a failed allocation never loses one for good. */
static void top_up_out(struct usbd_class_data *c)
{
	while (atomic_get(&enabled) && atomic_get(&out_queued) < OUT_BUFS) {
		if (queue_out(c) != 0) {
			break;
		}
	}
}

static int on_request(struct usbd_class_data *const c, struct net_buf *buf, int err)
{
	struct udc_buf_info *bi = udc_get_buf_info(buf);

	if (bi->ep == ep_out(c)) {
		atomic_dec(&out_queued);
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
	if (k_sem_take(&in_slots, wait) != 0) {
		counters.in_busy++;
		return -EAGAIN;
	}
	buf = usbd_ep_buf_alloc(c, ep_in(c), n);
	if (buf == NULL) {
		counters.alloc_failures++;
		k_sem_give(&in_slots);
		return -ENOMEM;
	}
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

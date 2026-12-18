/*
 * The Ventuno Q microcontroller's own image: `whoami` and `page` over USB.
 *
 * SPDX-License-Identifier: MIT
 *
 * Phase 3 in docs/PLAN.md. The MCU presents one USB serial port to the Linux
 * processor; each request arriving on it is a linkframe frame, answered by
 * the verb table below. Two verbs: whoami, served by shared/whoami_app.c,
 * and page, which renders a template in pages/ with this image's own
 * values (shared/linkpage.c) for tools/pageproxy.py to serve over HTTP.
 *
 * RECEIVE IN THE INTERRUPT, PARSE IN A THREAD: the USB callback only moves
 * bytes into a ring, so the parser and the verb run where they may take
 * their time. Send the other way: replies go into a ring that the transmit
 * interrupt drains.
 *
 * See docs/notes/mcu/whoami.md and docs/notes/mcu/page.md.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/usb/usbd.h>

#include <zephyr/app_version.h>

#include "linkframe.h"
#include "linkpage.h"
#include "linkverb.h"
#include "whoami_app.h"

/*
 * pid.codes' test identity, which that registry sets aside for exactly
 * this: a device that is not distributed. tools/mcuwhoami.py finds the port
 * by it, so the stock Bridge port is never opened by mistake.
 */
#define COV_USB_VID 0x1209
#define COV_USB_PID 0x0001

/* An idle gap this long ends a partial frame; see linkf_rx_idle(). */
#define IDLE_MS 50

/* ------------------------------------------------------------------ USB */

USBD_DEVICE_DEFINE(cov_usbd, DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
		   COV_USB_VID, COV_USB_PID);
USBD_DESC_LANG_DEFINE(cov_lang);
USBD_DESC_MANUFACTURER_DEFINE(cov_mfr, "cloudless-open-ventuno");
USBD_DESC_PRODUCT_DEFINE(cov_product, "Ventuno Q MCU");
USBD_DESC_SERIAL_NUMBER_DEFINE(cov_sn);
USBD_DESC_CONFIG_DEFINE(cov_fs_desc, "FS Configuration");
USBD_DESC_CONFIG_DEFINE(cov_hs_desc, "HS Configuration");
/* Self-powered: the board's supply runs the MCU, not this port. */
USBD_CONFIGURATION_DEFINE(cov_fs_cfg, USB_SCD_SELF_POWERED, 50, &cov_fs_desc);
USBD_CONFIGURATION_DEFINE(cov_hs_cfg, USB_SCD_SELF_POWERED, 50, &cov_hs_desc);

static void usb_msg(struct usbd_context *const ctx, const struct usbd_msg *const msg)
{
	if (!usbd_can_detect_vbus(ctx)) {
		return;
	}
	if (msg->type == USBD_MSG_VBUS_READY) {
		(void)usbd_enable(ctx);
	} else if (msg->type == USBD_MSG_VBUS_REMOVED) {
		(void)usbd_disable(ctx);
	}
}

static int add_speed(enum usbd_speed speed, struct usbd_config_node *cfg)
{
	int err = usbd_add_configuration(&cov_usbd, speed, cfg);

	if (err == 0) {
		err = usbd_register_all_classes(&cov_usbd, speed, 1, NULL);
	}
	if (err == 0) {
		/* The class information is in the interface descriptors, with
		 * an interface association descriptor in front of them. */
		usbd_device_set_code_triple(&cov_usbd, speed, USB_BCC_MISCELLANEOUS, 0x02, 0x01);
	}
	return err;
}

static int usb_start(void)
{
	int err = usbd_add_descriptor(&cov_usbd, &cov_lang);

	err = err ? err : usbd_add_descriptor(&cov_usbd, &cov_mfr);
	err = err ? err : usbd_add_descriptor(&cov_usbd, &cov_product);
	err = err ? err : usbd_add_descriptor(&cov_usbd, &cov_sn);
	if (err == 0 && USBD_SUPPORTS_HIGH_SPEED &&
	    usbd_caps_speed(&cov_usbd) == USBD_SPEED_HS) {
		err = add_speed(USBD_SPEED_HS, &cov_hs_cfg);
	}
	err = err ? err : add_speed(USBD_SPEED_FS, &cov_fs_cfg);
	err = err ? err : usbd_msg_register_cb(&cov_usbd, usb_msg);
	err = err ? err : usbd_init(&cov_usbd);
	if (err == 0 && !usbd_can_detect_vbus(&cov_usbd)) {
		err = usbd_enable(&cov_usbd);
	}
	return err;
}

/* --------------------------------------------------------------- serial */

static const struct device *const port = DEVICE_DT_GET(DT_NODELABEL(cdc_acm_uart0));

RING_BUF_DECLARE(rx_ring, 2048);
RING_BUF_DECLARE(tx_ring, 4096);
static K_SEM_DEFINE(rx_sem, 0, 1);

static void port_isr(const struct device *dev, void *user_data)
{
	ARG_UNUSED(user_data);

	/* Until neither direction moves a byte. */
	for (;;) {
		bool moved = false;

		uart_irq_update(dev);
		if (uart_irq_rx_ready(dev)) {
			uint8_t buf[64];
			int n = uart_fifo_read(dev, buf, sizeof(buf));

			/* A full ring drops bytes; the frame check then
			 * rejects the damaged frame and the parser resyncs. */
			if (n > 0) {
				(void)ring_buf_put(&rx_ring, buf, (uint32_t)n);
				k_sem_give(&rx_sem);
				moved = true;
			}
		}
		if (uart_irq_tx_ready(dev)) {
			uint8_t buf[64];
			uint32_t n = ring_buf_peek(&tx_ring, buf, sizeof(buf));

			if (n == 0) {
				uart_irq_tx_disable(dev);
			} else {
				int sent = uart_fifo_fill(dev, buf, (int)n);

				/*
				 * Copied into `buf`, which already holds these
				 * bytes, never passed NULL: ring_buf_get()
				 * discards on NULL only with CONFIG_RING_BUFFER,
				 * and without it copied to address 0 - a bus
				 * fault on the first reply (2026-12-18,
				 * docs/MEASURED.md).
				 */
				if (sent > 0) {
					(void)ring_buf_get(&tx_ring, buf, (uint32_t)sent);
					moved = true;
				}
			}
		}
		if (!moved) {
			break;
		}
	}
}

static void port_send(void *ctx, const uint8_t *data, size_t n)
{
	ARG_UNUSED(ctx);

	while (n > 0) {
		uint32_t put = ring_buf_put(&tx_ring, data, (uint32_t)n);

		data += put;
		n -= put;
		uart_irq_tx_enable(port);
		if (n > 0) {
			k_sleep(K_MSEC(1));
		}
	}
}

/* ---------------------------------------------------------------- verbs */

static struct linkp_state pages;

/* The table hands every verb the same context, so page's is bound here. */
static uint8_t page_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			 uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	return linkp_verb(&pages, args, args_len, out, out_cap, out_len);
}

/*
 * Both verbs are open: whoami is meant to be asked by anyone, and page
 * shows only what whoami and the link counters already disclose.
 */
static const struct linkv_row rows[] = {
	{ LINKV_V_WHOAMI, LINKV_OPEN, "whoami", whoami_app_verb },
	{ LINKV_V_PAGE, LINKV_OPEN, "page", page_verb },
};

/* No verb here needs authorization, so no hook: a missing hook denies. */
static const struct linkv_table table = { rows, ARRAY_SIZE(rows), NULL, NULL };
static struct linkv_counters counters;
static uint8_t reply_frame[LINKF_MAX_FRAME];

static int on_frame(void *ctx, uint8_t type, const uint8_t *payload, uint16_t len)
{
	ARG_UNUSED(ctx);
	return linkv_handle(&table, &counters, type, payload, len,
			    port_send, NULL, reply_frame, sizeof(reply_frame));
}

/* -------------------------------------------------------------- whoami */

static uint64_t uptime_ms(void)
{
	return (uint64_t)k_uptime_get();
}

static char restart_text[96];

/* Read once at start, then cleared, so the next restart reports its own. */
static void read_restart_reason(void)
{
	static const struct {
		uint32_t bit;
		const char *text;
	} causes[] = {
		{ RESET_POR, "power-on" },
		{ RESET_BROWNOUT, "brown-out" },
		{ RESET_PIN, "reset pin" },
		{ RESET_SOFTWARE, "software reset" },
		{ RESET_WATCHDOG, "watchdog" },
		{ RESET_LOW_POWER_WAKE, "low-power wake" },
		{ RESET_CPU_LOCKUP, "processor lockup" },
		{ RESET_SECURITY, "security" },
	};
	uint32_t cause = 0;
	size_t used = 0;

	if (hwinfo_get_reset_cause(&cause) != 0) {
		return;
	}
	for (size_t i = 0; i < ARRAY_SIZE(causes); i++) {
		if ((cause & causes[i].bit) == 0) {
			continue;
		}
		int n = snprintk(restart_text + used, sizeof(restart_text) - used, "%s%s",
				 used ? ", " : "", causes[i].text);

		if (n < 0 || (size_t)n >= sizeof(restart_text) - used) {
			break;
		}
		used += (size_t)n;
	}
	(void)hwinfo_clear_reset_cause();
}

static const char *restart_reason(void)
{
	return restart_text[0] ? restart_text : NULL;
}

static const struct whoami_app_cfg who = {
	.fw = APP_VERSION_STRING,
	.project = "cloudless-open-ventuno",
	.board = "Arduino Ventuno Q, STM32H5F5 microcontroller",
	.uptime_ms = uptime_ms,
	.restart_reason = restart_reason,
	.cpu_hz = DT_PROP(DT_NODELABEL(rcc), clock_frequency),
	.link = "USB CDC-ACM 1209:0001 to the Linux processor",
};

/* ---------------------------------------------------------------- pages */

static struct linkf_rx rx;

static const uint8_t index_tmpl[] = {
#include "pages/index.inc"
};

static const struct linkp_page page_list[] = {
	{ "index", index_tmpl, sizeof(index_tmpl) },
};

/* The rendered page; the index template renders to about 2 KiB. */
static uint8_t page_snap[8192];

static int put_u32(char *buf, size_t cap, uint32_t v)
{
	return snprintf(buf, cap, "%u", (unsigned int)v);
}

static int put_text(char *buf, size_t cap, const char *s)
{
	return snprintf(buf, cap, "%s", s != NULL ? s : "(none)");
}

/*
 * The values a template may name. Each is read at render time, so a page
 * shows the moment it was rendered. A name not listed here renders as
 * "(none)" and is counted (shared/linkpage.h).
 */
static int lookup(void *ctx, const char *name, char *buf, size_t cap)
{
	ARG_UNUSED(ctx);

	if (strcmp(name, "fw") == 0) {
		return put_text(buf, cap, who.fw);
	}
	if (strcmp(name, "board") == 0) {
		return put_text(buf, cap, who.board);
	}
	if (strcmp(name, "link") == 0) {
		return put_text(buf, cap, who.link);
	}
	if (strcmp(name, "restart") == 0) {
		return put_text(buf, cap, restart_reason());
	}
	if (strcmp(name, "uptime") == 0) {
		uint64_t s = uptime_ms() / 1000u;

		return snprintf(buf, cap, "%ud %02u:%02u:%02u", (unsigned int)(s / 86400u),
				(unsigned int)(s / 3600u % 24u), (unsigned int)(s / 60u % 60u),
				(unsigned int)(s % 60u));
	}
	if (strcmp(name, "uptime_ms") == 0) {
		/* By hand: 64-bit printf support is a library build option. */
		char digits[21];
		size_t i = sizeof(digits);
		uint64_t v = uptime_ms();

		digits[--i] = '\0';
		do {
			digits[--i] = (char)('0' + (int)(v % 10u));
			v /= 10u;
		} while (v != 0u && i > 0u);
		return put_text(buf, cap, &digits[i]);
	}
	if (strcmp(name, "core_clock_mhz") == 0) {
		return put_u32(buf, cap, who.cpu_hz / 1000000u);
	}
	if (strcmp(name, "verb_requests") == 0) {
		return put_u32(buf, cap, counters.requests);
	}
	if (strcmp(name, "verb_unknown") == 0) {
		return put_u32(buf, cap, counters.unknown_verb);
	}
	if (strcmp(name, "frames") == 0) {
		return put_u32(buf, cap, rx.stats.frames);
	}
	if (strcmp(name, "crc_errors") == 0) {
		return put_u32(buf, cap, rx.stats.crc_errors);
	}
	if (strcmp(name, "frame_timeouts") == 0) {
		return put_u32(buf, cap, rx.stats.timeouts);
	}
	if (strcmp(name, "page_renders") == 0) {
		return put_u32(buf, cap, pages.counters.renders);
	}
	if (strcmp(name, "page_stale") == 0) {
		return put_u32(buf, cap, pages.counters.stale);
	}
	return -1;
}

/* ----------------------------------------------------------------- main */

static uint8_t rx_frame[LINKF_MAX_FRAME];

int main(void)
{
	read_restart_reason();
	whoami_app_init(&who);
	if (linkp_init(&pages, page_list, ARRAY_SIZE(page_list), lookup, NULL,
		       page_snap, sizeof(page_snap)) != 0) {
		return 0;
	}
	if (linkf_rx_init(&rx, rx_frame, sizeof(rx_frame), on_frame, NULL) != LINKF_OK) {
		return 0;
	}
	if (!device_is_ready(port)) {
		return 0;
	}
	uart_irq_callback_user_data_set(port, port_isr, NULL);
	uart_irq_rx_enable(port);
	if (usb_start() != 0) {
		return 0;
	}

	for (;;) {
		uint8_t buf[256];
		uint32_t n;

		if (k_sem_take(&rx_sem, K_MSEC(IDLE_MS)) != 0) {
			linkf_rx_idle(&rx);
			continue;
		}
		while ((n = ring_buf_get(&rx_ring, buf, sizeof(buf))) > 0) {
			linkf_rx_feed(&rx, buf, n);
		}
	}
	return 0;
}

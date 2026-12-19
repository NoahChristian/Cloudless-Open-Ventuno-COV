/*
 * The Ventuno Q microcontroller's own image.
 *
 * SPDX-License-Identifier: MIT
 *
 * One USB device to the Linux processor with three interfaces: a serial
 * port and this project's own bulk interface (usb_link.c), each carrying
 * linkframe frames answered by the verb table below, and CANnectivity's
 * gs_usb interface for the three CAN controllers.
 *
 * RECEIVE IN THE INTERRUPT, PARSE IN A THREAD: the USB callbacks only move
 * bytes, so the parsers and the verbs all run in the main thread, one at a
 * time, which is what lets the two transports share one verb table.
 *
 * See docs/notes/mcu/whoami.md, page.md and usb_link.md.
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/can.h>
#include <zephyr/fatal.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/usb/usbd.h>

#include <zephyr/app_version.h>

#include <cannectivity/usb/class/gs_usb.h>

#include "acq_run.h"
#include "handshake.h"
#include "linkframe.h"
#include "linkpage.h"
#include "linkstream.h"
#include "linkverb.h"
#include "usb_link.h"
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

/*
 * REGISTERED IN THIS ORDER, because the order sets the interface numbers.
 * The CAN interface must be interface 0: Linux's gs_usb driver addresses its
 * per-channel requests to interface 0, and with the serial port there they
 * were refused and no CAN device appeared (2026-12-18, docs/MEASURED.md).
 */
static const char *const class_order[] = { "gs_usb_0", "cdc_acm_0", "cov_link" };

static int add_speed(enum usbd_speed speed, struct usbd_config_node *cfg)
{
	int err = usbd_add_configuration(&cov_usbd, speed, cfg);

	for (size_t i = 0; err == 0 && i < ARRAY_SIZE(class_order); i++) {
		err = usbd_register_class(&cov_usbd, class_order[i], speed, 1);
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
/* Given by both transports when received bytes are waiting. */
static K_SEM_DEFINE(wake_sem, 0, 1);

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
				k_sem_give(&wake_sem);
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

/* ------------------------------------------------- the USB link's verbs */

/* A reply that cannot get an IN slot in this long is dropped and counted,
 * so a host that stops reading cannot stop the serial port's verbs too. */
#define LINK_SEND_WAIT K_MSEC(1000)

static uint32_t link_replies_dropped;

static void link_send(void *ctx, const uint8_t *data, size_t n)
{
	ARG_UNUSED(ctx);
	if (usb_link_send(data, n, LINK_SEND_WAIT) != 0) {
		link_replies_dropped++;
	}
}

/* Which transport the frame being handled arrived on. Main thread only. */
static bool on_link;

static uint8_t echo_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			 uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	if (args_len > out_cap) {
		*out_len = 0;
		return LINKV_S_TOO_BIG;
	}
	memcpy(out, args, args_len);
	*out_len = args_len;
	return LINKV_S_OK;
}

static void put_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

/*
 * stream: count(4) size(2) flags(1). Sends `count` chunks of `size` data
 * bytes on stream 1 as frames of type LINKST_T_CHUNK, then replies
 * sent(4) dropped(4) elapsed_us(4). Flag bit 0 waits for an IN slot; without
 * it, a chunk with no free slot is dropped and its number skipped, which is
 * what a producer that cannot wait does. A wait that times out ends the
 * stream there: the host has stopped reading, and waiting out every
 * remaining chunk would hold this thread, and every verb, for that long.
 */
static uint8_t stream_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			   uint8_t *out, size_t out_cap, size_t *out_len)
{
	static uint8_t chunk[LINKF_MAX_PAYLOAD];
	static uint8_t frame[LINKF_MAX_FRAME];
	static uint8_t data[LINKF_MAX_PAYLOAD];
	struct linkst_tx tx;
	uint32_t count;
	uint16_t size;
	bool wait;
	uint64_t t0;

	ARG_UNUSED(ctx);
	*out_len = 0;
	if (!on_link) {
		return LINKV_S_FAILED;
	}
	if (args_len != 7u || out_cap < 12u) {
		return LINKV_S_BAD_ARGS;
	}
	count = get_le32(args);
	size = (uint16_t)(args[4] | (args[5] << 8));
	wait = (args[6] & 1u) != 0u;
	if (size > LINKF_MAX_PAYLOAD - LINKST_HDR) {
		return LINKV_S_BAD_ARGS;
	}
	linkst_tx_init(&tx, 1u);
	t0 = k_ticks_to_us_floor64(k_uptime_ticks());
	for (uint32_t i = 0; i < count; i++) {
		size_t n;
		size_t fn = 0;

		/* Each chunk's data says its own number, so the reader can
		 * check the bytes as well as the count. */
		for (uint16_t j = 0; j < size; j++) {
			data[j] = (uint8_t)(tx.next_seq + j);
		}
		n = linkst_tx_build(&tx, data, size, chunk, sizeof(chunk));
		int err = -EINVAL;

		if (linkf_encode(LINKST_T_CHUNK, chunk, n, frame, sizeof(frame), &fn) == LINKF_OK) {
			err = usb_link_send(frame, fn, wait ? LINK_SEND_WAIT : K_NO_WAIT);
		}
		if (err == 0) {
			linkst_tx_sent(&tx);
			continue;
		}
		linkst_tx_dropped(&tx);
		if (wait && err == -EAGAIN) {
			break;
		}
	}
	put_le32(&out[0], tx.sent);
	put_le32(&out[4], tx.dropped);
	put_le32(&out[8], (uint32_t)(k_ticks_to_us_floor64(k_uptime_ticks()) - t0));
	*out_len = 12u;
	return LINKV_S_OK;
}

/* take sends its blocks on the bulk link, so it answers only there. */
static uint8_t take_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			 uint8_t *out, size_t out_cap, size_t *out_len)
{
	if (!on_link) {
		*out_len = 0;
		return LINKV_S_FAILED;
	}
	return hs_take_verb(ctx, args, args_len, out, out_cap, out_len);
}

/* acq sends its blocks on the bulk link, so it answers only there. */
static uint8_t acq_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			uint8_t *out, size_t out_cap, size_t *out_len)
{
	if (!on_link) {
		*out_len = 0;
		return LINKV_S_FAILED;
	}
	return acq_run_verb(ctx, args, args_len, out, out_cap, out_len);
}

/* Host-to-device chunks of type LINKST_T_SINK, counted and checked. */
static struct linkst_rx sink;
static uint32_t sink_bytes;
static uint32_t sink_bad_data;

static void on_sink(const uint8_t *payload, uint16_t len)
{
	size_t off = linkst_rx_feed(&sink, payload, len);

	if (off == 0u) {
		return;
	}
	uint8_t seq0 = payload[1];

	for (size_t j = off; j < len; j++) {
		if (payload[j] != (uint8_t)(seq0 + (j - off))) {
			sink_bad_data++;
			break;
		}
	}
	sink_bytes += (uint32_t)(len - off);
}

static struct linkf_rx link_rx;

/*
 * sinkstat: flags(1). Replies received(4) lost(4) late(4) bytes(4)
 * bad_data(4) crc_errors(4) replies_dropped(4), all since the last reset;
 * flag bit 0 then resets them.
 */
static uint8_t sinkstat_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			     uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	*out_len = 0;
	if (args_len != 1u || out_cap < 28u) {
		return LINKV_S_BAD_ARGS;
	}
	put_le32(&out[0], sink.received);
	put_le32(&out[4], sink.lost);
	put_le32(&out[8], sink.late);
	put_le32(&out[12], sink_bytes);
	put_le32(&out[16], sink_bad_data);
	put_le32(&out[20], link_rx.stats.crc_errors);
	put_le32(&out[24], link_replies_dropped);
	*out_len = 28u;
	if ((args[0] & 1u) != 0u) {
		linkst_rx_init(&sink, 1u);
		sink_bytes = 0;
		sink_bad_data = 0;
		link_rx.stats.crc_errors = 0;
		link_replies_dropped = 0;
	}
	return LINKV_S_OK;
}

/*
 * All verbs are open. whoami is meant to be asked by anyone; page shows
 * only what whoami and the link counters already disclose; echo, stream,
 * sinkstat, pend, take and hsstat move test bytes and report counts, and
 * nothing else.
 */
static const struct linkv_row rows[] = {
	{ LINKV_V_WHOAMI, LINKV_OPEN, "whoami", whoami_app_verb },
	{ LINKV_V_PAGE, LINKV_OPEN, "page", page_verb },
	{ LINKV_V_ECHO, LINKV_OPEN, "echo", echo_verb },
	{ LINKV_V_STREAM, LINKV_OPEN, "stream", stream_verb },
	{ LINKV_V_SINKSTAT, LINKV_OPEN, "sinkstat", sinkstat_verb },
	{ LINKV_V_PEND, LINKV_OPEN, "pend", hs_pend_verb },
	{ LINKV_V_TAKE, LINKV_OPEN, "take", take_verb },
	{ LINKV_V_HSSTAT, LINKV_OPEN, "hsstat", hs_stat_verb },
	{ LINKV_V_ACQ, LINKV_OPEN, "acq", acq_verb },
};

/* No verb here needs authorization, so no hook: a missing hook denies. */
static const struct linkv_table table = { rows, ARRAY_SIZE(rows), NULL, NULL };
static struct linkv_counters counters;
static uint8_t reply_frame[LINKF_MAX_FRAME];

static int on_frame(void *ctx, uint8_t type, const uint8_t *payload, uint16_t len)
{
	ARG_UNUSED(ctx);
	on_link = false;
	return linkv_handle(&table, &counters, type, payload, len,
			    port_send, NULL, reply_frame, sizeof(reply_frame));
}

static int on_link_frame(void *ctx, uint8_t type, const uint8_t *payload, uint16_t len)
{
	ARG_UNUSED(ctx);
	if (type == LINKST_T_SINK) {
		on_sink(payload, len);
		return 1;
	}
	on_link = true;
	return linkv_handle(&table, &counters, type, payload, len,
			    link_send, NULL, reply_frame, sizeof(reply_frame));
}

static void link_feed(const uint8_t *data, size_t n)
{
	linkf_rx_feed(&link_rx, data, n);
}

/* ------------------------------------------------------------------ CAN */

/* What each CAN device reported at start, and whether the CAN interface
 * registered, for the status page. whoami and the link work without it. */
static char can_text[160];
static int can_status;

/*
 * Registered only when every channel is ready. CANnectivity answers the
 * host's questions about a channel from that channel's device, and a channel
 * whose registration failed has none, so registering some of them would
 * leave the host asking about a device that is not there.
 */
static int can_interface_start(void)
{
	const struct device *gs = DEVICE_DT_GET(DT_NODELABEL(gs_usb0));
	const struct device *phy = DEVICE_DT_GET(DT_NODELABEL(can_phy0));
	static const struct device *chans[] = {
		DEVICE_DT_GET(DT_NODELABEL(fdcan1)),
		DEVICE_DT_GET(DT_NODELABEL(fdcan2)),
		DEVICE_DT_GET(DT_NODELABEL(fdcan3)),
	};
	static const struct gs_usb_ops ops = { 0 };
	bool all = device_is_ready(gs);
	size_t used = (size_t)snprintk(can_text, sizeof(can_text), "transceiver %s;",
				       device_is_ready(phy) ? "ready" : "NOT ready");

	for (size_t i = 0; i < ARRAY_SIZE(chans); i++) {
		uint32_t rate = 0;
		bool ready = device_is_ready(chans[i]);

		if (ready) {
			(void)can_get_core_clock(chans[i], &rate);
		}
		all = all && ready;
		if (used < sizeof(can_text)) {
			used += (size_t)snprintk(can_text + used, sizeof(can_text) - used,
						 " fdcan%u %s %u Hz;", (unsigned int)(i + 1u),
						 ready ? "ready" : "NOT ready", (unsigned int)rate);
		}
	}
	if (!all) {
		return -ENODEV;
	}
	return gs_usb_register(gs, chans, ARRAY_SIZE(chans), &ops, NULL);
}

/* -------------------------------------------------------------- whoami */

static uint64_t uptime_ms(void)
{
	return (uint64_t)k_uptime_get();
}

static char restart_text[96];

/*
 * A FATAL ERROR RESTARTS, AND SAYS SO. Zephyr's default handler halts the
 * processor, which leaves nothing for Linux to ask; this one records the
 * reason where a restart does not clear it, then restarts, and the next
 * image start reports it as the restart reason.
 */
#define FATAL_MAGIC 0xFA7A1E00u
static __noinit uint32_t fatal_magic;
static __noinit uint32_t fatal_reason;

void k_sys_fatal_error_handler(unsigned int reason, const struct arch_esf *esf)
{
	ARG_UNUSED(esf);
	fatal_magic = FATAL_MAGIC;
	fatal_reason = reason;
	sys_reboot(SYS_REBOOT_COLD);
	CODE_UNREACHABLE;
}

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

	if (fatal_magic == FATAL_MAGIC) {
		int n = snprintk(restart_text, sizeof(restart_text), "fatal error %u",
				 (unsigned int)fatal_reason);

		used = (n > 0 && (size_t)n < sizeof(restart_text)) ? (size_t)n : 0;
	}
	fatal_magic = 0;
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
	if (strncmp(name, "hs_", 3) == 0) {
		return hs_lookup(name, buf, cap);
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
	if (strcmp(name, "can_register") == 0) {
		return snprintf(buf, cap, "%d", can_status);
	}
	if (strcmp(name, "can_devices") == 0) {
		return put_text(buf, cap, can_text);
	}
	const struct usb_link_counters *lc = usb_link_counters();
	static const struct {
		const char *name;
		size_t offset;
	} link_vars[] = {
		{ "link_out_transfers", offsetof(struct usb_link_counters, out_transfers) },
		{ "link_in_transfers", offsetof(struct usb_link_counters, in_transfers) },
		{ "link_in_errors", offsetof(struct usb_link_counters, in_errors) },
		{ "link_in_busy", offsetof(struct usb_link_counters, in_busy) },
		{ "link_alloc_failures", offsetof(struct usb_link_counters, alloc_failures) },
		{ "link_rx_queue_full", offsetof(struct usb_link_counters, rx_queue_full) },
	};
	for (size_t i = 0; i < ARRAY_SIZE(link_vars); i++) {
		if (strcmp(name, link_vars[i].name) == 0) {
			uint32_t v;

			memcpy(&v, (const uint8_t *)lc + link_vars[i].offset, sizeof(v));
			return put_u32(buf, cap, v);
		}
	}
	if (strcmp(name, "link_frames") == 0) {
		return put_u32(buf, cap, link_rx.stats.frames);
	}
	if (strcmp(name, "link_crc_errors") == 0) {
		return put_u32(buf, cap, link_rx.stats.crc_errors);
	}
	if (strcmp(name, "link_replies_dropped") == 0) {
		return put_u32(buf, cap, link_replies_dropped);
	}
	return -1;
}

/* ----------------------------------------------------------------- main */

static uint8_t rx_frame[LINKF_MAX_FRAME];
static uint8_t link_frame_buf[2u * LINKF_MAX_FRAME];

int main(void)
{
	read_restart_reason();
	whoami_app_init(&who);
	linkst_rx_init(&sink, 1u);
	if (linkp_init(&pages, page_list, ARRAY_SIZE(page_list), lookup, NULL,
		       page_snap, sizeof(page_snap)) != 0) {
		return 0;
	}
	if (linkf_rx_init(&rx, rx_frame, sizeof(rx_frame), on_frame, NULL) != LINKF_OK ||
	    linkf_rx_init(&link_rx, link_frame_buf, sizeof(link_frame_buf), on_link_frame,
			  NULL) != LINKF_OK) {
		return 0;
	}
	if (!device_is_ready(port)) {
		return 0;
	}
	uart_irq_callback_user_data_set(port, port_isr, NULL);
	uart_irq_rx_enable(port);
	usb_link_set_wake(&wake_sem);
	if (hs_init(&wake_sem) != 0 || acq_run_init(&wake_sem) != 0) {
		return 0;
	}
	/* Before USB starts: the class must know its channels by enumeration. */
	can_status = can_interface_start();
	if (usb_start() != 0) {
		return 0;
	}

	for (;;) {
		uint8_t buf[256];
		uint32_t n;

		/* A timeout only matters while a parser holds part of a frame;
		 * with none held, wait for the next event however long it is. */
		bool held = rx.len != rx.head || link_rx.len != link_rx.head;

		if (k_sem_take(&wake_sem, held ? K_MSEC(IDLE_MS) : K_FOREVER) != 0) {
			linkf_rx_idle(&rx);
			linkf_rx_idle(&link_rx);
			continue;
		}
		hs_count_loop_wake();
		while ((n = ring_buf_get(&rx_ring, buf, sizeof(buf))) > 0) {
			linkf_rx_feed(&rx, buf, n);
		}
		(void)usb_link_poll(link_feed);
		hs_service();
		acq_run_service();
	}
	return 0;
}

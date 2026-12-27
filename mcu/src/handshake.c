/*
 * The handshake lines to the Linux processor (Phase 5, docs/PLAN.md).
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * ready  PG14, out: high while the host has the bulk link configured.
 *                   Linux reads it by level: its GPIO 96 raises no
 *                   interrupt there.
 * wake   PG12, in:  high while a reader on Linux is listening. Both edges
 *                   interrupt, so a change is seen without looking.
 * attn   PG10, out: high while a block is queued and wake is high. Linux
 *                   asks for its rising edge only, so a block that finds the
 *                   queue empty costs Linux one interrupt and nothing more.
 *
 * The test blocks come from `pend` on a timer, wait in a queue of numbers,
 * and leave through `take` as stream chunks; a block made while the queue
 * is full is numbered and dropped, so the reader sees the gap.
 * See docs/notes/mcu/handshake.md.
 */

#include "handshake.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/atomic.h>

#include "linkframe.h"
#include "linkstream.h"
#include "linkverb.h"
#include "usb_link.h"

#define HS_QCAP 32u
#define HS_SEND_WAIT K_MSEC(1000)

static const struct gpio_dt_spec ready = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), ready_gpios);
static const struct gpio_dt_spec wake_in = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), wake_gpios);
static const struct gpio_dt_spec attn = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), attn_gpios);

static struct k_sem *main_wake;
static struct gpio_callback wake_cb;
static atomic_t wake_rises;
static atomic_t wake_falls;
static atomic_t due;          /* producer ticks not yet turned into blocks */
static struct k_timer producer;

/* Main thread only from here down. */
static uint32_t queue[HS_QCAP];
static uint32_t q_head;
static uint32_t q_len;
static struct linkst_tx tx;
static uint16_t block_size;
static uint32_t to_make;
static bool ready_level;
static bool wake_level;
static bool attn_level;

static struct {
	uint32_t attn_raises;
	uint32_t made;
	uint32_t dropped;
	uint32_t taken;
	uint32_t takes;
	uint32_t send_failures;
	uint32_t ready_changes;
	uint32_t loop_wakes;
} c;

static void on_wake_edge(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	if (gpio_pin_get_dt(&wake_in) > 0) {
		atomic_inc(&wake_rises);
	} else {
		atomic_inc(&wake_falls);
	}
	k_sem_give(main_wake);
}

static void on_tick(struct k_timer *t)
{
	ARG_UNUSED(t);
	atomic_inc(&due);
	k_sem_give(main_wake);
}

int hs_init(struct k_sem *wake)
{
	int err;

	main_wake = wake;
	linkst_tx_init(&tx, HS_STREAM);
	k_timer_init(&producer, on_tick, NULL);
	if (!gpio_is_ready_dt(&ready) || !gpio_is_ready_dt(&wake_in) || !gpio_is_ready_dt(&attn)) {
		return -ENODEV;
	}
	err = gpio_pin_configure_dt(&ready, GPIO_OUTPUT_INACTIVE);
	if (err == 0) {
		err = gpio_pin_configure_dt(&attn, GPIO_OUTPUT_INACTIVE);
	}
	if (err == 0) {
		err = gpio_pin_configure_dt(&wake_in, GPIO_INPUT);
	}
	if (err == 0) {
		gpio_init_callback(&wake_cb, on_wake_edge, BIT(wake_in.pin));
		err = gpio_add_callback_dt(&wake_in, &wake_cb);
	}
	if (err == 0) {
		err = gpio_pin_interrupt_configure_dt(&wake_in, GPIO_INT_EDGE_BOTH);
	}
	return err;
}

static void attn_update(void)
{
	bool want = q_len > 0u && wake_level;

	if (want == attn_level) {
		return;
	}
	attn_level = want;
	(void)gpio_pin_set_dt(&attn, want ? 1 : 0);
	if (want) {
		c.attn_raises++;
	}
}

static void make_block(void)
{
	if (q_len < HS_QCAP) {
		queue[(q_head + q_len) % HS_QCAP] = tx.next_seq;
		q_len++;
		linkst_tx_sent(&tx);
		c.made++;
	} else {
		linkst_tx_dropped(&tx);
		c.dropped++;
	}
}

void hs_service(void)
{
	bool r = usb_link_enabled();
	atomic_val_t n;

	if (r != ready_level) {
		ready_level = r;
		(void)gpio_pin_set_dt(&ready, r ? 1 : 0);
		c.ready_changes++;
	}
	n = atomic_set(&due, 0);
	while (n-- > 0 && to_make > 0u) {
		make_block();
		if (--to_make == 0u) {
			k_timer_stop(&producer);
		}
	}
	wake_level = gpio_pin_get_dt(&wake_in) > 0;
	attn_update();
}

void hs_count_loop_wake(void)
{
	c.loop_wakes++;
}

static uint32_t get_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

static void put_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

/*
 * pend: count(4) interval_ms(2) size(2). Empties the queue, restarts the
 * numbering, and makes `count` blocks of `size` data bytes, one every
 * `interval_ms`; 0 makes them all at once. Replies with nothing.
 */
uint8_t hs_pend_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len)
{
	uint32_t count;
	uint16_t interval;
	uint16_t size;

	ARG_UNUSED(ctx);
	ARG_UNUSED(out);
	ARG_UNUSED(out_cap);
	*out_len = 0;
	if (args_len != 8u) {
		return LINKV_S_BAD_ARGS;
	}
	count = get_le32(args);
	interval = (uint16_t)(args[4] | (args[5] << 8));
	size = (uint16_t)(args[6] | (args[7] << 8));
	if (size > LINKF_MAX_PAYLOAD - LINKST_HDR) {
		return LINKV_S_BAD_ARGS;
	}
	k_timer_stop(&producer);
	atomic_set(&due, 0);
	q_head = 0;
	q_len = 0;
	linkst_tx_init(&tx, HS_STREAM);
	block_size = size;
	to_make = count;
	if (count > 0u) {
		if (interval == 0u) {
			atomic_set(&due, (atomic_val_t)count);
			k_sem_give(main_wake);
		} else {
			k_timer_start(&producer, K_MSEC(interval), K_MSEC(interval));
		}
	}
	return LINKV_S_OK;
}

/*
 * take: max(1), 0 for no limit. Sends queued blocks as LINKST_T_CHUNK
 * frames, oldest first, then replies taken(2) remaining(2). The attention
 * line is already low when the reply leaves if nothing remains, so a block
 * made after it raises a fresh edge.
 */
uint8_t hs_take_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len)
{
	static uint8_t data[LINKF_MAX_PAYLOAD];
	static uint8_t chunk[LINKF_MAX_PAYLOAD];
	static uint8_t frame[LINKF_MAX_FRAME];
	uint32_t max;
	uint32_t taken = 0;

	ARG_UNUSED(ctx);
	*out_len = 0;
	if (args_len != 1u || out_cap < 4u) {
		return LINKV_S_BAD_ARGS;
	}
	max = args[0] == 0u ? UINT32_MAX : args[0];
	c.takes++;
	while (q_len > 0u && taken < max) {
		uint32_t seq = queue[q_head];
		struct linkst_tx one = { .stream = HS_STREAM, .next_seq = seq };
		size_t n;
		size_t fn = 0;

		for (uint16_t j = 0; j < block_size; j++) {
			data[j] = (uint8_t)(seq + j);
		}
		n = linkst_tx_build(&one, data, block_size, chunk, sizeof(chunk));
		if (n == 0u ||
		    linkf_encode(LINKST_T_CHUNK, chunk, n, frame, sizeof(frame), &fn) != LINKF_OK ||
		    usb_link_send(frame, fn, HS_SEND_WAIT) != 0) {
			c.send_failures++;
			break;
		}
		q_head = (q_head + 1u) % HS_QCAP;
		q_len--;
		taken++;
		c.taken++;
	}
	attn_update();
	out[0] = (uint8_t)taken;
	out[1] = (uint8_t)(taken >> 8);
	out[2] = (uint8_t)q_len;
	out[3] = (uint8_t)(q_len >> 8);
	*out_len = 4u;
	return LINKV_S_OK;
}

/*
 * hsstat: flags(1), bit 0 zeroes the counters after reading them. Replies
 * levels(1: bit 0 ready, 1 wake, 2 attn) then eleven u32: attention
 * raises, wake rises, wake falls, made, dropped, taken, takes, send
 * failures, ready changes, main-loop wakes, queued.
 */
uint8_t hs_stat_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len)
{
	uint32_t v[11];

	ARG_UNUSED(ctx);
	*out_len = 0;
	if (args_len != 1u || out_cap < 1u + sizeof(v)) {
		return LINKV_S_BAD_ARGS;
	}
	v[0] = c.attn_raises;
	v[1] = (uint32_t)atomic_get(&wake_rises);
	v[2] = (uint32_t)atomic_get(&wake_falls);
	v[3] = c.made;
	v[4] = c.dropped;
	v[5] = c.taken;
	v[6] = c.takes;
	v[7] = c.send_failures;
	v[8] = c.ready_changes;
	v[9] = c.loop_wakes;
	v[10] = q_len;
	out[0] = (uint8_t)((ready_level ? 1u : 0u) | (wake_level ? 2u : 0u) |
			   (attn_level ? 4u : 0u));
	for (size_t i = 0; i < ARRAY_SIZE(v); i++) {
		put_le32(&out[1u + 4u * i], v[i]);
	}
	*out_len = 1u + sizeof(v);
	if ((args[0] & 1u) != 0u) {
		memset(&c, 0, sizeof(c));
		atomic_set(&wake_rises, 0);
		atomic_set(&wake_falls, 0);
	}
	return LINKV_S_OK;
}

int hs_lookup(const char *name, char *buf, size_t cap)
{
	if (strcmp(name, "hs_levels") == 0) {
		return snprintf(buf, cap, "ready %d, wake %d, attention %d", ready_level,
				wake_level, attn_level);
	}
	if (strcmp(name, "hs_attn_raises") == 0) {
		return snprintf(buf, cap, "%u", (unsigned int)c.attn_raises);
	}
	if (strcmp(name, "hs_wake_edges") == 0) {
		return snprintf(buf, cap, "%u, %u", (unsigned int)atomic_get(&wake_rises),
				(unsigned int)atomic_get(&wake_falls));
	}
	if (strcmp(name, "hs_loop_wakes") == 0) {
		return snprintf(buf, cap, "%u", (unsigned int)c.loop_wakes);
	}
	return -1;
}

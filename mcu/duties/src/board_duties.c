/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * Connects the portable part to the board. One work queue does everything except
 * the bus: it reads the inputs, asks the portable part what to do, and carries that
 * out. The interrupts only store a byte or note a change, and wake the queue.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "board_duties.h"
#include "core/duties.h"
#include "hw.h"

LOG_MODULE_REGISTER(board_duties, CONFIG_BOARD_DUTIES_LOG_LEVEL);

#define BUS_NODE    DT_PHANDLE(DUTIES_NODE, bus)
#define BACKUP_NODE DT_NODELABEL(backup_sram)

/* Other firmware for this board uses the memory before this. */
#define BACKUP_OFFSET 1024u

BUILD_ASSERT(BACKUP_OFFSET + SAVED_AREA_WORDS * 4u <= DT_REG_SIZE(BACKUP_NODE));
BUILD_ASSERT(LIGHT_LINES == BOARD_DUTIES_LIGHT_LINES);
BUILD_ASSERT(LIGHT_REGS == BOARD_DUTIES_LIGHT_REGISTERS);

/* How long to gather Linux's writes before showing them; the limit is 10 ms. */
#define GATHER_TIME K_MSEC(3)

static const struct gpio_dt_spec button_pin = GPIO_DT_SPEC_GET(DUTIES_NODE, button_gpios);
static const struct gpio_dt_spec button_out = GPIO_DT_SPEC_GET(DUTIES_NODE, button_out_gpios);

static struct duties duties;
static struct duties_outputs shown;
static uint32_t spare_area[SAVED_AREA_WORDS];

static K_MUTEX_DEFINE(lock);
static bool started;
static uint32_t faults;
static struct gpio_callback button_callback;
static atomic_t button_changed;
static atomic_t written;

static K_THREAD_STACK_DEFINE(queue_stack, CONFIG_BOARD_DUTIES_STACK_SIZE);
static struct k_work_q queue;

static void on_wake(struct k_work *work);
static void on_written(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(wake_work, on_wake);
static K_WORK_DELAYABLE_DEFINE(written_work, on_written);

static uint64_t now_us(void)
{
	return k_ticks_to_us_floor64(k_uptime_ticks());
}

static struct duties_inputs read_inputs(void)
{
	struct duties_inputs in = {
		.button = (faults & BOARD_DUTIES_FAULT_BUTTON) == 0u &&
			  gpio_pin_get_dt(&button_pin) > 0,
		.supply = hw_supply_present(),
		.stamp_hz = sys_clock_hw_cycles_per_sec(),
	};

	hw_fan_pulses(&in.pulses, &in.pulse_stamp);
	return in;
}

static void carry_out(const struct duties_outputs *out)
{
	if (out->fan_drive != shown.fan_drive && (faults & BOARD_DUTIES_FAULT_FAN_DRIVE) == 0u) {
		hw_fan_drive(out->fan_drive);
	}
	if (out->button != shown.button && (faults & BOARD_DUTIES_FAULT_BUTTON_OUT) == 0u) {
		gpio_pin_set_dt(&button_out, out->button);
	}
	hw_lights_show(out->level);
	if (out->cut && !shown.cut) {
		LOG_WRN("cutting the power");
		hw_cut_power();
	}
	shown = *out;
}

/* Bring everything up to date, and arrange to be called when it next matters. */
static void update(void)
{
	struct duties_inputs in;
	struct duties_outputs out;
	uint32_t restarts;
	uint64_t now;

	k_mutex_lock(&lock, K_FOREVER);
	/* Cleared before the registers are read, so a write from here on wakes us again. */
	atomic_clear(&written);
	now = now_us();
	if (atomic_clear(&button_changed) != 0) {
		button_edge(&duties.button, now);
	}
	in = read_inputs();
	restarts = duties.restart_count;
	duties_poll(&duties, now, &in, &out);
	if (duties.restart_count != restarts && !duties.can_cut) {
		LOG_WRN("a restart came due and was not carried out");
	}
	carry_out(&out);
	k_mutex_unlock(&lock);
	k_work_reschedule_for_queue(&queue, &wake_work,
				    K_TIMEOUT_ABS_TICKS(k_us_to_ticks_ceil64(out.next)));
}

static void on_wake(struct k_work *work)
{
	ARG_UNUSED(work);
	update();
}

static void on_written(struct k_work *work)
{
	ARG_UNUSED(work);
	update();
}

static void on_button(const struct device *port, struct gpio_callback *callback, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(callback);
	ARG_UNUSED(pins);
	atomic_set(&button_changed, 1);
	k_work_reschedule_for_queue(&queue, &wake_work, K_NO_WAIT);
}

/*
 * The two chips on the inter-integrated circuit (I2C) bus. These run in the bus
 * driver's interrupt, once for each byte.
 */

/* The first byte stored starts the wait; the rest of a block is in time for it. */
static void note_write(bool stored)
{
	if (stored && atomic_set(&written, 1) == 0) {
		k_work_schedule_for_queue(&queue, &written_work, GATHER_TIME);
	}
}

static int fan_write_requested(struct i2c_target_config *config)
{
	ARG_UNUSED(config);
	fan_regs_write_start(&duties.fan);
	return 0;
}

static int fan_write_received(struct i2c_target_config *config, uint8_t value)
{
	ARG_UNUSED(config);
	note_write(fan_regs_write_byte(&duties.fan, value));
	return 0;
}

static int fan_read_requested(struct i2c_target_config *config, uint8_t *value)
{
	ARG_UNUSED(config);
	*value = fan_regs_read_first(&duties.fan);
	return 0;
}

static int fan_read_processed(struct i2c_target_config *config, uint8_t *value)
{
	ARG_UNUSED(config);
	*value = fan_regs_read_next(&duties.fan);
	return 0;
}

static int light_write_requested(struct i2c_target_config *config)
{
	ARG_UNUSED(config);
	light_regs_write_start(&duties.light);
	return 0;
}

static int light_write_received(struct i2c_target_config *config, uint8_t value)
{
	ARG_UNUSED(config);
	note_write(light_regs_write_byte(&duties.light, value));
	return 0;
}

static int light_read_requested(struct i2c_target_config *config, uint8_t *value)
{
	ARG_UNUSED(config);
	*value = light_regs_read_first(&duties.light);
	return 0;
}

static int light_read_processed(struct i2c_target_config *config, uint8_t *value)
{
	ARG_UNUSED(config);
	*value = light_regs_read_next(&duties.light);
	return 0;
}

/* Nothing waits for the end of a transfer, so a lost one does no harm. */
static int transfer_stopped(struct i2c_target_config *config)
{
	ARG_UNUSED(config);
	return 0;
}

static const struct i2c_target_callbacks fan_callbacks = {
	.write_requested = fan_write_requested,
	.write_received = fan_write_received,
	.read_requested = fan_read_requested,
	.read_processed = fan_read_processed,
	.stop = transfer_stopped,
};

static const struct i2c_target_callbacks light_callbacks = {
	.write_requested = light_write_requested,
	.write_received = light_write_received,
	.read_requested = light_read_requested,
	.read_processed = light_read_processed,
	.stop = transfer_stopped,
};

static struct i2c_target_config fan_target = {
	.address = DT_PROP(DUTIES_NODE, fan_address),
	.callbacks = &fan_callbacks,
};

static struct i2c_target_config light_target = {
	.address = DT_PROP(DUTIES_NODE, light_address),
	.callbacks = &light_callbacks,
};

static int start_target(struct i2c_target_config *target)
{
	const struct device *bus = DEVICE_DT_GET(BUS_NODE);

	return device_is_ready(bus) ? i2c_target_register(bus, target) : -ENODEV;
}

static int start_button(void)
{
	int err;

	if (!gpio_is_ready_dt(&button_pin)) {
		return -ENODEV;
	}
	err = gpio_pin_configure_dt(&button_pin, GPIO_INPUT);
	if (err != 0) {
		return err;
	}
	gpio_init_callback(&button_callback, on_button, BIT(button_pin.pin));
	return gpio_add_callback_dt(&button_pin, &button_callback);
}

static int start_button_out(void)
{
	return gpio_is_ready_dt(&button_out)
		       ? gpio_pin_configure_dt(&button_out, GPIO_OUTPUT_INACTIVE) : -ENODEV;
}

/* Remember the first error and which part it was in, and go on. */
static void note(int *first, int err, uint32_t fault)
{
	if (err != 0) {
		LOG_ERR("part 0x%x did not start: %d", fault, err);
		faults |= fault;
		*first = *first != 0 ? *first : err;
	}
}

int board_duties_start(void)
{
	volatile uint32_t *area = spare_area;
	struct duties_inputs in;
	int first = 0;

	k_mutex_lock(&lock, K_FOREVER);
	if (started) {
		k_mutex_unlock(&lock);
		return -EALREADY;
	}
	started = true;
	k_work_queue_init(&queue);
	k_work_queue_start(&queue, queue_stack, K_THREAD_STACK_SIZEOF(queue_stack),
			   CONFIG_BOARD_DUTIES_THREAD_PRIORITY,
			   &(struct k_work_queue_config){.name = "board_duties"});

	/* Without the backup memory all works, but nothing survives a reset. */
	if (device_is_ready(DEVICE_DT_GET(BACKUP_NODE))) {
		area = (volatile uint32_t *)(DT_REG_ADDR(BACKUP_NODE) + BACKUP_OFFSET);
	} else {
		note(&first, -ENODEV, BOARD_DUTIES_FAULT_BACKUP);
	}
	note(&first, start_button(), BOARD_DUTIES_FAULT_BUTTON);
	note(&first, start_button_out(), BOARD_DUTIES_FAULT_BUTTON_OUT);

	in = read_inputs();
	duties_init(&duties, now_us(), area, hw_power_came_on(),
		    !IS_ENABLED(CONFIG_BOARD_DUTIES_KEEP_POWER), in.button);
	duties_poll(&duties, now_us(), &in, &shown);

	/* The fan and the lights go straight to what they were before a reset. */
	note(&first, hw_fan_drive_init(shown.fan_drive), BOARD_DUTIES_FAULT_FAN_DRIVE);
	note(&first, hw_fan_speed_init(), BOARD_DUTIES_FAULT_FAN_SPEED);
	note(&first, hw_lights_init(), BOARD_DUTIES_FAULT_LIGHTS);
	note(&first, hw_dimming_init(), BOARD_DUTIES_FAULT_DIMMING);
	hw_lights_show(shown.level);

	/* The registers are ready, so Linux may read and write them from here on. */
	note(&first, start_target(&fan_target), BOARD_DUTIES_FAULT_FAN_BUS);
	note(&first, start_target(&light_target), BOARD_DUTIES_FAULT_LIGHT_BUS);
	if ((faults & BOARD_DUTIES_FAULT_BUTTON) == 0u) {
		note(&first, gpio_pin_interrupt_configure_dt(&button_pin, GPIO_INT_EDGE_BOTH),
		     BOARD_DUTIES_FAULT_BUTTON);
	}
	k_mutex_unlock(&lock);
	k_work_reschedule_for_queue(&queue, &wake_work, K_NO_WAIT);
	return first;
}

void board_duties_get(struct board_duties_state *state)
{
	uint32_t stamp;
	uint64_t now;

	memset(state, 0, sizeof(*state));
	k_mutex_lock(&lock, K_FOREVER);
	now = now_us();
	state->faults = faults;
	state->time_ms = now / 1000u;
	state->power_came_on = hw_power_came_on();
	state->settings_restored = duties.restored;

	state->fan_drive = shown.fan_drive;
	state->fan_written_by_linux = duties.fan.drive_written;
	state->fan_fallback = duties.fallback;
	state->fan_rpm = duties.rpm;
	state->fan_count = duties.fan.speed >> 3;
	memcpy(state->fan_register, duties.fan.reg, sizeof(state->fan_register));
	state->fan_register[FAN_REG_SPEED_HI] = duties.fan.speed >> 8;
	state->fan_register[FAN_REG_SPEED_LO] = duties.fan.speed & 0xFFu;

	state->lights_shown_by = (enum board_duties_lights)duties.owner;
	memcpy(state->light_level, shown.level, sizeof(state->light_level));
	memcpy(state->light_register, duties.light.reg, sizeof(state->light_register));
	state->dimming = hw_lights_dimming();

	state->button_pressed = duties.button.pressed;
	state->button_counts = duties.button.counts;
	if (duties.button.pressed) {
		state->button_held_ms = (uint32_t)((now - duties.button.press_start) / 1000u);
	}
	state->supply_present = duties.supply;
	state->supply_seen = duties.supply_seen;

	state->can_cut_power = !IS_ENABLED(CONFIG_BOARD_DUTIES_KEEP_POWER);
	state->restarts = duties.restart_count;
	state->restart_reason = (enum board_duties_reason)duties.reason;
	state->restart_time_ms = duties.restart_time / 1000u;

	hw_fan_pulses(&state->fan_pulses, &stamp);
	state->dimming_interrupts = hw_lights_interrupts();
	k_mutex_unlock(&lock);
}

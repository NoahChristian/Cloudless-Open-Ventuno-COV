/*
 * The board duties the stock MCU firmware performs for Linux, done as it
 * does them: the fan and light controllers Linux expects on I2C1, the power
 * button followed on PG9, and the reboot after a 10 s hold. How each works,
 * and where this differs from the stock firmware: docs/notes/mcu/sysutil.md.
 * The button takes the MCU's interrupt line 13, so no other pin 13 can
 * interrupt while this image runs.
 *
 * SPDX-License-Identifier: MIT
 *
 * Written for this project from what Arduino's loader does, read in
 * loader/fixups.c of arduino/ArduinoCore-zephyr (Apache-2.0) at commit
 * a704d56: the pins, the register numbers, the timings and the order of
 * start-up are its; the code is not (docs/PROVENANCE.md, "Stock MCU firmware
 * facts").
 */

#include <stdint.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/i2c/target/eeprom.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/linker/section_tags.h>

#define USER DT_PATH(zephyr_user)

/* Fan controller registers, at an EMC2305's addresses. */
#define FAN_DRIVE      0x30u
#define FAN_TACH_HI    0x3Eu
#define FAN_TACH_LO    0x3Fu
#define FAN_PRODUCT    0xFDu
#define FAN_VENDOR     0xFEu
/* Light controller: LEDOUT0, the first of the line registers. */
#define LIGHT_LEDOUT   0x14u

#define FAN_PERIOD_US  2550u
#define FAN_STEP_US    10u
#define BACKUP_MAGIC   0x67F44F76u
#define HOLD_TO_REBOOT K_SECONDS(10)

/* The stock firmware's layout of its backup memory. */
struct backup_store {
	uint32_t wait_for_app_magic; /* the stock loader's own; not touched */
	uint32_t magic;
	uint8_t fan[256];
	uint8_t light[256];
};

static __stm32_backup_sram_section struct backup_store backup;

static const struct device *const fan_regs = DEVICE_DT_GET(DT_NODELABEL(fan_regs));
static const struct device *const light_regs = DEVICE_DT_GET(DT_NODELABEL(light_regs));
static const struct device *const fan_pwm = DEVICE_DT_GET(DT_NODELABEL(fan_pwm));
static const struct device *const fan_tach = DEVICE_DT_GET(DT_NODELABEL(fan_tach));
static const struct device *const backup_mem = DEVICE_DT_GET(DT_NODELABEL(backup_sram));

static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(USER, button_gpios);
static const struct gpio_dt_spec follower = GPIO_DT_SPEC_GET(USER, button_follower_gpios);
static const struct gpio_dt_spec linux_ready = GPIO_DT_SPEC_GET(USER, linux_ready_gpios);
static const struct gpio_dt_spec board_reboot = GPIO_DT_SPEC_GET(USER, board_reboot_gpios);
static const struct gpio_dt_spec fault_1v8 = GPIO_DT_SPEC_GET(USER, fault_1v8_gpios);
static const struct gpio_dt_spec flash_mode = GPIO_DT_SPEC_GET(USER, usb_flash_mode_gpios);

#define LIGHT(i) GPIO_DT_SPEC_GET_BY_IDX(USER, light_gpios, i)
static const struct gpio_dt_spec lights[12] = {
	LIGHT(0), LIGHT(1), LIGHT(2), LIGHT(3), LIGHT(4), LIGHT(5),
	LIGHT(6), LIGHT(7), LIGHT(8), LIGHT(9), LIGHT(10), LIGHT(11),
};

/*
 * The devicetree lists each light green, blue, red; the registers count
 * red, green, blue. Register line i is devicetree entry light_of[i].
 */
static const uint8_t light_of[12] = {2, 0, 1, 5, 3, 4, 8, 6, 7, 11, 9, 10};
#define RED_0  2u
#define RED_1  5u
#define RED_3  11u

static volatile uint32_t tach_period;

static void apply_fan(void)
{
	(void)pwm_set(fan_pwm, 1, PWM_USEC(FAN_PERIOD_US),
		      PWM_USEC((uint32_t)backup.fan[FAN_DRIVE] * FAN_STEP_US),
		      PWM_POLARITY_NORMAL);
}

static void apply_lights(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(light_of); i++) {
		const struct gpio_dt_spec *l = &lights[light_of[i]];
		uint8_t reg = backup.light[LIGHT_LEDOUT + i / 4u];
		uint8_t mask = (uint8_t)(0x3u << ((i % 4u) * 2u));

		(void)gpio_pin_configure_dt(l, GPIO_OUTPUT);
		(void)gpio_pin_set_dt(l, (reg & mask) != 0u ? 1 : 0);
	}
}

/*
 * Zephyr's register file reports a write when the transfer stops, from the
 * I2C interrupt; the pins are set from the system work queue.
 */
static void fan_changed_work(struct k_work *w)
{
	ARG_UNUSED(w);
	(void)eeprom_target_read_data(fan_regs, 0, backup.fan, sizeof(backup.fan));
	apply_fan();
}

static void light_changed_work(struct k_work *w)
{
	ARG_UNUSED(w);
	(void)eeprom_target_read_data(light_regs, 0, backup.light, sizeof(backup.light));
	apply_lights();
}

static K_WORK_DEFINE(fan_work, fan_changed_work);
static K_WORK_DEFINE(light_work, light_changed_work);

static void on_regs_changed(const struct device *dev, void *user_data)
{
	ARG_UNUSED(user_data);
	(void)k_work_submit(dev == fan_regs ? &fan_work : &light_work);
}

static void on_tach(const struct device *dev, uint32_t channel, uint32_t period_cycles,
		    uint32_t pulse_cycles, int status, void *user_data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(channel);
	ARG_UNUSED(pulse_cycles);
	ARG_UNUSED(status);
	ARG_UNUSED(user_data);
	tach_period = period_cycles;
}

/*
 * Writes only the two tach registers. The stock firmware reads the file's
 * first 64 bytes and writes them all back, which could undo a write from
 * Linux that lands between the two; the registers Linux sees are the same.
 */
static void tach_thread(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		uint32_t p = tach_period;
		uint8_t t[2] = {(uint8_t)(p >> 8), (uint8_t)p};

		(void)eeprom_target_write_data(fan_regs, FAN_TACH_HI, t, sizeof(t));
		k_sleep(K_SECONDS(1));
		tach_period = 0;
		k_sleep(K_SECONDS(1));
	}
}

K_THREAD_DEFINE(fan_tach_thread, 512, tach_thread, NULL, NULL, NULL, 5, 0, 1000);

static void hold_work_fn(struct k_work *w)
{
	ARG_UNUSED(w);
	(void)gpio_pin_set_dt(&lights[RED_3], 1);
	if (gpio_pin_get_dt(&button) == 0) {
		(void)gpio_pin_configure_dt(&board_reboot, GPIO_INPUT | GPIO_PULL_UP);
		for (;;) {
		}
	}
}

static K_WORK_DELAYABLE_DEFINE(hold_work, hold_work_fn);
static struct gpio_callback button_cb;

/* The button reads 1 released (pulled up) and 0 pressed. */
static void on_button(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	int level = gpio_pin_get_dt(&button);

	ARG_UNUSED(dev);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	(void)gpio_pin_set_dt(&follower, level ? 0 : 1);
	if (level) {
		(void)k_work_cancel_delayable(&hold_work);
	} else {
		(void)k_work_schedule(&hold_work, HOLD_TO_REBOOT);
	}
}

static void check_fault_1v8(void)
{
	(void)gpio_pin_configure_dt(&fault_1v8, GPIO_INPUT | GPIO_PULL_UP);
	if (gpio_pin_get_dt(&fault_1v8) != 0) {
		return;
	}
	k_sleep(K_MSEC(300));
	if (gpio_pin_get_dt(&fault_1v8) != 0) {
		return;
	}
	(void)gpio_pin_configure_dt(&lights[RED_0], GPIO_OUTPUT);
	(void)gpio_pin_configure_dt(&lights[RED_1], GPIO_OUTPUT);
	for (int i = 0; i < 3; i++) {
		(void)gpio_pin_toggle_dt(&lights[RED_0]);
		(void)gpio_pin_toggle_dt(&lights[RED_1]);
		k_sleep(K_MSEC(200));
	}
	(void)gpio_pin_configure_dt(&board_reboot, GPIO_INPUT | GPIO_PULL_UP);
	k_sleep(K_SECONDS(1));
	(void)gpio_pin_configure_dt(&board_reboot, GPIO_OUTPUT | GPIO_PULL_DOWN);
}

static void defaults(void)
{
	static const uint8_t fan_base[] = {0x30, 0x40, 0x50, 0x60, 0x70};

	memset(backup.light, 0x00, sizeof(backup.light));
	memset(backup.fan, 0xFF, sizeof(backup.fan));
	backup.magic = BACKUP_MAGIC;
	backup.fan[0x27] = 0x00; /* drive fail */
	for (size_t i = 0; i < ARRAY_SIZE(fan_base); i++) {
		uint8_t r = fan_base[i];

		backup.fan[r] = i == 0u ? 0x66 : 0x00; /* drive: fan 1 at 40% */
		backup.fan[r + 0x08u] = 0x66;          /* minimum drive */
		backup.fan[r + 0x0Eu] = 0xFF;          /* tach, high */
		backup.fan[r + 0x0Fu] = 0xF8;          /* tach, low */
	}
}

/* Returns 0 at every early stop, as the stock firmware does. */
static int sysutil_init(void)
{
	uint32_t cause = 0;

	check_fault_1v8();
	(void)gpio_pin_configure_dt(&linux_ready, GPIO_INPUT | GPIO_PULL_DOWN);
	(void)gpio_pin_configure_dt(&flash_mode, GPIO_INPUT);

	(void)gpio_pin_configure_dt(&button, GPIO_INPUT | GPIO_PULL_UP);
	gpio_init_callback(&button_cb, on_button, BIT(button.pin));
	(void)gpio_add_callback_dt(&button, &button_cb);
	(void)gpio_pin_interrupt_configure_dt(&button, GPIO_INT_EDGE_BOTH);
	(void)gpio_pin_configure_dt(&follower, GPIO_OUTPUT | GPIO_PULL_DOWN);
	(void)gpio_pin_configure_dt(&board_reboot, GPIO_OUTPUT | GPIO_PULL_DOWN);

	if (!device_is_ready(backup_mem)) {
		return 0;
	}
	(void)hwinfo_get_reset_cause(&cause);
	if (cause == RESET_POR || backup.magic != BACKUP_MAGIC) {
		defaults();
	}
	backup.fan[FAN_PRODUCT] = 0x34; /* EMC2305 */
	backup.fan[FAN_VENDOR] = 0x5D;

	if (!device_is_ready(fan_pwm)) {
		return 0;
	}
	apply_fan();
	if (!device_is_ready(fan_tach) || !device_is_ready(fan_regs)) {
		return 0;
	}
	eeprom_target_set_changed_callback(fan_regs, on_regs_changed, NULL);
	if (i2c_target_driver_register(fan_regs) < 0) {
		return 0;
	}
	(void)eeprom_target_write_data(fan_regs, 0, backup.fan, sizeof(backup.fan));

	if (!device_is_ready(light_regs)) {
		return 0;
	}
	eeprom_target_set_changed_callback(light_regs, on_regs_changed, NULL);
	if (i2c_target_driver_register(light_regs) < 0) {
		return 0;
	}
	(void)eeprom_target_write_data(light_regs, 0, backup.light, sizeof(backup.light));
	apply_lights();

	(void)pwm_configure_capture(fan_tach, 1,
				    PWM_POLARITY_NORMAL | PWM_CAPTURE_MODE_CONTINUOUS |
					    PWM_CAPTURE_TYPE_PULSE | PWM_CAPTURE_TYPE_PERIOD,
				    on_tach, NULL);
	(void)pwm_enable_capture(fan_tach, 1);
	return 0;
}

SYS_INIT(sysutil_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);

/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * The fan: a timer makes its pulse-width modulation (PWM) signal, and another
 * timer filters its speed signal and gives an interrupt for each pulse.
 *
 * The timers are set up here and not by the kernel's PWM driver, because that one
 * takes the pin before it drives it, and the fan would run at full speed meanwhile.
 */

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/drivers/clock_control/stm32_clock_control.h>
#include <zephyr/drivers/pinctrl.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>

#include <soc.h>

#include "hw.h"

#define DRIVE_NODE DT_PHANDLE(DUTIES_NODE, fan_drive_timer)
#define SPEED_NODE DT_PHANDLE(DUTIES_NODE, fan_speed_timer)

#define DRIVE_HZ  26000u
#define DRIVE_MAX 255u

#define DRIVE_TIMER ((TIM_TypeDef *)DT_REG_ADDR(DRIVE_NODE))
#define SPEED_TIMER ((TIM_TypeDef *)DT_REG_ADDR(SPEED_NODE))

PINCTRL_DT_DEFINE(DUTIES_NODE);

static uint32_t period;
static volatile uint32_t pulses;
static volatile uint32_t last_stamp;

/* Turn a timer's clock on and find how fast it counts. */
static int clock_on(const struct stm32_pclken *gate, const struct stm32_pclken *source,
		    uint32_t *hz)
{
	const struct device *clock = DEVICE_DT_GET(STM32_CLOCK_CONTROL_NODE);
	int err;

	if (!device_is_ready(clock)) {
		return -ENODEV;
	}
	err = clock_control_on(clock, (clock_control_subsys_t)gate);
	if (err != 0) {
		return err;
	}
	return clock_control_get_rate(clock, (clock_control_subsys_t)source, hz);
}

void hw_fan_drive(uint8_t drive)
{
	/* At 255 the compare value equals the period, so the pin never goes low. */
	DRIVE_TIMER->CCR1 = (period * drive + DRIVE_MAX / 2u) / DRIVE_MAX;
}

/*
 * Start the signal, and only then hand the pin over to the timer. Until then the pin
 * is held low as an output. The same step gives the speed signal its pin.
 */
int hw_fan_drive_init(uint8_t drive)
{
	static const struct stm32_pclken clocks[] = STM32_DT_CLOCKS(DRIVE_NODE);
	uint32_t hz;
	int err = clock_on(&clocks[0], &clocks[1], &hz);

	if (err != 0) {
		return err;
	}
	period = (hz + DRIVE_HZ / 2u) / DRIVE_HZ;
	if (period > UINT16_MAX) {
		return -ERANGE;
	}
	DRIVE_TIMER->CR1 = TIM_CR1_ARPE;
	DRIVE_TIMER->PSC = 0;
	DRIVE_TIMER->ARR = period - 1u;
	hw_fan_drive(drive);
	/* PWM mode 1: high while the counter is below the compare value. */
	DRIVE_TIMER->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE;
	DRIVE_TIMER->CCER = TIM_CCER_CC1E;
	DRIVE_TIMER->BDTR = TIM_BDTR_MOE;
	DRIVE_TIMER->EGR = TIM_EGR_UG;
	DRIVE_TIMER->CR1 |= TIM_CR1_CEN;
	return pinctrl_apply_state(PINCTRL_DT_DEV_CONFIG_GET(DUTIES_NODE), PINCTRL_STATE_DEFAULT);
}

/* One pulse: count it and note the time. Reading the capture clears its flag. */
static void on_pulse(const void *unused)
{
	ARG_UNUSED(unused);
	(void)SPEED_TIMER->CCR1;
	SPEED_TIMER->SR = 0;
	last_stamp = k_cycle_get_32();
	pulses++;
}

int hw_fan_speed_init(void)
{
	static const struct stm32_pclken clocks[] = STM32_DT_CLOCKS(SPEED_NODE);
	uint32_t hz;
	int err = clock_on(&clocks[0], &clocks[1], &hz);

	if (err != 0) {
		return err;
	}
	/*
	 * Capture rising edges, with the strongest filter: a level must last for 8
	 * samples at 1/128 of the clock, about 4 microseconds, so noise is not counted.
	 */
	SPEED_TIMER->CR1 = TIM_CR1_CKD_1;
	SPEED_TIMER->PSC = 0;
	SPEED_TIMER->ARR = UINT16_MAX;
	SPEED_TIMER->CCMR1 = TIM_CCMR1_CC1S_0 | TIM_CCMR1_IC1F;
	SPEED_TIMER->CCER = TIM_CCER_CC1E;
	SPEED_TIMER->EGR = TIM_EGR_UG;
	SPEED_TIMER->SR = 0;
	SPEED_TIMER->DIER = TIM_DIER_CC1IE;
	IRQ_CONNECT(DT_IRQN(SPEED_NODE), CONFIG_BOARD_DUTIES_IRQ_PRIORITY, on_pulse, NULL, 0);
	irq_enable(DT_IRQN(SPEED_NODE));
	SPEED_TIMER->CR1 |= TIM_CR1_CEN;
	return 0;
}

void hw_fan_pulses(uint32_t *count, uint32_t *stamp)
{
	unsigned int key = irq_lock();

	*count = pulses;
	*stamp = last_stamp;
	irq_unlock(key);
}

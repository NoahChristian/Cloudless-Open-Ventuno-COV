/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * What must happen before anything else, and what concerns the power: the reset
 * flags, the supply monitor and the power switch.
 */

#include <zephyr/init.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>

#include <soc.h>

#include "hw.h"

#define FAN_PIN    15u /* PG15 */
#define SWITCH_PIN 11u /* PK11 */

/* The two bits a pin has in the mode and pull registers. */
#define FIELD(pin, value) ((uint32_t)(value) << ((pin) * 2u))
#define MODE_INPUT  0u
#define MODE_OUTPUT 1u
#define PULL_UP     1u

static bool power_came_on;

static void drive_low(GPIO_TypeDef *port, unsigned int pin)
{
	/* The level first: the pin must not be high for even a moment. */
	port->BSRR = BIT(pin + 16u);
	port->OTYPER &= ~BIT(pin);
	port->PUPDR &= ~FIELD(pin, 3u);
	port->MODER = (port->MODER & ~FIELD(pin, 3u)) | FIELD(pin, MODE_OUTPUT);
}

/*
 * Runs before the kernel and all drivers. Until the fan's pin is driven, a resistor
 * on the board runs the fan at full speed. The power switch's pin is held low from
 * here on. The reset flags are read and left as they are, for main() to use.
 */
static int hw_early(void)
{
	power_came_on = (RCC->RSR & RCC_RSR_BORRSTF) != 0u;

	RCC->AHB2ENR |= RCC_AHB2ENR_GPIOGEN | RCC_AHB2ENR_GPIOKEN;
	/* Reading back waits until the clocks run. */
	(void)RCC->AHB2ENR;

	drive_low(GPIOK, SWITCH_PIN);
	drive_low(GPIOG, FAN_PIN);
	return 0;
}
SYS_INIT(hw_early, EARLY, 0);

bool hw_power_came_on(void)
{
	return power_came_on;
}

/* PWR_VMSR itself, as the library's own function reads a different register. */
bool hw_supply_present(void)
{
	return (PWR->VMSR & PWR_VMSR_VDDIO2RDY) != 0u;
}

/*
 * The gate's 1 uF has nothing in front of it that limits the current, so the pin is
 * not driven high. It becomes an input with its pull-up, 30 to 50 kiloohms, which
 * charges the gate with about 0.1 mA in some tens of milliseconds.
 */
void hw_cut_power(void)
{
#ifndef CONFIG_BOARD_DUTIES_KEEP_POWER
	unsigned int key = irq_lock();

	GPIOK->PUPDR = (GPIOK->PUPDR & ~FIELD(SWITCH_PIN, 3u)) | FIELD(SWITCH_PIN, PULL_UP);
	GPIOK->MODER = (GPIOK->MODER & ~FIELD(SWITCH_PIN, 3u)) | FIELD(SWITCH_PIN, MODE_INPUT);
	irq_unlock(key);
#endif
}

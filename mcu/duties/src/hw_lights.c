/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * The lights' pins, and dimming them. A timer asks general purpose direct memory
 * access controller 2 (GPDMA2) for one step after another of a table, and that
 * writes each step to the ports. The processor takes no part and no interrupt is
 * taken, so nothing the rest of the firmware does can make the lights flicker.
 *
 * The controller's registers are used directly, because the kernel's driver for it
 * takes two interrupts for every pass through the table.
 */

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/drivers/clock_control/stm32_clock_control.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <soc.h>
#include <stm32_ll_dma.h>

#include "core/dim_table.h"
#include "hw.h"

#define DMA_NODE   DT_NODELABEL(gpdma2)
#define TIMER_NODE DT_PHANDLE(DUTIES_NODE, dimming_timer)
#define TIMER      ((TIM_TypeDef *)DT_REG_ADDR(TIMER_NODE))

/* The four requests below belong to timer 3, so no other timer will do. */
BUILD_ASSERT(DT_REG_ADDR(TIMER_NODE) == TIM3_BASE_NS, "dimming needs timer 3");
BUILD_ASSERT(DT_REG_ADDR(DMA_NODE) == GPDMA2_BASE_NS);
BUILD_ASSERT(!DT_NODE_HAS_STATUS_OKAY(DMA_NODE), "GPDMA2 belongs to the lights");
BUILD_ASSERT(DT_PROP_LEN(DUTIES_NODE, light_gpios) == LIGHT_LINES);

/* Passes through the table in a second. */
#define DIM_HZ 250u

#define CHANNEL_ERRORS (DMA_CSR_DTEF | DMA_CSR_ULEF | DMA_CSR_USEF)

#define LINE_GPIO(node, prop, i) GPIO_DT_SPEC_GET_BY_IDX(node, prop, i)
static const struct gpio_dt_spec light_pin[LIGHT_LINES] = {
	DT_FOREACH_PROP_ELEM_SEP(DUTIES_NODE, light_gpios, LINE_GPIO, (,))};

/* Which of the four ports a line is on. */
#define PORT_INDEX(node)                                                                           \
	(DT_SAME_NODE(node, DT_NODELABEL(gpioc))   ? 0u                                            \
	 : DT_SAME_NODE(node, DT_NODELABEL(gpiod)) ? 1u                                            \
	 : DT_SAME_NODE(node, DT_NODELABEL(gpiog)) ? 2u                                            \
	 : DT_SAME_NODE(node, DT_NODELABEL(gpiok)) ? 3u                                            \
						   : DIM_PORTS)
#define LINE_PORT(node, prop, i) PORT_INDEX(DT_GPIO_CTLR_BY_IDX(node, prop, i))
#define LINE_PLACE(node, prop, i)                                                                  \
	{.port = LINE_PORT(node, prop, i), .pin = DT_GPIO_PIN_BY_IDX(node, prop, i)}
#define LINE_ASSERT(node, prop, i)                                                                 \
	BUILD_ASSERT(LINE_PORT(node, prop, i) < DIM_PORTS, "a light on a port without a channel");
DT_FOREACH_PROP_ELEM(DUTIES_NODE, light_gpios, LINE_ASSERT)

static const struct dim_line place[LIGHT_LINES] = {
	DT_FOREACH_PROP_ELEM_SEP(DUTIES_NODE, light_gpios, LINE_PLACE, (,))};

static GPIO_TypeDef *const port[DIM_PORTS] = {GPIOC, GPIOD, GPIOG, GPIOK};
static DMA_Channel_TypeDef *const channel[DIM_PORTS] = {
	GPDMA2_Channel0, GPDMA2_Channel1, GPDMA2_Channel2, GPDMA2_Channel3};
static const uint32_t request[DIM_PORTS] = {
	LL_GPDMA2_REQUEST_TIM3_CH1, LL_GPDMA2_REQUEST_TIM3_CH2, LL_GPDMA2_REQUEST_TIM3_CH3,
	LL_GPDMA2_REQUEST_TIM3_CH4};

static struct dim_table table;
/* What a channel loads at the end of the table: the table's address again. */
static uint32_t link[DIM_PORTS] __aligned(sizeof(uint32_t) * DIM_PORTS);

static bool lights_ready;
static bool dimming_ready;
static bool running;
static atomic_t failed;
static volatile uint32_t interrupts;

/* Set one channel to send its table to its port, over and over. */
static void arm(unsigned int i)
{
	DMA_Channel_TypeDef *c = channel[i];

	c->CCR = DMA_CCR_RESET;
	c->CFCR = DMA_CFCR_TCF | DMA_CFCR_HTF | DMA_CFCR_DTEF | DMA_CFCR_ULEF | DMA_CFCR_USEF |
		  DMA_CFCR_SUSPF | DMA_CFCR_TOF;
	link[i] = (uint32_t)table.word[i];
	c->CTR1 = LL_DMA_SRC_DATAWIDTH_WORD | LL_DMA_DEST_DATAWIDTH_WORD | DMA_CTR1_SINC;
	c->CTR2 = request[i] | DMA_CTR2_DREQ;
	c->CBR1 = sizeof(table.word[i]);
	c->CSAR = (uint32_t)table.word[i];
	c->CDAR = (uint32_t)&port[i]->BSRR;
	c->CLBAR = (uint32_t)&link[i] & DMA_CLBAR_LBA;
	c->CLLR = DMA_CLLR_USA | ((uint32_t)&link[i] & DMA_CLLR_LA);
	/* The lowest priority: the converter's data goes first. Only errors interrupt. */
	c->CCR = LL_DMA_LOW_PRIORITY_LOW_WEIGHT | DMA_CCR_DTEIE | DMA_CCR_ULEIE | DMA_CCR_USEIE;
	c->CCR |= DMA_CCR_EN;
}

/*
 * A channel stopped on an error. This is the only interrupt dimming can take. It is
 * silenced here; hw_lights_show() sets the channels up again, at its own pace.
 */
static void on_error(const void *arg)
{
	DMA_Channel_TypeDef *c = channel[(uintptr_t)arg];

	c->CCR &= ~(DMA_CCR_DTEIE | DMA_CCR_ULEIE | DMA_CCR_USEIE);
	c->CFCR = CHANNEL_ERRORS;
	interrupts++;
	atomic_set(&failed, 1);
}

int hw_lights_init(void)
{
	for (unsigned int i = 0; i < LIGHT_LINES; i++) {
		int err;

		if (!gpio_is_ready_dt(&light_pin[i])) {
			return -ENODEV;
		}
		err = gpio_pin_configure_dt(&light_pin[i], GPIO_OUTPUT_INACTIVE);
		if (err != 0) {
			return err;
		}
	}
	dim_table_init(&table, place);
	lights_ready = true;
	return 0;
}

/*
 * Set up the timer and the channels, and leave the timer stopped. Its four compare
 * channels each ask for one port's step, a quarter of a step apart.
 */
int hw_dimming_init(void)
{
	static const struct stm32_pclken clocks[] = STM32_DT_CLOCKS(TIMER_NODE);
	static const struct stm32_pclken dma_clock = STM32_CLOCK_INFO(0, DMA_NODE);
	const struct device *clock = DEVICE_DT_GET(STM32_CLOCK_CONTROL_NODE);
	uint32_t hz;
	uint32_t step;
	int err;

	if (!lights_ready || !device_is_ready(clock)) {
		return -ENODEV;
	}
	err = clock_control_on(clock, (clock_control_subsys_t)&clocks[0]);
	if (err == 0) {
		err = clock_control_on(clock, (clock_control_subsys_t)&dma_clock);
	}
	if (err == 0) {
		err = clock_control_get_rate(clock, (clock_control_subsys_t)&clocks[1], &hz);
	}
	if (err != 0) {
		return err;
	}
	step = hz / (DIM_HZ * DIM_STEPS);
	if (step < DIM_PORTS || step > UINT16_MAX) {
		return -ERANGE;
	}
	TIMER->CR1 = 0;
	TIMER->PSC = 0;
	TIMER->ARR = step - 1u;
	TIMER->CCR1 = 0;
	TIMER->CCR2 = step / 4u;
	TIMER->CCR3 = step / 2u;
	TIMER->CCR4 = step / 4u * 3u;
	TIMER->EGR = TIM_EGR_UG;
	TIMER->SR = 0;

	IRQ_CONNECT(DT_IRQN_BY_IDX(DMA_NODE, 0), CONFIG_BOARD_DUTIES_IRQ_PRIORITY, on_error,
		    (void *)0, 0);
	IRQ_CONNECT(DT_IRQN_BY_IDX(DMA_NODE, 1), CONFIG_BOARD_DUTIES_IRQ_PRIORITY, on_error,
		    (void *)1, 0);
	IRQ_CONNECT(DT_IRQN_BY_IDX(DMA_NODE, 2), CONFIG_BOARD_DUTIES_IRQ_PRIORITY, on_error,
		    (void *)2, 0);
	IRQ_CONNECT(DT_IRQN_BY_IDX(DMA_NODE, 3), CONFIG_BOARD_DUTIES_IRQ_PRIORITY, on_error,
		    (void *)3, 0);
	for (unsigned int i = 0; i < DIM_PORTS; i++) {
		arm(i);
	}
	irq_enable(DT_IRQN_BY_IDX(DMA_NODE, 0));
	irq_enable(DT_IRQN_BY_IDX(DMA_NODE, 1));
	irq_enable(DT_IRQN_BY_IDX(DMA_NODE, 2));
	irq_enable(DT_IRQN_BY_IDX(DMA_NODE, 3));
	TIMER->DIER = TIM_DIER_CC1DE | TIM_DIER_CC2DE | TIM_DIER_CC3DE | TIM_DIER_CC4DE;
	dimming_ready = true;
	return 0;
}

static void stop(void)
{
	TIMER->CR1 &= ~TIM_CR1_CEN;
	running = false;
	/* Let a step that was already asked for reach its port. */
	k_busy_wait(2);
}

/*
 * Show these levels. While no line is dimmed the timer stands still and the pins are
 * set once, from a step of the table: all its steps are the same then. Without the
 * dimming hardware, a dimmed line is shown lit from half brightness up.
 */
void hw_lights_show(const uint8_t level[LIGHT_LINES])
{
	bool changed;
	bool dim;

	if (!lights_ready) {
		return;
	}
	if (atomic_clear(&failed) != 0) {
		stop();
		for (unsigned int i = 0; i < DIM_PORTS; i++) {
			arm(i);
		}
	}
	changed = dim_table_set(&table, place, level);
	dim = dimming_ready && dim_table_needed(&table);
	if (dim && !running) {
		running = true;
		TIMER->CR1 |= TIM_CR1_CEN;
	} else if (!dim && (running || changed)) {
		if (running) {
			stop();
		}
		for (unsigned int i = 0; i < DIM_PORTS; i++) {
			port[i]->BSRR = table.word[i][DIM_STEPS / 2u];
		}
	}
}

bool hw_lights_dimming(void)
{
	return running;
}

uint32_t hw_lights_interrupts(void)
{
	return interrupts;
}

/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * The MCU's analog-to-digital converters through the acq seam (Phase 6).
 *
 * TIM6 triggers the analog-to-digital converter (ADC) ADC1 on A0 and, for a
 * second channel, ADC2 on A1 at the same instants; from image 0.6.14 on
 * other pins asked for, or ADC3 alone on a pin only it reaches. TIM7 steps
 * a triangle from the digital-to-analog converter (DAC) DAC1 on A0 and A1:
 * driven by a legacy start, or by its own op from image 0.6.14. Above what
 * one converter can take, ADC1 and ADC2 read one pin in turn.
 * The general-purpose direct memory access (GPDMA) controller copies each
 * result into a two-half circular buffer, already in the wire's layout. At
 * each half the callback writes that block's whole frame into a 4096-byte
 * transfer buffer (shared/acqframe.h), timed by the cycle counter
 * (shared/acq.h, invariant 1), and drops and counts it when every buffer is
 * waiting to be sent (invariant 4). The main thread sends the full buffers.
 * The timer, ADCs and DAC use ST's low-layer (LL) helpers; the transfers use
 * Zephyr's GPDMA driver. See docs/notes/mcu/acq_run.md, "The signal path".
 */

#include "acq_run.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/dma.h>
#include <zephyr/spinlock.h>

#include <stm32_ll_adc.h>
#include <stm32_ll_bus.h>
#include <stm32_ll_dac.h>
#include <stm32_ll_dma.h>
#include <stm32_ll_gpio.h>
#include <stm32_ll_rcc.h>
#include <stm32_ll_tim.h>

#include "acq.h"
#include "acqframe.h"
#include "gpio_verb.h"
#include "linkverb.h"
#include "usb_link.h"

#define CH_MAX 2u

/* TIM6 counts APB1's timer clock: the bus clock, doubled when APB1 is
 * divided. Every block's measured interval checks this against the cycle
 * counter. */
#define RCC_HZ   DT_PROP(DT_NODELABEL(rcc), clock_frequency)
#define APB1_DIV DT_PROP(DT_NODELABEL(rcc), apb1_prescaler)
#define TIM_HZ   (APB1_DIV == 1 ? RCC_HZ : 2u * (RCC_HZ / APB1_DIV))

/* Paced by TIM6, the converters run from HCLK/4, so a converter cycle is four
 * timer clocks. A conversion is its sampling time plus 12.5 cycles, and PA4
 * and PA5 are slow channels, which need 61 ns of sampling with a 47 ohm
 * source (DS14971 Table 97): 12.5 cycles while a sample's period allows
 * them, 6.5 above 2.4 MHz. Above 3.158 MHz, one channel only, ADC1 and ADC2
 * read PA4 in turn and run continuously from TIM6's first trigger, each
 * starting its next conversion as its last ends: two samples every
 * TURNS_CYCLES converter cycles. The converter clock alone sets that rate,
 * so taking turns, the converters run from PLL2's R output, set for each
 * run to TURNS_CYCLES * TIM_HZ / pair, where pair is the timer clocks a pair
 * of samples takes at the rate asked. The datasheet's ceiling for the
 * converter clock, ADC_KER_MAX_HZ, sets the fastest such rate. See
 * docs/notes/mcu/acq_run.md, "Two converters on one pin" and "The
 * converters' clock". */
#define CONV_LONG      100u   /* timer clocks: 12.5 sampling + 12.5 */
#define CONV_SHORT     76u    /* 6.5 sampling + 12.5 */
#define TURNS_CYCLES   19u    /* converter cycles: 6.5 sampling + 12.5 */
#define GAP_FIXED      7u
#define GAP_TURNS      10u    /* ADC2's start after ADC1's, converter cycles */
#define ADC_KER_MAX_HZ 75000000u
BUILD_ASSERT(TIM_HZ == RCC_HZ && DT_PROP(DT_NODELABEL(rcc), ahb_prescaler) == 1,
	     "the converter timing assumes TIM6 counts HCLK");

/* PLL2 takes the crystal divided by PLL2_M to a 12 MHz reference, inside its
 * 8 to 16 MHz input range, and its oscillator runs between PLL2_VCO_MIN_HZ
 * and 560 MHz in the wide range (RM0517 11.4.5). */
#define HSE_HZ          DT_PROP(DT_NODELABEL(clk_hse), clock_frequency)
#define PLL2_REF_HZ     12000000u
#define PLL2_M          (HSE_HZ / PLL2_REF_HZ)
#define PLL2_VCO_MIN_HZ 128000000u
#define PLL2_FRAC_ONE   8192u
BUILD_ASSERT(HSE_HZ % PLL2_REF_HZ == 0u && PLL2_M >= 1u && PLL2_M <= 63u,
	     "PLL2's reference is the crystal divided by a whole number");

/* TIM7 steps the DAC's triangle, counting with TIM6 and struct pace's
 * dac_lag behind it, so that a step lands after the converters' sampling
 * window closes and not in it: the step's glitch otherwise reads in the
 * sample, up to 40 codes on every eighth code. Paced, the window opens up
 * to 2.25 converter cycles after TIM6's edge (ADC_LAT_TCK, DS14971's
 * tLATR) and lasts the sampling time; the DAC moves 7 of its cycles after
 * TIM7's edge with its slowest update timing (DAC_LAT_TCK, RM0517 Table
 * 316). The step then comes STEP_MARGIN_TCK timer clocks after the window
 * ends. See docs/notes/mcu/acq_run.md, "The outliers". */
#define ADC_LAT_TCK     9u
#define DAC_LAT_TCK     7u
#define STEP_MARGIN_TCK 8u
/* Slow enough that a block takes seconds; fast enough to stay well inside
 * one wrap of the 32-bit cycle counter. */
#define MIN_RATE_HZ 10u

/* A block holds at least SETS_MIN sets, and as many more as keep it to
 * 1/BLOCKS_HZ of a second, up to what one frame carries. See
 * docs/notes/mcu/acq_run.md, "Block size". */
#define SETS_MIN  48u
#define BLOCKS_HZ 20u

/* The two halves of the largest block: 198 sets of two 16-bit channels. */
#define HALF_MAX 792u

/* Frames are gathered into transfers of up to TBUF_BYTES, holding a run's
 * blocks for at most BATCH_US, where its blocks are that short. See
 * docs/notes/mcu/acq_run.md, "Why several blocks per transfer". */
#define TBUF_N     16u
#define TBUF_BYTES 4096u
#define BATCH_US   2000u

/* Callbacks with the main thread never in acq_run_service() before the run
 * stops itself. See docs/notes/mcu/acq_run.md, "When the main thread cannot
 * run". */
#define UNSERVICED_MAX 4096u

#define DMA_CHANNEL 7u
#define DAC_BASE 1536u

/* The analog inputs a run may sample, by Arduino number: each pin's input
 * on ADC1 and ADC2 alike, or on ADC3 alone, and the DAC channel on it, if
 * any. Every input is sampled for at least 6.5 cycles, which fast and slow
 * inputs both take, so a pin's fastest rate depends only on the converters
 * that reach it. From image 0.6.14; see docs/notes/mcu/acq_run.md,
 * "Choosing the pins". */
#define NO_INPUT 0xFFu
#define PIN_A0   14u
#define PIN_A1   15u
struct ain {
	uint8_t number;
	uint8_t adc12;          /* input on ADC1 and ADC2, or NO_INPUT */
	uint8_t adc3;           /* input on ADC3, or NO_INPUT */
	uint8_t dac;            /* 1 or 2, DAC1's channel on the pin; 0 for none */
	GPIO_TypeDef *port;
	uint32_t pin;           /* LL_GPIO_PIN_* */
};
static const struct ain ains[] = {
	{ PIN_A0, 18u, NO_INPUT, 1u, GPIOA, LL_GPIO_PIN_4 },
	{ PIN_A1, 19u, NO_INPUT, 2u, GPIOA, LL_GPIO_PIN_5 },
	{ 16u, NO_INPUT, 6u, 0u, GPIOE, LL_GPIO_PIN_12 },   /* A2 */
	{ 17u, NO_INPUT, 7u, 0u, GPIOE, LL_GPIO_PIN_13 },   /* A3 */
	{ 18u, NO_INPUT, 8u, 0u, GPIOE, LL_GPIO_PIN_14 },   /* A4 */
	{ 19u, NO_INPUT, 9u, 0u, GPIOE, LL_GPIO_PIN_15 },   /* A5 */
	{ 2u, 9u, NO_INPUT, 0u, GPIOB, LL_GPIO_PIN_0 },
	{ 3u, 5u, NO_INPUT, 0u, GPIOB, LL_GPIO_PIN_1 },
	{ 6u, NO_INPUT, 0u, 0u, GPIOB, LL_GPIO_PIN_2 },
	{ 36u, NO_INPUT, 1u, 0u, GPIOE, LL_GPIO_PIN_7 },
	{ 38u, NO_INPUT, 2u, 0u, GPIOE, LL_GPIO_PIN_8 },
	{ 41u, 3u, NO_INPUT, 0u, GPIOA, LL_GPIO_PIN_6 },
	{ 44u, 0u, NO_INPUT, 0u, GPIOA, LL_GPIO_PIN_0 },
	{ 46u, 1u, NO_INPUT, 0u, GPIOA, LL_GPIO_PIN_1 },
	{ 48u, 14u, NO_INPUT, 0u, GPIOA, LL_GPIO_PIN_2 },
	{ 50u, 10u, NO_INPUT, 0u, GPIOC, LL_GPIO_PIN_0 },
	{ 51u, 11u, NO_INPUT, 0u, GPIOC, LL_GPIO_PIN_1 },
	{ 52u, 12u, NO_INPUT, 0u, GPIOC, LL_GPIO_PIN_2 },
	{ 53u, 13u, NO_INPUT, 0u, GPIOC, LL_GPIO_PIN_3 },
};

/* The pins of a run: one on any converter, or two different pins that ADC1
 * and ADC2 both reach. */
struct sel {
	uint8_t channels;
	bool adc3;              /* one pin, on ADC3 */
	const struct ain *ain[CH_MAX];
};
/* Codes at the converters' rails, which flag a set ACQ_F_CLIPPED. */
#define CODE_LO 0u
#define CODE_HI 4095u

static const struct device *const dma = DEVICE_DT_GET(DT_NODELABEL(gpdma1));

/* Channel c's DAC channel and triangle: A1's half as tall as A0's, so that
 * channels read the wrong way round fail a reader's check. */
static const uint32_t dac_ch[CH_MAX] = { LL_DAC_CHANNEL_1, LL_DAC_CHANNEL_2 };
static const uint32_t tri_ll[CH_MAX] = { LL_DAC_TRIANGLE_AMPLITUDE_1023,
					 LL_DAC_TRIANGLE_AMPLITUDE_511 };
static const uint16_t tri_amp[CH_MAX] = { 1023u, 511u };

/* The amplitudes DAC1's triangle takes, 2^n - 1, and their codes; to 2047,
 * so DAC_BASE plus the amplitude stays inside the DAC's 12 bits. */
static const uint16_t amp_n[] = { 1u, 3u, 7u, 15u, 31u, 63u, 127u, 255u, 511u, 1023u, 2047u };
static const uint32_t amp_ll[] = {
	LL_DAC_TRIANGLE_AMPLITUDE_1,    LL_DAC_TRIANGLE_AMPLITUDE_3,
	LL_DAC_TRIANGLE_AMPLITUDE_7,    LL_DAC_TRIANGLE_AMPLITUDE_15,
	LL_DAC_TRIANGLE_AMPLITUDE_31,   LL_DAC_TRIANGLE_AMPLITUDE_63,
	LL_DAC_TRIANGLE_AMPLITUDE_127,  LL_DAC_TRIANGLE_AMPLITUDE_255,
	LL_DAC_TRIANGLE_AMPLITUDE_511,  LL_DAC_TRIANGLE_AMPLITUDE_1023,
	LL_DAC_TRIANGLE_AMPLITUDE_2047,
};
BUILD_ASSERT(ARRAY_SIZE(amp_n) == ARRAY_SIZE(amp_ll), "one code per amplitude");

/* The test signal as the DAC was last set: by op 5, or by a legacy start,
 * which takes the DAC over as every image before 0.6.14 did. */
static struct {
	uint8_t mask;           /* channels driving: bit 0 A0's, bit 1 A1's */
	bool stepping;          /* TIM7 counting, so the triangle moves */
	uint32_t psc;           /* TIM7's, while stepping */
	uint32_t arr;
	uint16_t amp[CH_MAX];
} dac;

/* How a run uses the converters: ADC1 alone, ADC1 and ADC2 at the same
 * instants on two pins, both on one pin in turn, or ADC3 alone. */
enum { CONV_NONE, CONV_ONE, CONV_PAIR, CONV_TURNS, CONV_THREE };

/* How a run is paced. */
struct pace {
	uint32_t psc;
	uint32_t arr;
	uint32_t smp;          /* LL_ADC_SAMPLINGTIME_* */
	uint8_t conv;          /* CONV_* */
	uint8_t gap;           /* CONV_TURNS: converter cycles from ADC1 to ADC2 */
	uint8_t per_trigger;   /* samples each TIM6 trigger yields */
	uint16_t pair;         /* CONV_TURNS: timer clocks a pair; else 0, HCLK/4 */
	uint16_t dac_lag;      /* TIM7's update after TIM6's, prescaled clocks */
};

/* ADC_CCR's DELAY for 1 to 12 cycles. */
static const uint32_t delay_ll[] = {
	LL_ADC_MULTI_TWOSMP_DELAY_1CYCLE,   LL_ADC_MULTI_TWOSMP_DELAY_2CYCLES,
	LL_ADC_MULTI_TWOSMP_DELAY_3CYCLES,  LL_ADC_MULTI_TWOSMP_DELAY_4CYCLES,
	LL_ADC_MULTI_TWOSMP_DELAY_5CYCLES,  LL_ADC_MULTI_TWOSMP_DELAY_6CYCLES,
	LL_ADC_MULTI_TWOSMP_DELAY_7CYCLES,  LL_ADC_MULTI_TWOSMP_DELAY_8CYCLES,
	LL_ADC_MULTI_TWOSMP_DELAY_9CYCLES,  LL_ADC_MULTI_TWOSMP_DELAY_10CYCLES,
	LL_ADC_MULTI_TWOSMP_DELAY_11CYCLES, LL_ADC_MULTI_TWOSMP_DELAY_12CYCLES,
};

static uint32_t dma_words[2u * HALF_MAX / 4u];
static struct k_sem *main_wake;
static struct k_spinlock lock;
static bool hw_ready;
static uint8_t conv_set;   /* CONV_*, as the converters are now set up */
static uint8_t gap_set;    /* and their gap, for CONV_TURNS */
static uint16_t pair_set;  /* and their clock, as struct pace's pair */
static struct sel run_sel; /* the pins of the last run started */

/* Written by the DMA callback while running; read under `lock`. */
static struct {
	bool running;
	bool both;              /* ADC2 converts too */
	ADC_TypeDef *lead;      /* ADC1, or ADC3 */
	bool owns_dac;          /* a legacy start: TIM7 and the DAC are the run's */
	uint8_t channels;
	uint8_t per_transfer;   /* blocks gathered into one transfer */
	uint16_t half_bytes;
	struct acqf_plan plan;
	uint32_t target;        /* blocks to make, 0 for no limit */
	uint32_t seq;           /* the next block's production number */
	uint64_t t_prev_us;
	uint32_t cyc_hi;        /* cycle counter extended to 64 bits */
	uint32_t cyc_last;
	uint32_t unserviced;    /* callbacks since the main thread's last service */
	struct acq_limits limits;
	struct acq_stats stats;
	uint32_t dma_overruns;  /* halves the DMA wrote over before they were read */
	uint32_t adc_overruns;  /* conversions overwritten before the DMA took them */
	uint32_t dma_errors;
	uint32_t clipped_sets;
} run;

/* Transfer buffers. The callback writes frames into tbuf[tb_w % TBUF_N] and
 * advances tb_w when it is full; those from tb_r up to tb_w are waiting, and
 * the main thread sends tbuf[tb_r % TBUF_N] and then advances tb_r. */
static uint8_t tbuf[TBUF_N][TBUF_BYTES] __aligned(4);
static uint16_t tb_len[TBUF_N];
static uint8_t tb_blocks[TBUF_N];
static uint32_t tb_w;
static uint32_t tb_r;
static uint32_t waiting;      /* blocks written and not yet sent */
static uint32_t q_dropped;    /* blocks made with every buffer waiting */
static uint32_t q_high;       /* the most blocks ever waiting at once */

/* Main thread only. */
static uint32_t sent;            /* blocks in transfers the link accepted */
static uint32_t send_failures;   /* blocks in transfers it refused */

static uint64_t now_us(void)
{
	uint32_t c = k_cycle_get_32();

	if (c < run.cyc_last) {
		run.cyc_hi++;
	}
	run.cyc_last = c;
	return k_cyc_to_us_floor64(((uint64_t)run.cyc_hi << 32) | c);
}

/* One block's frame, at the end of the transfer buffer being filled.
 * Returns true when that buffer is now full. */
static bool put_frame(const uint16_t *src, uint32_t seq, uint32_t interval)
{
	uint32_t b = tb_w % TBUF_N;
	uint8_t *f = &tbuf[b][tb_len[b]];
	k_spinlock_key_t key;
	bool full = false;

	acqf_open(&run.plan, f, seq, run.t_prev_us, interval);
	run.clipped_sets += (uint32_t)acqf_put_u16(&run.plan, f, src, CODE_LO, CODE_HI);
	acqf_seal(&run.plan, f);
	key = k_spin_lock(&lock);
	tb_len[b] += run.plan.frame;
	if (++tb_blocks[b] >= run.per_transfer) {
		tb_w++;
		full = true;
	}
	if (++waiting > q_high) {
		q_high = waiting;
	}
	k_spin_unlock(&lock, key);
	return full;
}

static void dma_cb(const struct device *dev, void *user, uint32_t ch, int status)
{
	struct dma_status st;
	uint32_t half;
	uint32_t interval;
	uint64_t now;
	uint32_t seq;
	bool late = false;
	bool wake = false;

	ARG_UNUSED(user);
	if (status == DMA_STATUS_BLOCK) {
		half = 0u;
	} else if (status == DMA_STATUS_COMPLETE) {
		half = 1u;
	} else {
		run.dma_errors++;
		return;
	}
	if (!run.running) {
		return;
	}
	now = now_us();
	/* The DMA should now be filling the other half. If it is back in this
	 * one, part of this half was overwritten before it could be read. */
	if (dma_get_status(dev, ch, &st) == 0) {
		uint32_t pos = 2u * run.half_bytes - st.pending_length;

		late = (pos / run.half_bytes) % 2u == half;
	}
	if (LL_ADC_IsActiveFlag_OVR(run.lead) != 0u ||
	    (run.both && LL_ADC_IsActiveFlag_OVR(ADC2) != 0u)) {
		LL_ADC_ClearFlag_OVR(run.lead);
		if (run.both) {
			LL_ADC_ClearFlag_OVR(ADC2);
		}
		run.adc_overruns++;
	}
	seq = run.seq++;
	if (late) {
		run.dma_overruns++;
	} else if (acq_judge(run.t_prev_us, now, &run.limits, &run.stats, &interval) == ACQ_OK) {
		if (tb_w - tb_r >= TBUF_N) {
			q_dropped++;
			wake = true;   /* a link that stalls is not a main thread that cannot run */
		} else {
			wake = put_frame((const uint16_t *)((const uint8_t *)dma_words +
							    half * run.half_bytes),
					 seq, interval);
		}
	}
	run.t_prev_us = now;
	/* Only blocks waiting to be sent give the main thread work; with none,
	 * a main thread that has not run is not one that cannot. */
	if (waiting == 0u) {
		run.unserviced = 0u;
	}
	if (++run.unserviced >= UNSERVICED_MAX ||
	    (run.target != 0u && run.seq >= run.target)) {
		LL_TIM_DisableCounter(TIM6);
		if (run.owns_dac) {
			LL_TIM_DisableCounter(TIM7);
			dac.stepping = false;
			run.owns_dac = false;
		}
		run.running = false;
		wake = true;   /* so the main thread sends what is left */
	}
	if (wake) {
		k_sem_give(main_wake);
	}
}

#define SPIN_UNTIL(cond, us)                                                     \
	({                                                                     \
		uint32_t left_ = (us);                                         \
		while (!(cond) && left_ != 0u) {                               \
			k_busy_wait(1);                                        \
			left_--;                                               \
		}                                                              \
		(cond) ? 0 : -ETIMEDOUT;                                       \
	})

/*
 * With its triangle on, a DAC channel outputs DAC_BASE plus a counter that
 * moves only on a TIM7 trigger, so a value written while the timer is stopped
 * is not what the pin shows. Holding turns the triangle and the trigger off,
 * which makes the written value reach the pin at once. A channel not in
 * `mask` (bit 0 A0's, bit 1 A1's) is left off: see dac_mask().
 */
static void dac_hold(uint8_t mask)
{
	for (uint8_t c = 0; c < CH_MAX; c++) {
		LL_DAC_Disable(DAC1, dac_ch[c]);
		LL_DAC_DisableTrigger(DAC1, dac_ch[c]);
		LL_DAC_SetWaveAutoGeneration(DAC1, dac_ch[c], LL_DAC_WAVE_AUTO_GENERATION_NONE);
		if ((mask & (1u << c)) != 0u) {
			LL_DAC_ConvertData12RightAligned(DAC1, dac_ch[c], DAC_BASE);
			LL_DAC_Enable(DAC1, dac_ch[c]);
		}
	}
	k_busy_wait(LL_DAC_DELAY_STARTUP_VOLTAGE_SETTLING_US + 12u);
}

/*
 * Both DAC channels off, their triangle and trigger with them, so neither
 * drives its pin. The pins stay in analog mode, where the chip leaves them
 * at reset and nothing in this image changes them, so the converters still
 * read them. That a channel switched off leaves its pin undriven was
 * checked on the board with image 0.6.14: docs/MEASURED.md, "A0 and A1
 * undriven with the test signal stopped".
 */
static void dac_release(void)
{
	for (uint8_t c = 0; c < CH_MAX; c++) {
		LL_DAC_Disable(DAC1, dac_ch[c]);
		LL_DAC_DisableTrigger(DAC1, dac_ch[c]);
		LL_DAC_SetWaveAutoGeneration(DAC1, dac_ch[c], LL_DAC_WAVE_AUTO_GENERATION_NONE);
	}
}

/* The DAC channels a run with the DAC on drives: A0's always, so a pin
 * wired to A0 can be checked against it, and A1's only when A1 is read. */
static uint8_t dac_mask(const struct sel *s)
{
	uint8_t mask = 1u;

	for (uint8_t c = 0; c < s->channels; c++) {
		if (s->ain[c]->dac == 2u) {
			mask |= 2u;
		}
	}
	return mask;
}

/* Each channel's triangle above DAC_BASE, one step per TIM7 update. */
static void dac_triangle(uint8_t mask)
{
	for (uint8_t c = 0; c < CH_MAX; c++) {
		if ((mask & (1u << c)) == 0u) {
			continue;
		}
		LL_DAC_Disable(DAC1, dac_ch[c]);
		LL_DAC_SetWaveAutoGeneration(DAC1, dac_ch[c],
					     LL_DAC_WAVE_AUTO_GENERATION_TRIANGLE);
		LL_DAC_EnableTrigger(DAC1, dac_ch[c]);
		LL_DAC_Enable(DAC1, dac_ch[c]);
	}
	k_busy_wait(LL_DAC_DELAY_STARTUP_VOLTAGE_SETTLING_US);
}

/* Out of deep power-down, regulated and calibrated, then left off: one
 * channel, 12 bits, 12.5 sampling cycles. */
static int adc_init(ADC_TypeDef *adc, uint32_t channel)
{
	LL_ADC_DisableDeepPowerDown(adc);
	LL_ADC_EnableInternalRegulator(adc);
	k_busy_wait(LL_ADC_DELAY_INTERNAL_REGUL_STAB_US);
	LL_ADC_StartCalibration(adc, LL_ADC_SINGLE_ENDED);
	if (SPIN_UNTIL(LL_ADC_IsCalibrationOnGoing(adc) == 0u, 10000u) != 0) {
		return -ETIMEDOUT;
	}
	k_busy_wait(10);
	LL_ADC_SetResolution(adc, LL_ADC_RESOLUTION_12B);
	LL_ADC_REG_SetSequencerLength(adc, LL_ADC_REG_SEQ_SCAN_DISABLE);
	LL_ADC_REG_SetOverrun(adc, LL_ADC_REG_OVR_DATA_OVERWRITTEN);
	LL_ADC_SetChannelSamplingTime(adc, channel, LL_ADC_SAMPLINGTIME_12CYCLES_5);
	LL_ADC_REG_SetSequencerRanks(adc, LL_ADC_REG_RANK_1, channel);
	return 0;
}

static int adc_on(ADC_TypeDef *adc)
{
	LL_ADC_ClearFlag_ADRDY(adc);
	LL_ADC_Enable(adc);
	return SPIN_UNTIL(LL_ADC_IsActiveFlag_ADRDY(adc) != 0u, 10000u);
}

static int adc_off(ADC_TypeDef *adc)
{
	if (LL_ADC_IsEnabled(adc) == 0u) {
		return 0;
	}
	LL_ADC_Disable(adc);
	return SPIN_UNTIL(LL_ADC_IsEnabled(adc) == 0u, 10000u);
}

/*
 * PLL2's R output set to TURNS_CYCLES * TIM_HZ / pair. R is even, which the
 * converters' 50% duty needs (RM0517, the kernel clock table's note 8), and
 * the smallest even value that keeps the oscillator at or above its minimum.
 * The multiplier is a whole part and 13 bits of fraction, which leaves the
 * clock within five parts in a million of the one asked at every rate this
 * image takes; with a fraction PLL2 dithers its oscillator to make it
 * (RM0517 11.4.5).
 */
static int pll2_set(uint16_t pair)
{
	uint64_t want = (uint64_t)TURNS_CYCLES * TIM_HZ;   /* Hz, times pair */
	uint64_t ref = (uint64_t)PLL2_REF_HZ * pair;
	uint64_t n13;
	uint32_t r = 2u;

	while ((uint64_t)PLL2_VCO_MIN_HZ * pair > want * r) {
		r += 2u;
	}
	n13 = (want * r * PLL2_FRAC_ONE + ref / 2u) / ref;

	LL_RCC_PLL2_Disable();
	if (SPIN_UNTIL(LL_RCC_PLL2_IsReady() == 0u, 1000u) != 0) {
		return -ETIMEDOUT;
	}
	LL_RCC_PLL2_SetSource(LL_RCC_PLL2SOURCE_HSE);
	LL_RCC_PLL2_SetM(PLL2_M);
	LL_RCC_PLL2_SetVCOInputRange(LL_RCC_PLLINPUTRANGE_8_16);
	LL_RCC_PLL2_SetVCOOutputRange(LL_RCC_PLLVCORANGE_WIDE);
	LL_RCC_PLL2_SetN((uint32_t)(n13 / PLL2_FRAC_ONE));
	LL_RCC_PLL2_SetR(r);
	LL_RCC_PLL2FRACN_Disable();
	LL_RCC_PLL2_SetFRACN((uint32_t)(n13 % PLL2_FRAC_ONE));
	if (n13 % PLL2_FRAC_ONE != 0u) {
		LL_RCC_PLL2FRACN_Enable();
	}
	LL_RCC_PLL2R_Enable();
	LL_RCC_PLL2_Enable();
	return SPIN_UNTIL(LL_RCC_PLL2_IsReady() != 0u, 1000u);
}

/*
 * The converters' clock, set with both off: HCLK/4 for a pair of 0, else
 * PLL2's R output undivided. The kernel clock selection, ADCDACSEL in the
 * reset and clock controller, also clocks the DAC, whose triangle steps a
 * fixed count of its own cycles after TIM6's trigger. Paced, the converters
 * sample from that same trigger, and the step's glitch lands in the sample:
 * on 0.6.10, which left the selection on PLL2 after a run that took turns,
 * a paced run's error grew as PLL2's clock fell. So every run that does not
 * take turns puts it back on HCLK, as before 0.6.10. It is also on HCLK
 * while PLL2 is stopped and changed, with the converters synchronous, so
 * neither is ever left without a clock. See docs/notes/mcu/acq_run.md, "The
 * outliers".
 */
static int clock_set(uint16_t pair)
{
	LL_ADC_SetCommonClock(ADC12_COMMON, LL_ADC_CLOCK_SYNC_PCLK_DIV4);
	LL_RCC_SetADCDACClockSource(LL_RCC_ADCDAC_CLKSOURCE_HCLK);
	if (pair == 0u) {
		return 0;
	}
	if (pll2_set(pair) != 0) {
		return -ETIMEDOUT;
	}
	LL_RCC_SetADCDACClockSource(LL_RCC_ADCDAC_CLKSOURCE_PLL2R);
	LL_ADC_SetCommonClock(ADC12_COMMON, LL_ADC_CLOCK_ASYNC_DIV1);
	return 0;
}

static int hw_init(void)
{
	if (!device_is_ready(dma)) {
		return -ENODEV;
	}
	LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_ADC);
	LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_ADC3);
	LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_DAC1);
	LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM6);
	LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM7);

	/* DAC1 channel 1 on PA4 and channel 2 on PA5, both off until a run. */
	LL_DAC_SetHighFrequencyMode(DAC1, LL_DAC_HIGH_FREQ_MODE_ABOVE_160MHZ);
	for (uint8_t c = 0; c < CH_MAX; c++) {
		LL_DAC_Disable(DAC1, dac_ch[c]);
		LL_DAC_SetOutputBuffer(DAC1, dac_ch[c], LL_DAC_OUTPUT_BUFFER_ENABLE);
		LL_DAC_SetOutputConnection(DAC1, dac_ch[c], LL_DAC_OUTPUT_CONNECT_GPIO);
		LL_DAC_SetTriggerSource(DAC1, dac_ch[c], LL_DAC_TRIG_EXT_TIM7_TRGO);
		LL_DAC_SetWaveTriangleAmplitude(DAC1, dac_ch[c], tri_ll[c]);
	}

	/* ADC1 on PA4 (channel 18) and ADC2 on PA5 (channel 19), from HCLK/4,
	 * until a run asks for other pins; ADC3, with a clock of its own, from
	 * HCLK/4 too. Each clock is set with its converters off. Input 0 reaches
	 * its pin only through a switch in the option register, which ST's LL
	 * says must be on when input 0 is used; it is set once, here. */
	LL_ADC_SetCommonClock(ADC12_COMMON, LL_ADC_CLOCK_SYNC_PCLK_DIV4);
	LL_ADC_SetCommonClock(ADC3_COMMON, LL_ADC_CLOCK_SYNC_PCLK_DIV4);
	LL_ADC_EnableChannel0_GPIO(ADC1);
	LL_ADC_EnableChannel0_GPIO(ADC3);
	if (adc_init(ADC1, LL_ADC_CHANNEL_18) != 0 || adc_init(ADC2, LL_ADC_CHANNEL_19) != 0 ||
	    adc_init(ADC3, LL_ADC_CHANNEL_6) != 0) {
		return -ETIMEDOUT;
	}
	conv_set = CONV_NONE;
	pair_set = 0u;
	return 0;
}

/* A run's pace at `rate`, or -EINVAL for one the converters cannot take.
 * ADC3 has no partner, so a pin only it reaches stops at one converter's
 * rate. */
static int pace_for(const struct sel *s, uint32_t rate, struct pace *p)
{
	uint8_t channels = s->channels;
	uint32_t div = (TIM_HZ + rate / 2u) / rate;   /* timer clocks a sample */
	uint32_t smp_tck = 26u;                       /* 6.5 cycles at HCLK/4 */
	uint32_t lag;

	p->conv = s->adc3 ? CONV_THREE : channels == 2u ? CONV_PAIR : CONV_ONE;
	p->gap = 0u;
	p->per_trigger = 1u;
	p->pair = 0u;
	if (div >= CONV_LONG) {
		p->smp = LL_ADC_SAMPLINGTIME_12CYCLES_5;
		smp_tck = 50u;
	} else if (div >= CONV_SHORT) {
		p->smp = LL_ADC_SAMPLINGTIME_6CYCLES_5;
	} else if (channels == 1u && !s->adc3) {
		/* One trigger a pair, which starts the run, and one step of the
		 * triangle; the clock this pair implies paces the samples, which
		 * run freely against the steps. */
		div = (2u * TIM_HZ + rate / 2u) / rate;
		if ((uint64_t)TURNS_CYCLES * TIM_HZ > (uint64_t)ADC_KER_MAX_HZ * div) {
			return -EINVAL;
		}
		p->smp = LL_ADC_SAMPLINGTIME_6CYCLES_5;
		p->conv = CONV_TURNS;
		p->gap = GAP_TURNS;
		p->per_trigger = 2u;
		p->pair = (uint16_t)div;
	} else {
		return -EINVAL;
	}
	p->psc = (div - 1u) / 65536u;
	p->arr = div / (p->psc + 1u) - 1u;
	lag = ADC_LAT_TCK + smp_tck + STEP_MARGIN_TCK - DAC_LAT_TCK;
	p->dac_lag = (uint16_t)((lag + p->psc) / (p->psc + 1u));
	return 0;
}
BUILD_ASSERT(ADC_LAT_TCK + 26u + STEP_MARGIN_TCK - DAC_LAT_TCK < CONV_SHORT &&
	     ADC_LAT_TCK + 50u + STEP_MARGIN_TCK - DAC_LAT_TCK < CONV_LONG,
	     "the DAC's step falls inside the sample's period");

/* The converters set up for a run's pace and pins. The dual mode, the gap
 * and the clock can only be written with the converters off; the channel
 * and its sampling time, between conversions. In both dual modes ADC2
 * converts on ADC1's trigger. Each pin is put in analog mode, where the gpio
 * verb leaves a released pin and the chip leaves it at reset. */
static int configure(const struct pace *p, const struct sel *s)
{
	uint32_t ch1 = __LL_ADC_DECIMAL_NB_TO_CHANNEL(s->adc3 ? s->ain[0]->adc3
							       : s->ain[0]->adc12);
	uint32_t ch2 = s->channels == 2u ? __LL_ADC_DECIMAL_NB_TO_CHANNEL(s->ain[1]->adc12)
					 : ch1;

	for (uint8_t c = 0; c < s->channels; c++) {
		LL_GPIO_SetPinPull(s->ain[c]->port, s->ain[c]->pin, LL_GPIO_PULL_NO);
		LL_GPIO_SetPinMode(s->ain[c]->port, s->ain[c]->pin, LL_GPIO_MODE_ANALOG);
	}
	if (p->conv != conv_set || p->gap != gap_set || p->pair != pair_set) {
		conv_set = CONV_NONE;
		if (adc_off(ADC1) != 0 || adc_off(ADC2) != 0 || adc_off(ADC3) != 0) {
			return -ETIMEDOUT;
		}
		if (clock_set(p->pair) != 0) {
			pair_set = 0u;
			return -ETIMEDOUT;
		}
		pair_set = p->pair;
		LL_ADC_SetMultimode(ADC12_COMMON,
				    p->conv == CONV_PAIR    ? LL_ADC_MULTI_DUAL_REG_SIMULT
				    : p->conv == CONV_TURNS ? LL_ADC_MULTI_DUAL_REG_INTERL
							    : LL_ADC_MULTI_INDEPENDENT);
		if (p->conv == CONV_TURNS) {
			LL_ADC_SetMultiTwoSamplingDelay(ADC12_COMMON,
							delay_ll[p->gap - GAP_FIXED - 1u]);
		}
		if (p->conv == CONV_THREE ? adc_on(ADC3) != 0
		    : adc_on(ADC1) != 0 || (p->conv != CONV_ONE && adc_on(ADC2) != 0)) {
			return -ETIMEDOUT;
		}
		conv_set = p->conv;
		gap_set = p->gap;
	}
	if (p->conv == CONV_THREE) {
		LL_ADC_REG_SetSequencerRanks(ADC3, LL_ADC_REG_RANK_1, ch1);
		LL_ADC_SetChannelSamplingTime(ADC3, ch1, p->smp);
		return 0;
	}
	LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, ch1);
	LL_ADC_REG_SetSequencerRanks(ADC2, LL_ADC_REG_RANK_1, ch2);
	LL_ADC_SetChannelSamplingTime(ADC1, ch1, p->smp);
	LL_ADC_SetChannelSamplingTime(ADC2, ch2, p->smp);
	return 0;
}

/* Each channel's pin read once from software: in the legacy start, with the
 * DAC held at DAC_BASE, the loopback check a reader compares against before
 * trusting the stream; in a collect, with the DAC left as it is. In either dual mode ADC1's start converts both, and ADC2's
 * result is read even when it is not reported, so no stale end of
 * conversion pairs it with the run's first. */
static int probe(const struct pace *p, const struct sel *s, uint16_t *out)
{
	bool both = p->conv == CONV_PAIR || p->conv == CONV_TURNS;
	ADC_TypeDef *lead = p->conv == CONV_THREE ? ADC3 : ADC1;
	uint16_t second;

	if (lead == ADC1) {
		LL_ADC_SetMultiDMATransfer(ADC12_COMMON, LL_ADC_MULTI_REG_DMA_EACH_ADC);
	}
	LL_ADC_REG_SetDMATransfer(lead, LL_ADC_REG_DMA_TRANSFER_NONE);
	LL_ADC_REG_SetTriggerSource(lead, LL_ADC_REG_TRIG_SOFTWARE);
	LL_ADC_ClearFlag_EOC(lead);
	LL_ADC_ClearFlag_EOC(ADC2);
	LL_ADC_REG_StartConversion(lead);
	if (SPIN_UNTIL(LL_ADC_IsActiveFlag_EOC(lead) != 0u, 1000u) != 0 ||
	    (both && SPIN_UNTIL(LL_ADC_IsActiveFlag_EOC(ADC2) != 0u, 1000u) != 0)) {
		return -ETIMEDOUT;
	}
	out[0] = (uint16_t)LL_ADC_REG_ReadConversionData32(lead);
	if (both) {
		second = (uint16_t)LL_ADC_REG_ReadConversionData32(ADC2);
		if (s->channels == 2u) {
			out[1] = second;
		}
	}
	return 0;
}

static void stop(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	run.running = false;
	k_spin_unlock(&lock, key);
	LL_TIM_DisableCounter(TIM6);
	/* A collect leaves TIM7, and the test signal it steps, to op 5. A legacy
	 * run gives the DAC up here: until 0.6.14 was first flashed it kept the
	 * claim after it ended, so the next collect's stop turned op 5's TIM7
	 * off (tools/linkgaps.py, vq-test-signal). */
	if (run.owns_dac) {
		LL_TIM_DisableCounter(TIM7);
		dac.stepping = false;
		run.owns_dac = false;
	}
	ADC_TypeDef *const adcs[] = { ADC1, ADC2, ADC3 };

	for (size_t i = 0; i < ARRAY_SIZE(adcs); i++) {
		if (LL_ADC_REG_IsConversionOngoing(adcs[i]) != 0u) {
			LL_ADC_REG_StopConversion(adcs[i]);
			(void)SPIN_UNTIL(LL_ADC_REG_IsConversionOngoing(adcs[i]) == 0u, 1000u);
		}
		/* Back to one conversion a trigger, which the probe relies on. */
		LL_ADC_REG_SetContinuousMode(adcs[i], LL_ADC_REG_CONV_SINGLE);
	}
	(void)dma_stop(dma, DMA_CHANNEL);
	if (main_wake != NULL) {
		k_sem_give(main_wake);   /* so what is left is sent */
	}
}

/* The sets in each block of a run at `rate`; even, so each half of the DMA
 * buffer starts on a word. */
static uint16_t sets_for(uint8_t channels, uint32_t rate)
{
	uint32_t most = acqf_max_sets(channels, 2u);
	uint32_t n = rate / BLOCKS_HZ;

	if (n > most) {
		n = most;
	}
	if (n < SETS_MIN) {
		n = SETS_MIN;
	}
	return (uint16_t)(n & ~1u);
}

/* A run on `s` at pace `p`. legacy: the run takes TIM7 and the DAC and
 * steps the triangle on A0 (and A1) behind TIM6, as before 0.6.14;
 * otherwise, a collect, it leaves both alone. */
static int start(const struct sel *s, uint16_t sets, const struct pace *p, uint32_t blocks,
		 bool legacy)
{
	uint8_t channels = s->channels;
	bool both = p->conv == CONV_PAIR || p->conv == CONV_TURNS;
	ADC_TypeDef *lead = p->conv == CONV_THREE ? ADC3 : ADC1;
	uint32_t half = (uint32_t)sets * channels * 2u;
	uint32_t word = both ? 4u : 2u;
	struct dma_block_config blk = {
		.source_address = both ? (uint32_t)&ADC12_COMMON->CDR : (uint32_t)&lead->DR,
		.dest_address = (uint32_t)dma_words,
		.block_size = 2u * half,
		.source_addr_adj = DMA_ADDR_ADJ_NO_CHANGE,
		.dest_addr_adj = DMA_ADDR_ADJ_INCREMENT,
		/* Zephyr's GPDMA driver (dma_stm32u5.c) builds its circular
		 * linked list, and enables the half-transfer interrupt, only
		 * when this is set; .cyclic below is read by its HAL path. */
		.source_reload_en = 1,
		.dest_reload_en = 1,
	};
	struct dma_config cfg = {
		.dma_slot = lead == ADC3 ? LL_GPDMA1_REQUEST_ADC3 : LL_GPDMA1_REQUEST_ADC1,
		.channel_direction = PERIPHERAL_TO_MEMORY,
		.cyclic = 1,
		.source_data_size = word,
		.dest_data_size = word,
		.source_burst_length = word,   /* bytes: one beat */
		.dest_burst_length = word,
		.block_count = 1,
		.head_block = &blk,
		.dma_callback = dma_cb,
	};
	uint64_t span_us = (uint64_t)sets * (p->psc + 1u) * (p->arr + 1u) * 1000000u /
			   ((uint64_t)TIM_HZ * p->per_trigger);
	uint32_t per;
	k_spinlock_key_t key;
	int err;

	memset(&run, 0, sizeof(run));
	if (half > HALF_MAX ||
	    acqf_plan(&run.plan, ACQ_RUN_STREAM, channels, 2u, 1u, sets) != ACQ_OK) {
		return -EINVAL;
	}
	run.channels = channels;
	run.both = both;
	run.lead = lead;
	run.owns_dac = legacy;
	run.half_bytes = (uint16_t)half;
	run.target = blocks;
	run.limits.min_interval_us = (uint32_t)(span_us * 3u / 4u);
	run.limits.max_interval_us = (uint32_t)(span_us * 5u / 4u + 1u);
	per = span_us >= BATCH_US ? 1u : (uint32_t)(BATCH_US / (span_us + 1u));
	if (per > TBUF_BYTES / run.plan.frame) {
		per = TBUF_BYTES / run.plan.frame;
	}
	run.per_transfer = (uint8_t)(per < 1u ? 1u : per);
	memset(tb_len, 0, sizeof(tb_len));
	memset(tb_blocks, 0, sizeof(tb_blocks));
	tb_w = 0;
	tb_r = 0;
	waiting = 0;
	q_dropped = 0;
	q_high = 0;
	sent = 0;
	send_failures = 0;

	/* TIM6 and TIM7 alike, each with its prescaler loaded and no trigger
	 * out. TIM7's counter starts dac_lag short of a period, so it updates
	 * dac_lag after each of TIM6's, and once before TIM6's first: a step
	 * before the first sample, which a reader's fit of the triangle's phase
	 * takes in. */
	LL_TIM_DisableCounter(TIM6);
	LL_TIM_SetPrescaler(TIM6, p->psc);
	LL_TIM_SetAutoReload(TIM6, p->arr);
	LL_TIM_SetTriggerOutput(TIM6, LL_TIM_TRGO_RESET);
	LL_TIM_GenerateEvent_UPDATE(TIM6);
	LL_TIM_SetTriggerOutput(TIM6, LL_TIM_TRGO_UPDATE);
	if (legacy) {
		LL_TIM_DisableCounter(TIM7);
		LL_TIM_SetPrescaler(TIM7, p->psc);
		LL_TIM_SetAutoReload(TIM7, p->arr);
		LL_TIM_SetTriggerOutput(TIM7, LL_TIM_TRGO_RESET);
		LL_TIM_GenerateEvent_UPDATE(TIM7);
		LL_TIM_SetCounter(TIM7, p->arr + 1u - p->dac_lag);
		LL_TIM_SetTriggerOutput(TIM7, LL_TIM_TRGO_UPDATE);
	}

	err = dma_config(dma, DMA_CHANNEL, &cfg);
	if (err == 0) {
		err = dma_start(dma, DMA_CHANNEL);
	}
	if (err != 0) {
		return err;
	}
	/* Both converters: one request per pair, the common data register
	 * holding ADC1's result in its low half and ADC2's in its high half.
	 * Taking turns, ADC1's is the earlier, so the words hold PA4's samples
	 * in the order they were taken. */
	if (both) {
		LL_ADC_SetMultiDMATransfer(ADC12_COMMON, LL_ADC_MULTI_REG_DMA_UNLMT_RES12_10B);
	} else {
		LL_ADC_REG_SetDMATransfer(lead, LL_ADC_REG_DMA_TRANSFER_UNLIMITED);
	}
	/* Taking turns, a trigger that comes while ADC2 is still converting is
	 * ignored (RM0517 30.4.18), and triggered pairs were no faster than one
	 * converter. So the pair runs continuously from TIM6's first trigger,
	 * each converter starting again as its conversion ends: two samples
	 * every TURNS_CYCLES cycles of PLL2's clock, which configure() set for
	 * the rate asked. See docs/notes/mcu/acq_run.md, "Two converters on one
	 * pin". */
	if (p->conv == CONV_TURNS) {
		LL_ADC_REG_SetContinuousMode(ADC1, LL_ADC_REG_CONV_CONTINUOUS);
		LL_ADC_REG_SetContinuousMode(ADC2, LL_ADC_REG_CONV_CONTINUOUS);
	}
	/* ST's HAL gives one trigger table for every converter of this part,
	 * ADC3's included, with TIM6's update among them. */
	LL_ADC_REG_SetTriggerSource(lead, LL_ADC_REG_TRIG_EXT_TIM6_TRGO);
	LL_ADC_REG_SetTriggerEdge(lead, LL_ADC_REG_TRIG_EXT_RISING);
	LL_ADC_ClearFlag_OVR(lead);
	LL_ADC_ClearFlag_OVR(ADC2);
	LL_ADC_ClearFlag_EOC(lead);
	LL_ADC_ClearFlag_EOC(ADC2);
	LL_ADC_REG_StartConversion(lead);   /* armed: waits for TIM6 */
	if (legacy) {
		uint8_t mask = dac_mask(s);

		for (uint8_t c = 0; c < CH_MAX; c++) {
			dac.amp[c] = (mask & (1u << c)) != 0u ? tri_amp[c] : 0u;
		}
		dac_triangle(mask);
		dac.mask = mask;
		dac.stepping = true;
		dac.psc = p->psc;
		dac.arr = p->arr;
	}

	key = k_spin_lock(&lock);
	run.cyc_last = k_cycle_get_32();
	run.t_prev_us = k_cyc_to_us_floor64(run.cyc_last);
	run.running = true;
	/* TIM7 second, a few clocks after TIM6, which only adds to its lag;
	 * under the lock so nothing comes between them. */
	LL_TIM_EnableCounter(TIM6);
	if (legacy) {
		LL_TIM_EnableCounter(TIM7);
	}
	k_spin_unlock(&lock, key);
	return 0;
}

/*
 * Op 5: the test signal on its own, from image 0.6.14. A triangle above
 * DAC_BASE on each DAC channel in `mask`, bit 0 A0's and bit 1 A1's, of
 * amplitude amp[c], one step per TIM7 update at `rate`; mask 0 stops TIM7
 * and turns both channels off. Refused while a legacy run holds the DAC.
 * See docs/notes/mcu/acq_run.md, "The test signal on its own".
 */
static int dac_set(uint8_t mask, uint32_t rate, const uint16_t *amp)
{
	uint32_t div;
	uint32_t code[CH_MAX] = { 0 };

	if (run.running && run.owns_dac) {
		return -EBUSY;
	}
	LL_TIM_DisableCounter(TIM7);
	dac_release();
	memset(&dac, 0, sizeof(dac));
	if (mask == 0u) {
		return 0;
	}
	for (uint8_t c = 0; c < CH_MAX; c++) {
		if ((mask & (1u << c)) == 0u) {
			continue;
		}
		code[c] = UINT32_MAX;
		for (size_t i = 0; i < ARRAY_SIZE(amp_n); i++) {
			if (amp_n[i] == amp[c]) {
				code[c] = amp_ll[i];
			}
		}
		if (code[c] == UINT32_MAX) {
			return -EINVAL;
		}
	}
	div = (TIM_HZ + rate / 2u) / rate;
	if (rate < MIN_RATE_HZ || div < CONV_SHORT) {
		return -EINVAL;
	}
	dac.psc = (div - 1u) / 65536u;
	dac.arr = div / (dac.psc + 1u) - 1u;
	LL_TIM_SetPrescaler(TIM7, dac.psc);
	LL_TIM_SetAutoReload(TIM7, dac.arr);
	LL_TIM_SetTriggerOutput(TIM7, LL_TIM_TRGO_RESET);
	LL_TIM_GenerateEvent_UPDATE(TIM7);
	LL_TIM_SetTriggerOutput(TIM7, LL_TIM_TRGO_UPDATE);
	for (uint8_t c = 0; c < CH_MAX; c++) {
		if ((mask & (1u << c)) != 0u) {
			LL_DAC_SetWaveTriangleAmplitude(DAC1, dac_ch[c], code[c]);
			dac.amp[c] = amp[c];
		}
	}
	dac_hold(mask);
	dac_triangle(mask);
	dac.mask = mask;
	dac.stepping = true;
	LL_TIM_EnableCounter(TIM7);
	return 0;
}

bool acq_run_uses_pin(uint8_t number)
{
	if (!run.running) {
		return false;
	}
	for (uint8_t c = 0; c < run_sel.channels; c++) {
		if (run_sel.ain[c]->number == number) {
			return true;
		}
	}
	return false;
}

/* The pins numbered in `numbers` as a selection, or -EINVAL with *bad the
 * pin refused: one pin any converter reaches, or two different pins that
 * ADC1 and ADC2 both reach. */
static int choose_pins(const uint8_t *numbers, uint8_t channels, struct sel *s, uint8_t *bad)
{
	s->channels = channels;
	for (uint8_t c = 0; c < channels; c++) {
		s->ain[c] = NULL;
		for (size_t i = 0; i < ARRAY_SIZE(ains); i++) {
			if (ains[i].number == numbers[c]) {
				s->ain[c] = &ains[i];
			}
		}
		*bad = numbers[c];
		if (s->ain[c] == NULL || (channels == 2u && s->ain[c]->adc12 == NO_INPUT)) {
			return -EINVAL;
		}
	}
	if (channels == 2u && s->ain[0] == s->ain[1]) {
		return -EINVAL;
	}
	s->adc3 = s->ain[0]->adc12 == NO_INPUT;
	return 0;
}

int acq_run_init(struct k_sem *wake)
{
	main_wake = wake;
	return 0;
}

/*
 * One transfer per call, then back to the main loop, which reads requests in
 * between: draining every buffer here never returns when blocks are made
 * faster than USB takes them. The send does not wait for the link; when it
 * is busy, the end of the transfer in flight wakes the main loop. See
 * docs/notes/mcu/acq_run.md, "Why one transfer per main-loop pass".
 */
void acq_run_service(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	uint32_t b = tb_r % TBUF_N;
	uint16_t len;
	uint8_t blocks;
	bool more;
	int err;

	run.unserviced = 0u;
	if (tb_r == tb_w && !run.running && tb_len[b] != 0u) {
		tb_w++;   /* the run is over: send what the last buffer holds */
	}
	len = tb_len[b];
	blocks = tb_blocks[b];
	more = tb_r != tb_w;
	k_spin_unlock(&lock, key);
	if (!more) {
		return;
	}
	err = usb_link_send(tbuf[b], len, K_NO_WAIT);
	if (err == -EAGAIN) {
		return;
	}
	if (err == 0) {
		sent += blocks;
	} else {
		send_failures += blocks;
	}
	key = k_spin_lock(&lock);
	tb_len[b] = 0u;
	tb_blocks[b] = 0u;
	tb_r++;
	waiting -= blocks;
	more = tb_r != tb_w;
	k_spin_unlock(&lock, key);
	if (more) {
		k_sem_give(main_wake);
	}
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

static void put_le16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

/* A refusal: the status, and the reason as text in the reply. */
static uint8_t refuse(uint8_t status, uint8_t *out, size_t out_cap, size_t *out_len,
		      const char *why, unsigned int number)
{
	int n = snprintf((char *)out, out_cap, "pin %u %s", number, why);

	*out_len = (n > 0 && (size_t)n < out_cap) ? (size_t)n : 0u;
	return status;
}

/* The start reply's common part, the same for the legacy start and a
 * collect: tim_hz(4) prescaler(4) reload(4) sets(2) a0_at_base(2)
 * dac_base(2) channels(1) layout(1), then per channel at_base(2)
 * triangle_amplitude(2), then per_trigger(1). Returns its length. */
static size_t start_reply(uint8_t *out, const struct pace *p, const struct sel *s,
			  uint16_t sets, const uint16_t *at_base, uint16_t base,
			  const uint16_t *amp)
{
	put_le32(&out[0], TIM_HZ);
	put_le32(&out[4], p->psc);
	put_le32(&out[8], p->arr);
	put_le16(&out[12], sets);
	put_le16(&out[14], at_base[0]);
	put_le16(&out[16], base);
	out[18] = s->channels;
	out[19] = run.plan.layout;
	for (uint8_t c = 0; c < s->channels; c++) {
		put_le16(&out[20u + 4u * c], at_base[c]);
		put_le16(&out[22u + 4u * c], amp[c]);
	}
	out[20u + 4u * s->channels] = p->per_trigger;
	return 21u + 4u * s->channels;
}

/* The DAC's state: mask(1) stepping(1) tim_hz(4) prescaler(4) reload(4)
 * base(2) then A0's and A1's amplitudes (2 each): 20 bytes. */
static size_t dac_reply(uint8_t *out)
{
	out[0] = dac.mask;
	out[1] = dac.stepping ? 1u : 0u;
	put_le32(&out[2], TIM_HZ);
	put_le32(&out[6], dac.psc);
	put_le32(&out[10], dac.arr);
	put_le16(&out[14], dac.mask != 0u ? DAC_BASE : 0u);
	put_le16(&out[16], dac.amp[0]);
	put_le16(&out[18], dac.amp[1]);
	return 20u;
}

/*
 * acq: op(1), then
 *   op 1 start, the legacy form: rate_hz(4) blocks(4, 0 for no limit)
 *     [channels(1)], on A0 (and A1), the run driving the DAC's triangle
 *     on them. Reply: start_reply().
 *   op 4 collect: rate_hz(4) blocks(4) channels(1) pins(1 a channel,
 *     Arduino numbers). Leaves the DAC alone. Reply: start_reply(), a
 *     channel's amplitude nonzero only while op 5's triangle steps on its
 *     pin, then pins(channels), then dac_reply().
 *   op 5 test signal: none for its state; mask(1), 0, to stop it; or
 *     mask(1) rate_hz(4) then A0's and A1's amplitude(2). Reply: dac_reply().
 *   op 0 stop, op 2 status, op 3 release (stop, the test signal stopped and
 *     the DAC off): none. Reply: running(1), then twelve u32: made, sent,
 *     dropped with every buffer waiting, rejected, DMA overruns, ADC
 *     overruns, send failures, DMA errors, clipped sets, gap_us (low 32
 *     bits), blocks numbered, the most blocks ever waiting.
 * Ops 3, 4 and 5 are from 0.6.14. See docs/PROTOCOL.md and
 * docs/notes/mcu/acq_run.md, "The verb".
 */
uint8_t acq_run_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	*out_len = 0;
	if (args_len < 1u || out_cap < 64u) {
		return LINKV_S_BAD_ARGS;
	}
	if (!hw_ready) {
		if (hw_init() != 0) {
			return LINKV_S_FAILED;
		}
		hw_ready = true;
	}
	if (args[0] == 1u || args[0] == 4u) {
		static const uint8_t legacy_pins[CH_MAX] = { PIN_A0, PIN_A1 };
		bool legacy = args[0] == 1u;
		uint16_t at_base[CH_MAX] = { 0 };
		uint16_t amp[CH_MAX] = { 0 };
		uint8_t channels = 1u;
		uint8_t bad = 0u;
		struct pace pace;
		struct sel s;
		uint16_t sets;
		uint32_t rate;

		if (legacy ? (args_len != 9u && args_len != 10u)
			   : (args_len < 11u || args_len != 10u + args[9])) {
			return LINKV_S_BAD_ARGS;
		}
		if (args_len >= 10u) {
			channels = args[9];
		}
		rate = get_le32(&args[1]);
		if (channels < 1u || channels > CH_MAX) {
			return LINKV_S_BAD_ARGS;
		}
		if (choose_pins(legacy ? legacy_pins : &args[10], channels, &s, &bad) != 0) {
			return refuse(LINKV_S_BAD_ARGS, out, out_cap, out_len,
				      channels == 2u ? "cannot pair with the other: two pins must "
						       "differ and both reach ADC1 and ADC2"
						     : "is not an analog input this image samples",
				      bad);
		}
		for (uint8_t c = 0; c < channels; c++) {
			if (!gpio_verb_released(s.ain[c]->number)) {
				return refuse(LINKV_S_FAILED, out, out_cap, out_len,
					      "is held by the gpio verb; release it first",
					      s.ain[c]->number);
			}
		}
		if (rate < MIN_RATE_HZ || pace_for(&s, rate, &pace) != 0) {
			return refuse(LINKV_S_BAD_ARGS, out, out_cap, out_len,
				      "cannot be sampled at that rate by the converters that "
				      "reach it", s.ain[0]->number);
		}
		if (!legacy && run.running && run.owns_dac) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      "is not free: a legacy run holds the DAC; stop it first",
				      s.ain[0]->number);
		}
		stop();
		if (legacy) {
			/* The legacy run takes the DAC over, as before 0.6.14. */
			LL_TIM_DisableCounter(TIM7);
			dac_release();
			memset(&dac, 0, sizeof(dac));
			for (uint8_t c = 0; c < CH_MAX; c++) {
				LL_DAC_SetWaveTriangleAmplitude(DAC1, dac_ch[c], tri_ll[c]);
			}
			dac_hold(dac_mask(&s));
		}
		sets = sets_for(channels, rate);
		run_sel = s;
		if (configure(&pace, &s) != 0 || probe(&pace, &s, at_base) != 0 ||
		    start(&s, sets, &pace, get_le32(&args[5]), legacy) != 0) {
			return LINKV_S_FAILED;
		}
		for (uint8_t c = 0; c < channels; c++) {
			uint8_t d = s.ain[c]->dac;

			if (d != 0u && dac.stepping && (dac.mask & (1u << (d - 1u))) != 0u) {
				amp[c] = dac.amp[d - 1u];
			}
		}
		*out_len = start_reply(out, &pace, &s, sets, at_base,
				       dac.stepping ? DAC_BASE : 0u, amp);
		if (legacy) {
			return LINKV_S_OK;   /* the reply 0.6.13 gave */
		}
		for (uint8_t c = 0; c < channels; c++) {
			out[(*out_len)++] = s.ain[c]->number;
		}
		*out_len += dac_reply(&out[*out_len]);
		return LINKV_S_OK;
	}
	if (args[0] == 5u) {
		uint16_t amp[CH_MAX] = { 0 };
		int err = 0;

		if (args_len == 2u && args[1] == 0u) {
			err = dac_set(0u, 0u, amp);
		} else if (args_len == 6u + 2u * CH_MAX && args[1] != 0u && args[1] <= 3u) {
			for (uint8_t c = 0; c < CH_MAX; c++) {
				amp[c] = (uint16_t)(args[6u + 2u * c] | (args[7u + 2u * c] << 8));
			}
			err = dac_set(args[1], get_le32(&args[2]), amp);
		} else if (args_len != 1u) {
			return LINKV_S_BAD_ARGS;
		}
		if (err == -EBUSY) {
			return refuse(LINKV_S_FAILED, out, out_cap, out_len,
				      "and A1's DAC are held by a legacy run; stop it first",
				      PIN_A0);
		}
		if (err != 0) {
			return LINKV_S_BAD_ARGS;
		}
		*out_len = dac_reply(out);
		return LINKV_S_OK;
	}
	if ((args[0] == 0u || args[0] == 2u || args[0] == 3u) && args_len == 1u) {
		uint32_t v[12];
		k_spinlock_key_t key;

		if (args[0] != 2u) {
			stop();
		}
		if (args[0] == 3u) {
			LL_TIM_DisableCounter(TIM7);
			dac_release();
			memset(&dac, 0, sizeof(dac));
		}
		key = k_spin_lock(&lock);
		out[0] = run.running ? 1u : 0u;
		v[0] = run.stats.blocks;
		v[2] = q_dropped;
		v[3] = run.stats.rejected;
		v[4] = run.dma_overruns;
		v[5] = run.adc_overruns;
		v[7] = run.dma_errors;
		v[8] = run.clipped_sets;
		v[9] = (uint32_t)run.stats.gap_us;
		v[10] = run.seq;
		v[11] = q_high;
		k_spin_unlock(&lock, key);
		v[1] = sent;
		v[6] = send_failures;
		for (size_t i = 0; i < ARRAY_SIZE(v); i++) {
			put_le32(&out[1u + 4u * i], v[i]);
		}
		*out_len = 49u;
		return LINKV_S_OK;
	}
	return LINKV_S_BAD_ARGS;
}

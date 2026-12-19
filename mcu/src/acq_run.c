/*
 * The MCU's analog-to-digital converter through the acq seam (Phase 6).
 *
 * SPDX-License-Identifier: MIT
 *
 * TIM6 triggers the analog-to-digital converter (ADC) ADC1 on PA4 and steps
 * a triangle from the digital-to-analog converter (DAC) DAC1 on the same
 * pin. The general-purpose direct memory access (GPDMA) controller copies
 * each result into a two-half circular buffer; at each half the callback
 * closes one acq block, timed by the cycle counter (shared/acq.h, invariant
 * 1), and queues it without waiting, dropping and counting it when the queue
 * is full (invariant 4). Every block is numbered when it is made. The main
 * thread sends up to 4096 bytes of queued blocks per USB transfer. The timer,
 * ADC and DAC use ST's low-layer (LL) helpers; the transfers use Zephyr's
 * GPDMA driver. See docs/notes/mcu/acq_run.md, "The signal path".
 */

#include "acq_run.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/dma.h>
#include <zephyr/spinlock.h>

#include <stm32_ll_adc.h>
#include <stm32_ll_bus.h>
#include <stm32_ll_dac.h>
#include <stm32_ll_dma.h>
#include <stm32_ll_tim.h>

#include "acq.h"
#include "linkframe.h"
#include "linkstream.h"
#include "linkverb.h"
#include "usb_link.h"

/* One channel, so a block holds ACQ_SETS_FOR(1) sets: one block per half. */
#define SETS ACQ_SETS_FOR(1u)

/* TIM6 counts APB1's timer clock: the bus clock, doubled when APB1 is
 * divided. Every block's measured interval checks this against the cycle
 * counter. */
#define RCC_HZ   DT_PROP(DT_NODELABEL(rcc), clock_frequency)
#define APB1_DIV DT_PROP(DT_NODELABEL(rcc), apb1_prescaler)
#define TIM_HZ   (APB1_DIV == 1 ? RCC_HZ : 2u * (RCC_HZ / APB1_DIV))

/* The converter could take 2.4 million samples a second: 12.5 sampling
 * cycles plus 12.5 to convert, at HCLK/4 = 60 MHz. The processor cannot. At
 * 2.4 MHz the DMA callback left the main thread no time, so the request to
 * stop was never read and only a reset ended the run; at 1.2 MHz the
 * callback missed halves. 800 kHz is the fastest rate measured with neither
 * (docs/MEASURED.md, Phase 6). */
#define MAX_RATE_HZ 800000u
/* Slow enough that a block takes seconds; fast enough to stay well inside
 * one wrap of the 32-bit cycle counter. */
#define MIN_RATE_HZ 10u

#define DMA_CHANNEL 7u
#define SEND_WAIT K_MSEC(100)
#define DAC_BASE 1536u

static const struct device *const dma = DEVICE_DT_GET(DT_NODELABEL(gpdma1));

static uint16_t dma_buf[2u * SETS] __aligned(4);
static struct k_sem *main_wake;
static struct k_spinlock lock;
static bool hw_ready;

/* Written by the DMA callback while running; read under `lock`. */
static struct {
	bool running;
	uint32_t target;        /* blocks to make, 0 for no limit */
	uint32_t seq;           /* the next block's production number */
	uint64_t t_prev_us;
	uint32_t cyc_hi;        /* cycle counter extended to 64 bits */
	uint32_t cyc_last;
	struct acq_limits limits;
	struct acq_stats stats;
	uint32_t dma_overruns;  /* halves the DMA wrote over before they were read */
	uint32_t adc_overruns;  /* conversions the ADC overwrote before the DMA took them */
	uint32_t dma_errors;
	uint32_t clipped_sets;
} run;

static struct acq_block work;

/* Encoded blocks waiting to be sent. The DMA callback fills q[head] and then
 * advances head; the main thread reads q[tail] and then advances tail. */
#define QCAP 64u
#define ENC_MAX (16u + SETS * 4u + SETS)    /* shared/acq.h, the wire layout */
static struct {
	uint32_t seq;
	uint16_t len;
	uint8_t data[ENC_MAX];
} q[QCAP];
static uint32_t q_head;
static uint32_t q_tail;
static uint32_t q_dropped;    /* blocks made with the queue full */
static uint32_t q_high;       /* the most blocks ever waiting at once */

/* One USB transfer's worth of frames; a block's frame is about 270 bytes. */
#define STAGE_BYTES 4096u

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

static void dma_cb(const struct device *dev, void *user, uint32_t ch, int status)
{
	k_spinlock_key_t key;
	struct dma_status st;
	uint32_t half;
	uint64_t now;
	uint32_t seq;
	bool late = false;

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
		uint32_t pos = (sizeof(dma_buf) - st.pending_length) / sizeof(dma_buf[0]);

		late = (pos / SETS) % 2u == half;
	}
	if (LL_ADC_IsActiveFlag_OVR(ADC1)) {
		LL_ADC_ClearFlag_OVR(ADC1);
		run.adc_overruns++;
	}
	seq = run.seq++;
	if (late) {
		run.dma_overruns++;
	} else {
		const uint16_t *s = &dma_buf[half * SETS];

		(void)acq_begin(&work, run.t_prev_us, 1u);
		for (uint32_t i = 0; i < SETS; i++) {
			int32_t v = s[i];
			uint8_t flag = (v == 0 || v == 4095) ? ACQ_F_CLIPPED : ACQ_F_GOOD;

			if (flag != ACQ_F_GOOD) {
				run.clipped_sets++;
			}
			(void)acq_push(&work, &v, flag);
		}
		if (acq_close(&work, now, &run.limits, &run.stats) == ACQ_OK) {
			uint32_t used;
			size_t en = 0;

			key = k_spin_lock(&lock);
			used = q_head - q_tail;
			k_spin_unlock(&lock, key);
			if (used >= QCAP) {
				q_dropped++;
			} else if (acq_encode(&work, q[q_head % QCAP].data, ENC_MAX, &en) ==
				   ACQ_OK) {
				q[q_head % QCAP].seq = seq;
				q[q_head % QCAP].len = (uint16_t)en;
				key = k_spin_lock(&lock);
				q_head++;
				if (used + 1u > q_high) {
					q_high = used + 1u;
				}
				k_spin_unlock(&lock, key);
				k_sem_give(main_wake);
			}
		}
	}
	run.t_prev_us = now;
	if (run.target != 0u && run.seq >= run.target) {
		LL_TIM_DisableCounter(TIM6);
		run.running = false;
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
 * With its triangle on, the DAC outputs DAC_BASE plus a counter that moves
 * only on a TIM6 trigger, so a value written while the timer is stopped is
 * not what the pin shows. Holding turns the triangle and the trigger off,
 * which makes the written value reach the pin at once.
 */
static void dac_hold(void)
{
	LL_DAC_Disable(DAC1, LL_DAC_CHANNEL_1);
	LL_DAC_DisableTrigger(DAC1, LL_DAC_CHANNEL_1);
	LL_DAC_SetWaveAutoGeneration(DAC1, LL_DAC_CHANNEL_1, LL_DAC_WAVE_AUTO_GENERATION_NONE);
	LL_DAC_ConvertData12RightAligned(DAC1, LL_DAC_CHANNEL_1, DAC_BASE);
	LL_DAC_Enable(DAC1, LL_DAC_CHANNEL_1);
	k_busy_wait(LL_DAC_DELAY_STARTUP_VOLTAGE_SETTLING_US + 12u);
}

/* A triangle 1023 codes above DAC_BASE, one step per TIM6 update. */
static void dac_triangle(void)
{
	LL_DAC_Disable(DAC1, LL_DAC_CHANNEL_1);
	LL_DAC_SetWaveAutoGeneration(DAC1, LL_DAC_CHANNEL_1,
				     LL_DAC_WAVE_AUTO_GENERATION_TRIANGLE);
	LL_DAC_EnableTrigger(DAC1, LL_DAC_CHANNEL_1);
	LL_DAC_Enable(DAC1, LL_DAC_CHANNEL_1);
	k_busy_wait(LL_DAC_DELAY_STARTUP_VOLTAGE_SETTLING_US);
}

static int hw_init(void)
{
	if (!device_is_ready(dma)) {
		return -ENODEV;
	}
	LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_ADC);
	LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_DAC1);
	LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM6);

	/* DAC1 channel 1 on PA4, held at DAC_BASE until start(). */
	LL_DAC_SetHighFrequencyMode(DAC1, LL_DAC_HIGH_FREQ_MODE_ABOVE_160MHZ);
	LL_DAC_SetOutputBuffer(DAC1, LL_DAC_CHANNEL_1, LL_DAC_OUTPUT_BUFFER_ENABLE);
	LL_DAC_SetOutputConnection(DAC1, LL_DAC_CHANNEL_1, LL_DAC_OUTPUT_CONNECT_GPIO);
	LL_DAC_SetTriggerSource(DAC1, LL_DAC_CHANNEL_1, LL_DAC_TRIG_EXT_TIM6_TRGO);
	LL_DAC_SetWaveTriangleAmplitude(DAC1, LL_DAC_CHANNEL_1,
					LL_DAC_TRIANGLE_AMPLITUDE_1023);
	dac_hold();

	/* ADC1 from HCLK/4, out of deep power-down, regulated, calibrated. */
	LL_ADC_SetCommonClock(ADC12_COMMON, LL_ADC_CLOCK_SYNC_PCLK_DIV4);
	LL_ADC_DisableDeepPowerDown(ADC1);
	LL_ADC_EnableInternalRegulator(ADC1);
	k_busy_wait(LL_ADC_DELAY_INTERNAL_REGUL_STAB_US);
	LL_ADC_StartCalibration(ADC1, LL_ADC_SINGLE_ENDED);
	if (SPIN_UNTIL(LL_ADC_IsCalibrationOnGoing(ADC1) == 0u, 10000u) != 0) {
		return -ETIMEDOUT;
	}
	k_busy_wait(10);
	LL_ADC_SetResolution(ADC1, LL_ADC_RESOLUTION_12B);
	LL_ADC_REG_SetSequencerLength(ADC1, LL_ADC_REG_SEQ_SCAN_DISABLE);
	LL_ADC_REG_SetOverrun(ADC1, LL_ADC_REG_OVR_DATA_OVERWRITTEN);
	LL_ADC_SetChannelSamplingTime(ADC1, LL_ADC_CHANNEL_18, LL_ADC_SAMPLINGTIME_12CYCLES_5);
	LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, LL_ADC_CHANNEL_18);
	LL_ADC_ClearFlag_ADRDY(ADC1);
	LL_ADC_Enable(ADC1);
	return SPIN_UNTIL(LL_ADC_IsActiveFlag_ADRDY(ADC1) != 0u, 10000u);
}

/* PA4 read once from software with the DAC held at DAC_BASE: the loopback
 * check a reader compares against before trusting the stream. */
static int probe(uint16_t *out)
{
	dac_hold();
	LL_ADC_REG_SetTriggerSource(ADC1, LL_ADC_REG_TRIG_SOFTWARE);
	LL_ADC_REG_SetDMATransfer(ADC1, LL_ADC_REG_DMA_TRANSFER_NONE);
	LL_ADC_ClearFlag_EOC(ADC1);
	LL_ADC_REG_StartConversion(ADC1);
	if (SPIN_UNTIL(LL_ADC_IsActiveFlag_EOC(ADC1) != 0u, 1000u) != 0) {
		return -ETIMEDOUT;
	}
	*out = (uint16_t)LL_ADC_REG_ReadConversionData32(ADC1);
	return 0;
}

static void stop(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	run.running = false;
	k_spin_unlock(&lock, key);
	LL_TIM_DisableCounter(TIM6);
	if (LL_ADC_REG_IsConversionOngoing(ADC1) != 0u) {
		LL_ADC_REG_StopConversion(ADC1);
		(void)SPIN_UNTIL(LL_ADC_REG_IsConversionOngoing(ADC1) == 0u, 1000u);
	}
	(void)dma_stop(dma, DMA_CHANNEL);
}

static int start(uint32_t psc, uint32_t arr, uint32_t blocks)
{
	struct dma_block_config blk = {
		.source_address = (uint32_t)&ADC1->DR,
		.dest_address = (uint32_t)dma_buf,
		.block_size = sizeof(dma_buf),
		.source_addr_adj = DMA_ADDR_ADJ_NO_CHANGE,
		.dest_addr_adj = DMA_ADDR_ADJ_INCREMENT,
		/* Zephyr's GPDMA driver (dma_stm32u5.c) builds its circular
		 * linked list, and enables the half-transfer interrupt, only
		 * when this is set; .cyclic below is read by its HAL path. */
		.source_reload_en = 1,
		.dest_reload_en = 1,
	};
	struct dma_config cfg = {
		.dma_slot = LL_GPDMA1_REQUEST_ADC1,
		.channel_direction = PERIPHERAL_TO_MEMORY,
		.cyclic = 1,
		.source_data_size = 2,
		.dest_data_size = 2,
		.source_burst_length = 2,   /* bytes: one 16-bit beat */
		.dest_burst_length = 2,
		.block_count = 1,
		.head_block = &blk,
		.dma_callback = dma_cb,
	};
	uint64_t span_us = (uint64_t)SETS * (psc + 1u) * (arr + 1u) * 1000000u / TIM_HZ;
	k_spinlock_key_t key;
	int err;

	memset(&run, 0, sizeof(run));
	run.target = blocks;
	run.limits.min_interval_us = (uint32_t)(span_us * 3u / 4u);
	run.limits.max_interval_us = (uint32_t)(span_us * 5u / 4u + 1u);
	q_head = 0;
	q_tail = 0;
	q_dropped = 0;
	q_high = 0;
	sent = 0;
	send_failures = 0;

	LL_TIM_DisableCounter(TIM6);
	LL_TIM_SetPrescaler(TIM6, psc);
	LL_TIM_SetAutoReload(TIM6, arr);
	LL_TIM_SetTriggerOutput(TIM6, LL_TIM_TRGO_RESET);
	LL_TIM_GenerateEvent_UPDATE(TIM6);   /* loads the prescaler; no trigger out */
	LL_TIM_SetTriggerOutput(TIM6, LL_TIM_TRGO_UPDATE);

	err = dma_config(dma, DMA_CHANNEL, &cfg);
	if (err == 0) {
		err = dma_start(dma, DMA_CHANNEL);
	}
	if (err != 0) {
		return err;
	}
	LL_ADC_REG_SetDMATransfer(ADC1, LL_ADC_REG_DMA_TRANSFER_UNLIMITED);
	LL_ADC_REG_SetTriggerSource(ADC1, LL_ADC_REG_TRIG_EXT_TIM6_TRGO);
	LL_ADC_REG_SetTriggerEdge(ADC1, LL_ADC_REG_TRIG_EXT_RISING);
	LL_ADC_ClearFlag_OVR(ADC1);
	LL_ADC_REG_StartConversion(ADC1);   /* armed: waits for TIM6 */
	dac_triangle();

	key = k_spin_lock(&lock);
	run.cyc_last = k_cycle_get_32();
	run.t_prev_us = k_cyc_to_us_floor64(run.cyc_last);
	run.running = true;
	k_spin_unlock(&lock, key);
	LL_TIM_EnableCounter(TIM6);
	return 0;
}

int acq_run_init(struct k_sem *wake)
{
	main_wake = wake;
	return 0;
}

/*
 * One transfer per call, then back to the main loop. Draining the whole
 * queue here never returns when blocks are made faster than USB takes them,
 * and the main loop then never reads the request that would stop the run:
 * seen at 400 kHz on 0.5.3 (docs/MEASURED.md, Phase 6).
 */
void acq_run_service(void)
{
	static uint8_t chunk[LINKF_MAX_PAYLOAD];
	static uint8_t stage[STAGE_BYTES];
	const size_t frame_max = linkf_encoded_size(LINKST_HDR + ENC_MAX);
	k_spinlock_key_t key = k_spin_lock(&lock);
	uint32_t tail = q_tail;
	uint32_t head = q_head;
	size_t off = 0;
	uint32_t blocks = 0;
	bool more;

	k_spin_unlock(&lock, key);
	if (tail == head) {
		return;
	}
	while (tail != head && off + frame_max <= sizeof(stage)) {
		struct linkst_tx one = { .stream = ACQ_RUN_STREAM,
					 .next_seq = q[tail % QCAP].seq };
		size_t n = linkst_tx_build(&one, q[tail % QCAP].data,
					   q[tail % QCAP].len, chunk, sizeof(chunk));
		size_t fn = 0;

		if (n == 0u || linkf_encode(LINKST_T_CHUNK, chunk, n, &stage[off],
					    sizeof(stage) - off, &fn) != LINKF_OK) {
			send_failures++;
		} else {
			off += fn;
			blocks++;
		}
		tail++;
	}
	key = k_spin_lock(&lock);
	q_tail = tail;
	more = q_head != tail;
	k_spin_unlock(&lock, key);
	if (off != 0u) {
		if (usb_link_send(stage, off, SEND_WAIT) != 0) {
			send_failures += blocks;
		} else {
			sent += blocks;
		}
	}
	if (more) {
		k_sem_give(main_wake);   /* come back once requests have been read */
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

/*
 * acq: op(1), then
 *   op 1 start: rate_hz(4) blocks(4, 0 for no limit). Reply: tim_hz(4)
 *     prescaler(4) reload(4) sets(2) a0_at_base(2) dac_base(2).
 *   op 0 stop, op 2 status: no arguments. Reply: running(1), then twelve
 *     u32: made, sent, dropped with the queue full, rejected, DMA overruns,
 *     ADC overruns, send failures, DMA errors, clipped sets, gap_us (low 32
 *     bits), blocks numbered, the queue's high-water mark.
 */
uint8_t acq_run_verb(void *ctx, const uint8_t *args, uint16_t args_len,
		     uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	*out_len = 0;
	if (args_len < 1u || out_cap < 49u) {
		return LINKV_S_BAD_ARGS;
	}
	if (!hw_ready) {
		if (hw_init() != 0) {
			return LINKV_S_FAILED;
		}
		hw_ready = true;
	}
	if (args[0] == 1u) {
		uint32_t rate;
		uint32_t div;
		uint32_t psc;
		uint32_t arr;
		uint16_t a0 = 0;

		if (args_len != 9u) {
			return LINKV_S_BAD_ARGS;
		}
		rate = get_le32(&args[1]);
		if (rate < MIN_RATE_HZ || rate > MAX_RATE_HZ) {
			return LINKV_S_BAD_ARGS;
		}
		stop();
		div = (TIM_HZ + rate / 2u) / rate;
		psc = (div - 1u) / 65536u;
		arr = div / (psc + 1u) - 1u;
		if (probe(&a0) != 0 || start(psc, arr, get_le32(&args[5])) != 0) {
			return LINKV_S_FAILED;
		}
		put_le32(&out[0], TIM_HZ);
		put_le32(&out[4], psc);
		put_le32(&out[8], arr);
		out[12] = (uint8_t)SETS;
		out[13] = (uint8_t)(SETS >> 8);
		out[14] = (uint8_t)a0;
		out[15] = (uint8_t)(a0 >> 8);
		out[16] = (uint8_t)DAC_BASE;
		out[17] = (uint8_t)(DAC_BASE >> 8);
		*out_len = 18u;
		return LINKV_S_OK;
	}
	if ((args[0] == 0u || args[0] == 2u) && args_len == 1u) {
		uint32_t v[12];
		k_spinlock_key_t key;

		if (args[0] == 0u) {
			stop();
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

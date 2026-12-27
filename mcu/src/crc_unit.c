/*
 * The frame check computed by the MCU's CRC unit instead of the table.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * shared/linkframe.c calls linkf_port_crc16_update() because this image's
 * CMakeLists.txt defines LINKF_CRC16_PORT. The unit is set to the frame
 * check's own definition - polynomial 0x1021 over 16 bits, no reversal in
 * or out - and checked against the table once at startup. If it disagrees,
 * every frame uses the table instead, and the status page says which.
 * See docs/notes/shared/linkframe.md, "The CRC unit on the MCU".
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>

#include <soc.h>
#include <stm32_ll_bus.h>
#include <stm32_ll_crc.h>

#include "crc_unit.h"
#include "linkframe.h"

#define UNIT ((CRC_TypeDef *)DT_REG_ADDR(DT_NODELABEL(crc)))

/* The most bytes taken with interrupts held off at once. */
#define CHUNK 256u

static struct k_spinlock lock;
static bool unit_ok;

/*
 * One chunk, under the lock, because the unit holds one running value for
 * every caller. Loading the caller's value as the initial value and
 * resetting continues a check from wherever it was left. A 32-bit write is
 * taken most significant byte first, so each word read from the buffer is
 * byte-swapped to keep the bytes in buffer order; bytes before the first
 * word boundary and after the last go in one at a time.
 */
static uint16_t unit_chunk(uint16_t crc, const uint8_t *p, size_t len)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	LL_CRC_SetInitialData(UNIT, crc);
	LL_CRC_ResetCRCCalculationUnit(UNIT);
	while (len != 0u && ((uintptr_t)p & 3u) != 0u) {
		LL_CRC_FeedData8(UNIT, *p++);
		len--;
	}
	while (len >= 4u) {
		uint32_t w;

		memcpy(&w, p, sizeof(w));
		LL_CRC_FeedData32(UNIT, __REV(w));
		p += 4;
		len -= 4u;
	}
	while (len != 0u) {
		LL_CRC_FeedData8(UNIT, *p++);
		len--;
	}
	crc = LL_CRC_ReadData16(UNIT);
	k_spin_unlock(&lock, key);
	return crc;
}

static uint16_t unit_crc16(uint16_t crc, const uint8_t *p, size_t len)
{
	while (len != 0u) {
		size_t n = len < CHUNK ? len : CHUNK;

		crc = unit_chunk(crc, p, n);
		p += n;
		len -= n;
	}
	return crc;
}

uint16_t linkf_port_crc16_update(uint16_t crc, const uint8_t *data, size_t len)
{
	if (unit_ok) {
		return unit_crc16(crc, data, len);
	}
	return linkf_crc16_table(crc, data, len);
}

bool crc_unit_in_use(void)
{
	return unit_ok;
}

/*
 * The one check, before anything can send or receive a frame: the standard
 * check string must give 0x29B1, and a buffer that starts and ends off a
 * word boundary and runs past one chunk must give what the table gives -
 * taken whole from the frame's seed, and in two pieces from another seed.
 */
static int crc_unit_init(void)
{
	static const uint8_t check[] = "123456789";
	static uint8_t pat[303];
	bool same;

	for (size_t i = 0; i < sizeof(pat); i++) {
		pat[i] = (uint8_t)(i * 37u + 11u);
	}
	LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_CRC);
	LL_CRC_SetPolynomialSize(UNIT, LL_CRC_POLYLENGTH_16B);
	LL_CRC_SetPolynomialCoef(UNIT, 0x1021u);
	LL_CRC_SetInputDataReverseMode(UNIT, LL_CRC_INDATA_REVERSE_NONE);
	LL_CRC_SetOutputDataReverseMode(UNIT, LL_CRC_OUTDATA_REVERSE_NONE);

	same = unit_crc16(0xFFFFu, check, 9u) == 0x29B1u;
	same = same && unit_crc16(0xFFFFu, &pat[1], 299u) ==
		       linkf_crc16_table(0xFFFFu, &pat[1], 299u);
	same = same && unit_crc16(unit_crc16(0x1D0Fu, &pat[3], 7u), &pat[10], 290u) ==
		       linkf_crc16_table(0x1D0Fu, &pat[3], 297u);
	unit_ok = same;
	return 0;
}

SYS_INIT(crc_unit_init, APPLICATION, 0);

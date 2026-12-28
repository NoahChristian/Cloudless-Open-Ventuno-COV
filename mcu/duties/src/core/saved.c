/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#include "saved.h"

#include <string.h>

/* Marks a slot of this layout. Change it when the layout changes. */
#define MARK 0xB0A2D001u

#define WORD_MARK     0u
#define WORD_SEQUENCE 1u
#define WORD_PAYLOAD  2u
#define WORD_CHECK    (SAVED_SLOT_WORDS - 1u)

/*
 * The cyclic redundancy check with polynomial 0x04C11DB7, bits reflected, over the
 * words before the checksum. Done in code, as the microcontroller's own unit for
 * it belongs to the rest of the firmware.
 */
static uint32_t checksum(const uint32_t words[SAVED_SLOT_WORDS])
{
	uint32_t crc = 0xFFFFFFFFu;

	for (unsigned int i = 0; i < WORD_CHECK; i++) {
		crc ^= words[i];
		for (unsigned int bit = 0; bit < 32u; bit++) {
			crc = (crc >> 1) ^ ((crc & 1u) != 0u ? 0xEDB88320u : 0u);
		}
	}
	return ~crc;
}

static bool load(const volatile uint32_t *slot, uint32_t words[SAVED_SLOT_WORDS])
{
	for (unsigned int i = 0; i < SAVED_SLOT_WORDS; i++) {
		words[i] = slot[i];
	}
	return words[WORD_MARK] == MARK && words[WORD_CHECK] == checksum(words);
}

bool saved_open(struct saved *s, volatile uint32_t *area, bool power_came_on,
		uint32_t payload[SAVED_PAYLOAD_WORDS])
{
	uint32_t words[2][SAVED_SLOT_WORDS];
	bool good[2] = {false, false};
	unsigned int newest;

	memset(s, 0, sizeof(*s));
	s->area = area;
	if (!power_came_on) {
		good[0] = load(area, words[0]);
		good[1] = load(area + SAVED_SLOT_WORDS, words[1]);
	}
	if (!good[0] && !good[1]) {
		for (unsigned int i = 0; i < SAVED_AREA_WORDS; i++) {
			area[i] = 0;
		}
		return false;
	}
	newest = good[1] ? 1u : 0u;
	if (good[0] && good[1]) {
		/* The difference is read as signed, so the number may wrap around. */
		uint32_t ahead = words[1][WORD_SEQUENCE] - words[0][WORD_SEQUENCE];

		newest = ahead < 0x80000000u ? 1u : 0u;
	}
	memcpy(payload, &words[newest][WORD_PAYLOAD], SAVED_PAYLOAD_BYTES);
	memcpy(s->last, payload, SAVED_PAYLOAD_BYTES);
	s->sequence = words[newest][WORD_SEQUENCE];
	s->slot = 1u - newest;
	return true;
}

bool saved_put(struct saved *s, const uint32_t payload[SAVED_PAYLOAD_WORDS])
{
	uint32_t words[SAVED_SLOT_WORDS];
	volatile uint32_t *slot = s->area + s->slot * SAVED_SLOT_WORDS;

	if (s->sequence != 0u && memcmp(payload, s->last, SAVED_PAYLOAD_BYTES) == 0) {
		return false;
	}
	s->sequence++;
	if (s->sequence == 0u) {
		s->sequence = 1;
	}
	words[WORD_MARK] = MARK;
	words[WORD_SEQUENCE] = s->sequence;
	memcpy(&words[WORD_PAYLOAD], payload, SAVED_PAYLOAD_BYTES);
	words[WORD_CHECK] = checksum(words);
	for (unsigned int i = 0; i < SAVED_SLOT_WORDS; i++) {
		slot[i] = words[i];
	}
	memcpy(s->last, payload, SAVED_PAYLOAD_BYTES);
	s->slot = 1u - s->slot;
	return true;
}

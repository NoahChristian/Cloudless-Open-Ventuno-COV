/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

/*
 * Checks the portable part against SPEC.md, on a computer. Each group prints its
 * name if one of its checks fails; breaktest.py relies on that. Names of time
 * constants end in the unit: S for seconds, MS for milliseconds, US for microseconds.
 */

#include <stdio.h>
#include <string.h>

#include "dim_table.h"
#include "duties.h"

#define MS  UINT64_C(1000)
#define S   UINT64_C(1000000)
#define HZ  240000000u

static const char *group;
static unsigned int checks;
static unsigned int failures;

static void check(bool good, int line, const char *text)
{
	checks++;
	if (!good) {
		failures++;
		printf("FAIL %s: line %d: %s\n", group, line, text);
	}
}
#define CHECK(x) check((x), __LINE__, #x)

/* A board: the logic under test, its inputs, and the memory that survives a reset. */
struct board {
	struct duties d;
	struct duties_inputs in;
	struct duties_outputs out;
	uint64_t now;
	uint32_t area[SAVED_AREA_WORDS];
	/* The fan's time for one pulse, or 0 while it stands still. */
	uint64_t pulse_us;
	uint64_t pulse_next;
};

static void poll(struct board *b)
{
	duties_poll(&b->d, b->now, &b->in, &b->out);
}

static void start(struct board *b, bool power_came_on, bool can_cut)
{
	b->now = 10 * MS;
	duties_init(&b->d, b->now, b->area, power_came_on, can_cut, b->in.button);
	poll(b);
}

static void power_on(struct board *b)
{
	memset(b, 0, sizeof(*b));
	b->in.stamp_hz = HZ;
	b->in.supply = true;
	start(b, true, true);
}

/*
 * Let time pass, calling the logic only when it asked to be called. So a change
 * that it forgot to ask for shows up as a wrong output.
 */
static void run_to(struct board *b, uint64_t until)
{
	while (b->now < until) {
		uint64_t next = b->out.next < until ? b->out.next : until;

		if (next <= b->now) {
			CHECK(!"asked to be called in the past");
			next = b->now + 1u;
		}
		while (b->pulse_us != 0u && b->pulse_next <= next) {
			b->in.pulses++;
			b->in.pulse_stamp = (uint32_t)(b->pulse_next * (HZ / 1000000u));
			b->pulse_next += b->pulse_us;
		}
		b->now = next;
		poll(b);
	}
}

static void run(struct board *b, uint64_t time)
{
	run_to(b, b->now + time);
}

static void set_button(struct board *b, bool down)
{
	b->in.button = down;
	button_edge(&b->d.button, b->now);
	poll(b);
}

static void fan_write(struct fan_regs *f, uint8_t reg, const uint8_t *data, unsigned int count)
{
	fan_regs_write_start(f);
	fan_regs_write_byte(f, reg);
	for (unsigned int i = 0; i < count; i++) {
		fan_regs_write_byte(f, data[i]);
	}
}

/*
 * Read as the bus hardware does: it asks for each byte while the one before is
 * still being sent, so it always asks for one more than the controller takes.
 */
static void fan_read(struct fan_regs *f, uint8_t *data, unsigned int count)
{
	uint8_t byte = fan_regs_read_first(f);

	for (unsigned int i = 0; i < count; i++) {
		data[i] = byte;
		byte = fan_regs_read_next(f);
	}
}

static uint8_t fan_get(struct fan_regs *f, uint8_t reg)
{
	uint8_t value;

	fan_write(f, reg, NULL, 0);
	fan_read(f, &value, 1);
	return value;
}

static void fan_set(struct fan_regs *f, uint8_t reg, uint8_t value)
{
	fan_write(f, reg, &value, 1);
}

static void light_write(struct light_regs *l, uint8_t control, const uint8_t *data,
			unsigned int count)
{
	light_regs_write_start(l);
	light_regs_write_byte(l, control);
	for (unsigned int i = 0; i < count; i++) {
		light_regs_write_byte(l, data[i]);
	}
}

static void light_read(struct light_regs *l, uint8_t *data, unsigned int count)
{
	uint8_t byte = light_regs_read_first(l);

	for (unsigned int i = 0; i < count; i++) {
		data[i] = byte;
		byte = light_regs_read_next(l);
	}
}

static uint8_t light_get(struct light_regs *l, uint8_t reg)
{
	uint8_t value;

	light_write(l, reg, NULL, 0);
	light_read(l, &value, 1);
	return value;
}

static void light_set(struct light_regs *l, uint8_t reg, uint8_t value)
{
	light_write(l, reg, &value, 1);
}

static bool shows(const struct board *b, unsigned int light, uint8_t red, uint8_t green,
		  uint8_t blue)
{
	const uint8_t *level = &b->out.level[light * 3u];

	return level[0] == red && level[1] == green && level[2] == blue;
}

static void test_fan_registers(void)
{
	static const uint8_t offsets[] = {0x0, 0x1, 0x2, 0x3, 0x5, 0x6, 0x7, 0x8,
					  0x9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF};
	static const uint8_t values[] = {0x00, 0x01, 0x2B, 0x28, 0x2A, 0x19, 0x10, 0x66,
					 0xF5, 0x00, 0x00, 0xF8, 0xFF, 0xFF, 0xF8};
	struct fan_regs f;
	uint8_t want[256] = {0};
	bool fixed[256];
	uint8_t got[256];

	group = "fan-registers";
	/* The expected map, written out here apart from the code's own table. */
	memset(fixed, true, sizeof(fixed));
	for (unsigned int fan = 0; fan < 5u; fan++) {
		for (unsigned int i = 0; i < sizeof(offsets); i++) {
			unsigned int reg = 0x30u + fan * 0x10u + offsets[i];

			want[reg] = values[i];
			fixed[reg] = offsets[i] >= 0xEu;
		}
	}
	want[0x20] = 0x40;
	want[0xEF] = 0xF8;
	want[0xFD] = 0x34;
	want[0xFE] = 0x5D;
	want[0xFF] = 0x80;
	fixed[0x20] = fixed[0x29] = fixed[0x2A] = fixed[0x2B] = false;
	fixed[0x2C] = fixed[0x2D] = fixed[0xEF] = false;

	fan_regs_init(&f);
	fan_write(&f, 0x00, NULL, 0);
	fan_read(&f, got, 256);
	CHECK(memcmp(got, want, 256) == 0);

	/* Every value of every register, one at a time. */
	for (unsigned int reg = 0; reg < 256u; reg++) {
		bool kept = true;

		for (unsigned int value = 0; value < 256u; value++) {
			fan_set(&f, (uint8_t)reg, (uint8_t)value);
			kept = kept && fan_get(&f, (uint8_t)reg) ==
					       (fixed[reg] ? want[reg] : (uint8_t)value);
		}
		CHECK(kept);
	}

	/* A block goes around from 0xFF to 0x00, and a read goes on from where one ended. */
	fan_regs_init(&f);
	fan_write(&f, 0x30, (const uint8_t[]){0x11, 0x22, 0x33}, 3);
	CHECK(fan_get(&f, 0x30) == 0x11);
	fan_read(&f, got, 2);
	CHECK(got[0] == 0x22 && got[1] == 0x33);
	fan_write(&f, 0xFE, NULL, 0);
	fan_read(&f, got, 3);
	CHECK(got[0] == 0x5D && got[1] == 0x80 && got[2] == 0x00);
}

static void test_fan_speed(void)
{
	struct board b;
	uint8_t got[2];

	group = "fan-speed";
	power_on(&b);
	run(&b, 2 * S);
	CHECK(fan_get(&b.d.fan, 0x3E) == 0xFF && fan_get(&b.d.fan, 0x3F) == 0xF8);

	/* 3000 revolutions a minute at 2 pulses each: 10 ms a pulse. 3932160*2/3000 = 2621. */
	b.pulse_us = 10 * MS;
	b.pulse_next = b.now + 1u;
	run(&b, 2 * S);
	fan_write(&b.d.fan, 0x3E, NULL, 0);
	fan_read(&b.d.fan, got, 2);
	CHECK(got[0] == 2621u / 32u && got[1] == (2621u % 32u) << 3);
	CHECK(b.d.rpm == 3000u);

	/* Each range, without waiting for a new measurement: 1, 4 and 8 times. */
	fan_set(&b.d.fan, 0x32, 0x0B);
	poll(&b);
	CHECK(b.d.fan.speed == 1311u << 3);
	fan_set(&b.d.fan, 0x32, 0x4B);
	poll(&b);
	CHECK(b.d.fan.speed == 5243u << 3);
	fan_set(&b.d.fan, 0x32, 0x6B);
	poll(&b);
	CHECK(b.d.fan.speed == 0xFA00u && b.d.rpm == 3000u); /* 10486 is over 8000 */
	fan_set(&b.d.fan, 0x32, 0x2B);

	/* A new measurement between the two bytes must not mix with the old one. */
	poll(&b);
	fan_write(&b.d.fan, 0x3E, NULL, 0);
	fan_read(&b.d.fan, &got[0], 1);
	b.d.fan.speed = 0x1238;
	fan_read(&b.d.fan, &got[1], 1);
	CHECK(got[0] == 2621u / 32u && got[1] == (2621u % 32u) << 3);
	/* Reading only the register before the speed must not disturb the pair either. */
	CHECK(fan_get(&b.d.fan, 0x3E) == 0x12);
	b.d.fan.speed = 0x5678;
	fan_get(&b.d.fan, 0x3D);
	CHECK(fan_get(&b.d.fan, 0x3F) == 0x38);

	/* A change of speed shows within a second. */
	b.pulse_us = 5 * MS;
	run(&b, 1 * S);
	CHECK(b.d.rpm >= 5900u && b.d.rpm <= 6100u);

	/* Counts of 7999 and 8000 show as they are, and 8001 shows as 8000. */
	b.pulse_us = 30514;
	run(&b, 2 * S);
	CHECK(b.d.fan.speed == 7999u << 3);
	b.pulse_us = 30518;
	run(&b, 2 * S);
	CHECK(b.d.fan.speed == 8000u << 3);
	b.pulse_us = 30522;
	run(&b, 2 * S);
	CHECK(b.d.fan.speed == 0xFA00u);
	/* 600 revolutions a minute: Linux reads the limit, the state has the true speed. */
	b.pulse_us = 50 * MS;
	run(&b, 2 * S);
	fan_write(&b.d.fan, 0x3E, NULL, 0);
	fan_read(&b.d.fan, got, 2);
	CHECK(got[0] == 0xFA && got[1] == 0x00 && b.d.rpm == 600u);

	/* Stopped shows too, and the wait does not count as one slow turn afterward. */
	b.pulse_us = 0;
	run(&b, 1 * S);
	CHECK(b.d.fan.speed == 0xFFF8u && b.d.rpm == 0u);
	run(&b, 60 * S);
	b.pulse_us = 10 * MS;
	b.pulse_next = b.now + 1u;
	for (unsigned int i = 0; i < 40u; i++) {
		run(&b, 100 * MS);
		CHECK(b.d.rpm == 0u || b.d.rpm == 3000u);
	}
	CHECK(b.d.rpm == 3000u);
}

static void test_light_registers(void)
{
	static const uint8_t defaults[28] = {
		[0x00] = 0x91, [0x01] = 0x05, [0x12] = 0xFF,
		[0x18] = 0xE2, [0x19] = 0xE4, [0x1A] = 0xE8, [0x1B] = 0xE0,
	};
	struct light_regs l;
	uint8_t got[64];

	group = "light-registers";
	light_regs_init(&l);
	light_write(&l, 0x80, NULL, 0);
	light_read(&l, got, 29);
	CHECK(memcmp(got, defaults, 28) == 0 && got[28] == 0x91);

	for (unsigned int reg = 0; reg < 32u; reg++) {
		bool kept = true;

		for (unsigned int value = 0; value < 256u; value++) {
			unsigned int want = value;

			want = reg == 0x00u ? 0x80u | (value & 0x1Fu) : want;
			want = reg == 0x01u ? value & 0x3Fu : want;
			want = reg >= 0x1Cu ? 0u : want;
			light_set(&l, (uint8_t)reg, (uint8_t)value);
			kept = kept && light_get(&l, (uint8_t)reg) == want;
		}
		CHECK(kept);
	}
}

static void check_steps(uint8_t control, const uint8_t *want, unsigned int count)
{
	struct light_regs l;
	bool good = true;

	light_regs_init(&l);
	light_write(&l, control, NULL, 0);
	for (unsigned int i = 0; i < count; i++) {
		good = good && (l.control & 0x1Fu) == want[i];
		light_regs_read_next(&l);
	}
	CHECK(good);
	/* Writing steps in the same way. */
	light_write(&l, control, NULL, 0);
	for (unsigned int i = 0; i < count; i++) {
		good = good && (l.control & 0x1Fu) == want[i];
		light_regs_write_byte(&l, 0);
	}
	CHECK(good);
}

static void test_light_steps(void)
{
	group = "light-steps";
	check_steps(0x05, (const uint8_t[]){5, 5, 5}, 3);
	check_steps(0x9A, (const uint8_t[]){0x1A, 0x1B, 0x00, 0x01}, 4);
	check_steps(0xB0, (const uint8_t[]){0x10, 0x11, 0x02, 0x03}, 4);
	check_steps(0xD2, (const uint8_t[]){0x12, 0x13, 0x12, 0x13}, 4);
	check_steps(0xF2, (const uint8_t[]){0x12, 0x13, 0x02, 0x03}, 4);
	/* The data sheet's example: from 0x14 to 0x1B, 0x00 to 0x13, then 0x02. */
	check_steps(0xF4, (const uint8_t[]){0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x00,
					    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
					    0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12,
					    0x13, 0x02, 0x03}, 30);
}

static void test_light_levels(void)
{
	struct light_regs l;
	uint8_t level[LIGHT_LINES];
	bool good = true;

	group = "light-levels";
	light_regs_init(&l);
	for (unsigned int i = 0; i < 16u; i++) {
		light_set(&l, (uint8_t)(0x02u + i), (uint8_t)(10u + i));
	}
	/* Lines 0 to 3: off, on, its own brightness, its own and the group's. */
	light_set(&l, 0x14, 0xE4);
	light_set(&l, 0x15, 0xAA);
	light_set(&l, 0x16, 0xAA);
	light_regs_levels(&l, 0, level);
	for (unsigned int i = 0; i < LIGHT_LINES; i++) {
		good = good && level[i] == 0u; /* asleep at power-on */
	}
	CHECK(good);

	light_set(&l, 0x00, 0x01);
	light_set(&l, 0x12, 128);
	CHECK(light_regs_levels(&l, 0, level) == TIME_NEVER);
	CHECK(level[0] == 0u && level[1] == 255u && level[2] == 12u);
	CHECK(level[3] == 7u); /* 13 * 128 / 256, rounded */
	for (unsigned int i = 4; i < LIGHT_LINES; i++) {
		CHECK(level[i] == 10u + i);
	}
	/* All 256 steps come through as they are. */
	for (unsigned int value = 0; value < 256u; value++) {
		light_set(&l, 0x04, (uint8_t)value);
		light_regs_levels(&l, 0, level);
		good = good && level[2] == value;
	}
	CHECK(good);
}

static void test_blinking(void)
{
	struct light_regs l;
	uint8_t level[LIGHT_LINES];
	uint64_t now = 5 * S;
	uint64_t change;

	group = "blinking";
	light_regs_init(&l);
	light_set(&l, 0x00, 0x01);
	light_set(&l, 0x01, 0x25);
	light_set(&l, 0x12, 64);
	light_set(&l, 0x13, 23); /* (23 + 1) / 24 is one second */
	light_set(&l, 0x02, 200);
	light_set(&l, 0x14, 0x07); /* line 0 blinks, line 1 is on */
	for (unsigned int i = 0; i < 5u; i++) {
		change = light_regs_levels(&l, now, level);
		CHECK(level[0] == 200u && level[1] == 255u && change == now + 250 * MS);
		now = change;
		change = light_regs_levels(&l, now, level);
		CHECK(level[0] == 0u && level[1] == 255u && change == now + 750 * MS);
		now = change;
	}
	light_set(&l, 0x13, 0);
	light_regs_levels(&l, now, level);
	CHECK(l.blink_period == 41666u);
	light_set(&l, 0x13, 255);
	light_regs_levels(&l, now, level);
	CHECK(l.blink_period == 10666666u);
	/* Nothing to wake up for when no line follows the group. */
	light_set(&l, 0x14, 0x05);
	CHECK(light_regs_levels(&l, now, level) == TIME_NEVER);
}

static void test_dim_table(void)
{
	static const struct dim_line line[LIGHT_LINES] = {
		{0, 3}, {0, 6}, {2, 2}, {0, 4}, {1, 10}, {2, 1},
		{1, 11}, {0, 5}, {2, 0}, {0, 2}, {0, 8}, {3, 6},
	};
	static struct dim_table t;
	uint32_t ours[DIM_PORTS] = {0};
	uint8_t level[LIGHT_LINES] = {0};
	uint32_t random = 1;
	bool good = true;

	group = "dimming";
	for (unsigned int i = 0; i < LIGHT_LINES; i++) {
		ours[line[i].port] |= UINT32_C(1) << line[i].pin;
	}
	dim_table_init(&t, line);
	CHECK(!dim_table_needed(&t));
	CHECK(!dim_table_set(&t, line, level));
	for (unsigned int round = 0; round < 2000u; round++) {
		for (unsigned int i = 0; i < LIGHT_LINES; i++) {
			random = random * 1103515245u + 12345u;
			level[i] = (uint8_t)(random >> 16);
		}
		dim_table_set(&t, line, level);
		for (unsigned int i = 0; i < LIGHT_LINES; i++) {
			unsigned int lit = 0;

			for (unsigned int step = 0; step < DIM_STEPS; step++) {
				lit += (t.word[line[i].port][step] >> (line[i].pin + 16u)) & 1u;
			}
			good = good && lit == level[i];
		}
		/* Each word states each of our pins once, and no other pin. */
		for (unsigned int port = 0; port < DIM_PORTS; port++) {
			for (unsigned int step = 0; step < DIM_STEPS; step++) {
				uint32_t dark = t.word[port][step] & 0xFFFFu;
				uint32_t lit = t.word[port][step] >> 16;

				good = good && (dark & lit) == 0u && (dark | lit) == ours[port];
			}
		}
	}
	CHECK(good);

	memset(level, 0, sizeof(level));
	level[3] = 255;
	dim_table_set(&t, line, level);
	CHECK(!dim_table_needed(&t));
	level[4] = 254;
	dim_table_set(&t, line, level);
	CHECK(dim_table_needed(&t));
	level[4] = 1;
	dim_table_set(&t, line, level);
	CHECK(dim_table_needed(&t));
}

static void test_saving(void)
{
	struct board b;
	uint32_t before[SAVED_AREA_WORDS];
	uint8_t fan_image[256];
	bool good = true;

	group = "saving";
	power_on(&b);
	CHECK(!b.d.restored);
	/* Every writable register of both chips comes back after a reset. */
	for (unsigned int reg = 0; reg < 256u; reg++) {
		fan_set(&b.d.fan, (uint8_t)reg, (uint8_t)(reg ^ 0x5Au));
	}
	for (unsigned int reg = 0; reg < 28u; reg++) {
		light_set(&b.d.light, (uint8_t)reg, (uint8_t)(reg * 7u + 1u));
	}
	poll(&b);
	memcpy(fan_image, b.d.fan.reg, sizeof(fan_image));
	start(&b, false, true);
	CHECK(b.d.restored && b.d.fan.drive_written);
	CHECK(memcmp(fan_image, b.d.fan.reg, sizeof(fan_image)) == 0);
	for (unsigned int reg = 2; reg < 28u; reg++) {
		good = good && b.d.light.reg[reg] == (uint8_t)(reg * 7u + 1u);
	}
	CHECK(good);
	CHECK(b.out.fan_drive == (0x30u ^ 0x5Au));

	/* The power coming on wins over a copy that passes its check. */
	start(&b, true, true);
	CHECK(!b.d.restored && !b.d.fan.drive_written && b.out.fan_drive == 0u);
	/* And the old copy must not come back in the reset after that. */
	start(&b, false, true);
	CHECK(b.d.restored && !b.d.fan.drive_written && b.d.light.reg[2] == 0u);

	/* Any single wrong bit in the newest slot falls back to the slot before it. */
	fan_set(&b.d.fan, 0x30, 50);
	poll(&b);
	fan_set(&b.d.fan, 0x30, 60);
	poll(&b);
	memcpy(before, b.area, sizeof(before));
	for (unsigned int bit = 0; bit < SAVED_SLOT_WORDS * 32u; bit++) {
		unsigned int newest = 1u - b.d.saved.slot;
		struct board c = b;

		c.area[newest * SAVED_SLOT_WORDS + bit / 32u] ^= UINT32_C(1) << (bit % 32u);
		start(&c, false, true);
		good = good && c.d.restored && c.out.fan_drive == 50u;
	}
	CHECK(good);
	start(&b, false, true);
	CHECK(b.out.fan_drive == 60u);
	/* Both slots spoiled: the values of power-on. */
	b.area[5] ^= 1u;
	b.area[SAVED_SLOT_WORDS + 5u] ^= 1u;
	start(&b, false, true);
	CHECK(!b.d.restored && b.out.fan_drive == 0u && b.d.light.reg[0] == 0x91);

	/* Nothing is written when nothing changed. */
	memcpy(before, b.area, sizeof(before));
	run(&b, 5 * S);
	CHECK(memcmp(before, b.area, sizeof(before)) == 0);
}

static void test_button_follows(void)
{
	struct board b;
	uint64_t pressed;

	group = "button-follows";
	power_on(&b);
	run(&b, 1 * S);
	CHECK(!b.out.button);
	set_button(&b, true);
	pressed = b.now;
	/* It must ask to be called again in time by itself. */
	CHECK(b.out.next <= pressed + 20 * MS);
	run(&b, 4 * MS);
	CHECK(!b.out.button);
	run_to(&b, pressed + 20 * MS);
	CHECK(b.out.button);
	/* A gap shorter than 5 ms does not show. */
	set_button(&b, false);
	run(&b, 4 * MS);
	set_button(&b, true);
	run(&b, 100 * MS);
	CHECK(b.out.button);
	set_button(&b, false);
	run(&b, 4 * MS);
	CHECK(b.out.button);
	run(&b, 16 * MS);
	CHECK(!b.out.button);
	/* A press shorter than 5 ms does not show, nor does one that nobody saw end. */
	set_button(&b, true);
	run(&b, 3 * MS);
	set_button(&b, false);
	button_edge(&b.d.button, b.now);
	for (unsigned int i = 0; i < 20u; i++) {
		run(&b, 1 * MS);
		CHECK(!b.out.button);
	}
	/* A button that is down from the start still shows. */
	b.in.button = true;
	start(&b, true, true);
	run(&b, 20 * MS);
	CHECK(b.out.button);
}

static void test_restart(void)
{
	struct board b;
	uint64_t pressed;

	group = "restart";
	power_on(&b);
	light_set(&b.d.light, 0x00, 0x01);
	light_set(&b.d.light, 0x02, 9);
	light_set(&b.d.light, 0x07, 77);
	light_set(&b.d.light, 0x14, 0x02);
	light_set(&b.d.light, 0x15, 0x08);
	run_to(&b, 200 * S);
	set_button(&b, true);
	pressed = b.now;
	/* Yellow, once a second, lit first; light 1 stays as Linux set it. */
	for (unsigned int second = 0; second < 9u; second++) {
		run_to(&b, pressed + second * S + 250 * MS);
		CHECK(shows(&b, 0, 255, 255, 0) && shows(&b, 1, 0, 0, 77));
		run_to(&b, pressed + second * S + 750 * MS);
		CHECK(shows(&b, 0, 0, 0, 0) && shows(&b, 1, 0, 0, 77));
	}
	run_to(&b, pressed + 9 * S + 1u);
	for (unsigned int light = 0; light < 4u; light++) {
		CHECK(shows(&b, light, 255, 0, 0));
	}
	run_to(&b, pressed + 10 * S - 1u);
	CHECK(!b.out.cut && shows(&b, 3, 255, 0, 0));
	run_to(&b, pressed + 10 * S);
	CHECK(b.out.cut && b.d.reason == RESTART_BUTTON_HELD);
	CHECK(b.d.restart_time == pressed + 10 * S);
	/* Once cut it stays cut, and one press counts once. */
	run(&b, 5 * S);
	set_button(&b, false);
	run(&b, 5 * S);
	CHECK(b.out.cut && b.d.restart_count == 1u);
	CHECK(shows(&b, 0, 9, 0, 0));

	/* Letting go just before the end cancels it, even 1 ms before. */
	power_on(&b);
	light_set(&b.d.light, 0x00, 0x01);
	light_set(&b.d.light, 0x16, 0x01);
	run_to(&b, 200 * S);
	set_button(&b, true);
	run(&b, 10 * S - 1 * MS);
	set_button(&b, false);
	run(&b, 2 * MS); /* past 10 s, and the release is not yet believed */
	CHECK(!b.out.cut);
	run(&b, 18 * MS);
	CHECK(!b.out.cut && b.d.restart_count == 0u);
	CHECK(shows(&b, 0, 0, 0, 0) && shows(&b, 2, 0, 0, 255));
	run(&b, 30 * S);
	CHECK(!b.out.cut);
	/* The lights show while the controller is asleep, and a short press flashes. */
	light_set(&b.d.light, 0x00, 0x11);
	set_button(&b, true);
	run(&b, 100 * MS);
	CHECK(shows(&b, 0, 255, 255, 0));
	set_button(&b, false);
	run(&b, 10 * MS);
	CHECK(shows(&b, 0, 0, 0, 0));
}

static void test_restart_not_carried_out(void)
{
	struct board b;

	group = "restart-recorded";
	power_on(&b);
	start(&b, true, false);
	run_to(&b, 200 * S);
	CHECK(b.d.restart_count == 0u && b.d.reason == RESTART_NONE);
	set_button(&b, true);
	run(&b, 30 * S);
	CHECK(!b.out.cut && b.d.restart_count == 1u);
	CHECK(b.d.reason == RESTART_BUTTON_HELD && b.d.restart_time == 210 * S);
	set_button(&b, false);
	run(&b, 1 * S);
	set_button(&b, true);
	run(&b, 11 * S);
	CHECK(!b.out.cut && b.d.restart_count == 2u && b.d.restart_time == 241 * S);
}

static void test_lockout(void)
{
	struct board b;

	group = "lockout";
	/* A press that began within the first 120 s never counts, however long it lasts. */
	power_on(&b);
	run_to(&b, 119 * S);
	set_button(&b, true);
	for (unsigned int i = 0; i < 60u; i++) {
		run(&b, 1 * S);
		CHECK(!b.out.cut && b.d.owner == OWNER_START && b.out.button);
	}
	set_button(&b, false);
	run(&b, 1 * S);
	/* The next one does. */
	set_button(&b, true);
	run(&b, 10 * S);
	CHECK(b.out.cut);

	/* A button that is down from the start never counts, until it is released. */
	power_on(&b);
	b.in.button = true;
	start(&b, true, true);
	run_to(&b, 300 * S);
	CHECK(!b.out.cut && b.d.owner == OWNER_START);
	set_button(&b, false);
	run(&b, 3 * MS);
	set_button(&b, true);
	run(&b, 20 * S);
	CHECK(!b.out.cut); /* a bounce is not a release */
	set_button(&b, false);
	run(&b, 1 * S);
	set_button(&b, true);
	run(&b, 11 * S);
	CHECK(b.out.cut);

	/* The first look at the button comes late: down since the start all the same. */
	power_on(&b);
	b.in.button = true;
	start(&b, true, true);
	b.now = 130 * S;
	poll(&b);
	run(&b, 20 * S);
	CHECK(!b.out.cut);

	/* Even if this code itself begins only after the lockout. */
	b.now = 130 * S;
	duties_init(&b.d, b.now, b.area, true, true, true);
	poll(&b);
	run(&b, 20 * S);
	CHECK(!b.out.cut && b.out.button);
}

static void test_supply(void)
{
	struct board b;

	group = "supply";
	power_on(&b);
	b.in.supply = false;
	start(&b, true, true);
	light_set(&b.d.light, 0x00, 0x01);
	light_set(&b.d.light, 0x14, 0x55);
	run_to(&b, 2 * S - 1u);
	CHECK(b.d.owner == OWNER_LINUX);
	for (unsigned int second = 2; second < 10u; second++) {
		run_to(&b, second * S + 250 * MS);
		CHECK(shows(&b, 0, 255, 0, 0) && shows(&b, 1, 255, 0, 0));
		run_to(&b, second * S + 750 * MS);
		CHECK(shows(&b, 0, 0, 0, 0));
	}
	/* The button comes before the supply. */
	run_to(&b, 200 * S);
	set_button(&b, true);
	run(&b, 100 * MS);
	CHECK(b.d.owner == OWNER_BUTTON && shows(&b, 0, 255, 255, 0));
	set_button(&b, false);
	run(&b, 100 * MS);
	CHECK(b.d.owner == OWNER_SUPPLY);
	/* It ends when the supply appears, and does not come back. */
	b.in.supply = true;
	run(&b, 1 * S);
	CHECK(b.d.owner == OWNER_LINUX && shows(&b, 0, 255, 255, 255));
	b.in.supply = false;
	run(&b, 10 * S);
	CHECK(b.d.owner == OWNER_LINUX && b.d.restart_count == 0u);

	/* A supply that comes in time shows nothing of its own. */
	power_on(&b);
	b.in.supply = false;
	start(&b, true, true);
	run_to(&b, 1 * S);
	b.in.supply = true;
	for (unsigned int i = 0; i < 20u; i++) {
		run(&b, 100 * MS);
		CHECK(b.d.owner == OWNER_START);
	}
}

static void test_fan_drive(void)
{
	struct board b;

	group = "fan-drive";
	power_on(&b);
	CHECK(b.out.fan_drive == 0u);
	for (unsigned int value = 0; value < 256u; value++) {
		fan_set(&b.d.fan, 0x30, (uint8_t)value);
		poll(&b);
		CHECK(b.out.fan_drive == value);
	}
	/* The minimum drive, the other fans and the kept registers do nothing. */
	fan_set(&b.d.fan, 0x30, 7);
	for (unsigned int reg = 0; reg < 256u; reg++) {
		if (reg != 0x30u) {
			fan_set(&b.d.fan, (uint8_t)reg, 0xFF);
		}
	}
	poll(&b);
	CHECK(b.out.fan_drive == 7u);

	/* With nobody writing the drive, the quiet speed after 5 minutes of supply. */
	power_on(&b);
	run_to(&b, 299 * S);
	CHECK(b.out.fan_drive == 0u);
	run_to(&b, 301 * S);
	CHECK(b.out.fan_drive == 51u && fan_get(&b.d.fan, 0x30) == 0u);
	/* It goes on through a reset, also while the supply is not yet seen. */
	b.in.supply = false;
	start(&b, false, true);
	CHECK(b.out.fan_drive == 51u);
	b.in.supply = true;
	run(&b, 3 * S);
	CHECK(b.out.fan_drive == 51u);
	/* Without the supply it ends, and the 5 minutes begin again. */
	b.in.supply = false;
	run(&b, 1 * S);
	CHECK(b.out.fan_drive == 0u);
	b.in.supply = true;
	run(&b, 299 * S);
	CHECK(b.out.fan_drive == 0u);
	run(&b, 2 * S);
	CHECK(b.out.fan_drive == 51u);
	/* A 0 from Linux ends it and is obeyed for as long as it stands. */
	fan_set(&b.d.fan, 0x30, 0);
	poll(&b);
	CHECK(b.out.fan_drive == 0u);
	run(&b, 1000 * S);
	CHECK(b.out.fan_drive == 0u && b.d.fan.drive_written);
	start(&b, false, true);
	run(&b, 1000 * S);
	CHECK(b.out.fan_drive == 0u && !b.d.fallback);
}

/* Light 0 is dim white and the others are off. */
static bool shows_start(const struct board *b)
{
	return b->d.owner == OWNER_START && shows(b, 0, 25, 25, 25) && shows(b, 1, 0, 0, 0) &&
	       shows(b, 2, 0, 0, 0) && shows(b, 3, 0, 0, 0);
}

static void test_sign_of_life(void)
{
	struct board b;
	struct light_regs fresh;
	struct saved older;
	uint32_t words[SAVED_PAYLOAD_WORDS];
	uint8_t got[32];

	group = "sign-of-life";
	power_on(&b);
	CHECK(shows_start(&b));
	run_to(&b, 1000 * S);
	CHECK(shows_start(&b));
	/* The registers read as ever. Reading is not a write, nor is one to no register. */
	light_regs_init(&fresh);
	light_write(&b.d.light, 0x80, NULL, 0);
	light_read(&b.d.light, got, 28);
	CHECK(memcmp(got, fresh.reg, 28) == 0);
	light_set(&b.d.light, 0x1C, 0xFF);
	poll(&b);
	CHECK(shows_start(&b));
	/* A reset of the MCU alone does not end it. */
	start(&b, false, true);
	CHECK(b.d.restored && shows_start(&b));

	/* A write to any register ends it, also with the value already there. */
	for (unsigned int reg = 0; reg < LIGHT_REGS; reg++) {
		power_on(&b);
		light_set(&b.d.light, (uint8_t)reg, fresh.reg[reg]);
		poll(&b);
		CHECK(b.d.owner == OWNER_LINUX && shows(&b, 0, 0, 0, 0));
		/* A reset does not bring it back, and the next power-on does. */
		start(&b, false, true);
		run(&b, 10 * S);
		CHECK(b.d.owner == OWNER_LINUX && shows(&b, 0, 0, 0, 0));
		start(&b, true, true);
		CHECK(shows_start(&b));
	}

	/* A reset that finds no good copy, or one from before this flag, stays dark. */
	memset(b.area, 0, sizeof(b.area));
	start(&b, false, true);
	CHECK(!b.d.restored && b.d.owner == OWNER_LINUX && shows(&b, 0, 0, 0, 0));
	saved_open(&older, b.area, true, words);
	memset(words, 0, sizeof(words));
	saved_put(&older, words);
	start(&b, false, true);
	CHECK(b.d.restored && b.d.owner == OWNER_LINUX && shows(&b, 0, 0, 0, 0));

	/* The countdown comes first, with its dark half dark, and then it returns. */
	power_on(&b);
	run_to(&b, 200 * S);
	set_button(&b, true);
	run(&b, 250 * MS);
	CHECK(shows(&b, 0, 255, 255, 0) && shows(&b, 1, 0, 0, 0));
	run(&b, 500 * MS);
	CHECK(shows(&b, 0, 0, 0, 0));
	set_button(&b, false);
	run(&b, 10 * MS);
	CHECK(shows_start(&b));
	/* Not if Linux wrote meanwhile. */
	set_button(&b, true);
	run(&b, 250 * MS);
	light_set(&b.d.light, 0x00, 0x01);
	set_button(&b, false);
	run(&b, 10 * MS);
	CHECK(b.d.owner == OWNER_LINUX && shows(&b, 0, 0, 0, 0));

	/* The same with the blink for a missing supply. */
	power_on(&b);
	b.in.supply = false;
	start(&b, true, true);
	run_to(&b, 2 * S - 1u);
	CHECK(shows_start(&b));
	run_to(&b, 2 * S + 250 * MS);
	CHECK(shows(&b, 0, 255, 0, 0));
	run_to(&b, 2 * S + 750 * MS);
	CHECK(shows(&b, 0, 0, 0, 0));
	b.in.supply = true;
	run(&b, 1 * S);
	CHECK(shows_start(&b));
}

int main(void)
{
	test_fan_registers();
	test_fan_speed();
	test_light_registers();
	test_light_steps();
	test_light_levels();
	test_blinking();
	test_dim_table();
	test_saving();
	test_button_follows();
	test_restart();
	test_restart_not_carried_out();
	test_lockout();
	test_supply();
	test_fan_drive();
	test_sign_of_life();
	printf("%u checks, %u failed\n", checks, failures);
	return failures == 0u ? 0 : 1;
}

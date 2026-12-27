// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Noah Christian
//
// Stock Bridge, measured to the microcontroller (MCU): an Arduino sketch
// for the Ventuno Q, built with the board's own Arduino core and Bridge
// library, that tools/bridgebench.py calls. See docs/notes/bench/bridge.md.
//
// Linux to MCU:  cov_bench_echo(bin) returns its argument;
//                cov_bench_sink(bin), sent as notifications, is counted;
//                cov_bench_count() returns that count and zeroes it.
// MCU to Linux:  cov_mcu_run(size, iters, notifies) queues a run that
//                loop() makes against the Linux-side cov_host_echo and
//                cov_host_sink; cov_mcu_result() reports it. Provided
//                methods run in the library's update thread, which also
//                reads the replies, so the calls cannot be made from one.

#include <Arduino_RouterBridge.h>

using Bytes = MsgPack::bin_t<uint8_t>;
using Words = MsgPack::arr_t<uint32_t>;

static const uint32_t MAX_ITERS = 500;

static volatile uint32_t sunk;

// The queued MCU-initiated run and its result. state: 0 idle, 1 queued,
// 2 running, 3 done.
static volatile uint32_t run_state, run_size, run_iters, run_notifies;
static uint32_t res_errors, res_min, res_median, res_p99, res_notify_us;
static uint32_t lat[MAX_ITERS];

Bytes echo(Bytes b) { return b; }

void sink(Bytes b)
{
	(void)b;
	sunk = sunk + 1;
}

uint32_t count()
{
	uint32_t n = sunk;
	sunk = 0;
	return n;
}

bool mcu_run(uint32_t size, uint32_t iters, uint32_t notifies)
{
	if (run_state == 1 || run_state == 2 || iters == 0 || iters > MAX_ITERS)
		return false;
	run_size = size;
	run_iters = iters;
	run_notifies = notifies;
	run_state = 1;
	return true;
}

Words mcu_result()
{
	Words w;
	uint32_t state = run_state;
	w.push_back(state);
	if (state == 3) {
		uint32_t v[] = { run_size, run_iters, res_errors, res_min, res_median,
				 res_p99, run_notifies, res_notify_us };
		for (uint32_t x : v)
			w.push_back(x);
	}
	return w;
}

static void sort_words(uint32_t *a, uint32_t n)
{
	for (uint32_t i = 1; i < n; i++) {
		uint32_t v = a[i], j = i;
		for (; j > 0 && a[j - 1] > v; j--)
			a[j] = a[j - 1];
		a[j] = v;
	}
}

static void do_run()
{
	Bytes payload;
	for (uint32_t i = 0; i < run_size; i++)
		payload.push_back((uint8_t)(i * 131u + 7u));
	uint32_t errors = 0, n = 0;
	for (uint32_t i = 0; i < run_iters; i++) {
		Bytes back;
		uint32_t t0 = micros();
		bool ok = Bridge.call("cov_host_echo", payload).result(back);
		uint32_t dt = micros() - t0;
		if (!ok || back != payload)
			errors++;
		else
			lat[n++] = dt;
	}
	sort_words(lat, n);
	res_errors = errors;
	res_min = n ? lat[0] : 0;
	res_median = n ? lat[n / 2] : 0;
	res_p99 = n ? lat[(n * 99) / 100 < n ? (n * 99) / 100 : n - 1] : 0;
	uint32_t t0 = micros();
	for (uint32_t i = 0; i < run_notifies; i++)
		Bridge.notify("cov_host_sink", payload);
	res_notify_us = micros() - t0;
}

void setup()
{
	Bridge.begin();
	Bridge.provide("cov_bench_echo", echo);
	Bridge.provide("cov_bench_sink", sink);
	Bridge.provide("cov_bench_count", count);
	Bridge.provide("cov_mcu_run", mcu_run);
	Bridge.provide("cov_mcu_result", mcu_result);
}

void loop()
{
	if (run_state == 1) {
		run_state = 2;
		do_run();
		run_state = 3;
	}
	delay(1);
}

/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Board input power from the Ventuno Q's INA232 monitor, for the Phase 8
 * benchmarks. Linux only: it reads the monitor's hwmon power1_input, in
 * microwatts, as an unprivileged user.
 *
 * The INA232 measures the whole board's input, so a kernel's cost is the
 * rise over an idle reading taken in the same run, never the raw value.
 * See docs/notes/bench/power.md, "What the reading covers".
 */
#ifndef COV_POWER_H
#define COV_POWER_H

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define POWER_SENSOR "ina232"

static char power_path[288];

/* Finds the monitor. Returns 0, or -1 when this board has none. */
static int power_open(void)
{
	DIR *d = opendir("/sys/class/hwmon");
	struct dirent *e;
	int found = -1;

	if (d == NULL) {
		return -1;
	}
	while (found != 0 && (e = readdir(d)) != NULL) {
		char name_path[288], name[64] = "";
		FILE *f;

		if (strncmp(e->d_name, "hwmon", 5) != 0) {
			continue;
		}
		snprintf(name_path, sizeof name_path, "/sys/class/hwmon/%s/name",
		         e->d_name);
		f = fopen(name_path, "r");
		if (f == NULL) {
			continue;
		}
		if (fgets(name, sizeof name, f) != NULL &&
		    strncmp(name, POWER_SENSOR, strlen(POWER_SENSOR)) == 0) {
			snprintf(power_path, sizeof power_path,
			         "/sys/class/hwmon/%s/power1_input", e->d_name);
			found = 0;
		}
		fclose(f);
	}
	closedir(d);
	return found;
}

/* One reading in watts, or a negative value on failure. */
static double power_read_w(void)
{
	FILE *f = fopen(power_path, "r");
	long long uw = -1;

	if (f == NULL) {
		return -1.0;
	}
	if (fscanf(f, "%lld", &uw) != 1) {
		uw = -1;
	}
	fclose(f);
	return uw < 0 ? -1.0 : (double)uw / 1e6;
}

static double power_now_s(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC_RAW, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* Running mean of readings taken at least POWER_PERIOD_S apart. */
#define POWER_PERIOD_S 0.05

struct power_mean {
	double sum, last_at;
	unsigned n, failed;
};

static void power_sample(struct power_mean *m)
{
	double t = power_now_s(), w;

	if (m->n != 0u && t - m->last_at < POWER_PERIOD_S) {
		return;
	}
	m->last_at = t;
	w = power_read_w();
	if (w < 0.0) {
		m->failed++;
	} else {
		m->sum += w;
		m->n++;
	}
}

static double power_value(const struct power_mean *m)
{
	return m->n ? m->sum / (double)m->n : -1.0;
}

/* Idle baseline: readings while sleeping for `seconds`. */
static double power_idle(double seconds, struct power_mean *m)
{
	double until = power_now_s() + seconds;
	struct timespec nap = { 0, (long)(POWER_PERIOD_S * 1e9) };

	memset(m, 0, sizeof(*m));
	while (power_now_s() < until) {
		power_sample(m);
		nanosleep(&nap, NULL);
	}
	return power_value(m);
}

#endif

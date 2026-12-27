<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on profiling with `perf`

How to count what the board's processor cores do, and see where a program
spends its time, with `perf`, the open profiler from the Linux kernel's own
source.

## Install

```sh
sudo apt install linux-tools-$(uname -r)
```

It needs `sudo` to run too: the board ships with
`/proc/sys/kernel/perf_event_paranoid` at 4, which keeps the counters from
ordinary users.

## Name the `armv8_cortex_a78` counters, on every core

Cores 0 to 3 are Cortex-A78C and 4 to 7 Cortex-A55. Pick one with `taskset`.
Count cycles and instructions:

```sh
sudo taskset -c 2 perf stat -e armv8_cortex_a78/cpu_cycles/,armv8_cortex_a78/inst_retired/,task-clock -- PROGRAM
```

See which functions take the time:

```sh
sudo taskset -c 2 perf record -e armv8_cortex_a78/cpu_cycles/ -- PROGRAM
sudo perf report
```

The same name works on the Cortex-A55 cores for these two events. An event
that only one kind of core has may count something else there.

## Two traps

Linux lists the counters of both kinds of core as covering all eight.

- **Plain `perf stat` counts wrongly.** It opens both sets on the same core,
  and one count comes out about double, with no warning.
- **`perf record` with `armv8_cortex_a55` records nothing.**

To check a result, divide the cycles by the `task-clock` time: more than the
core's maximum clock (`cpufreq/cpuinfo_max_freq`) means the count is wrong.

The measurements are in
[`MEASURED.md`](../../MEASURED.md#2026-12-25-the-processors-event-counters-through-perf).

<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Notes on `bench/power.h`

How the Phase 8 benchmarks read power. Each heading is a name a comment in
the source cites.

## What the reading covers

The Ventuno Q has a Texas Instruments INA232 current and power monitor on
an inter-integrated circuit (I2C) bus, which Linux exposes as a hardware
monitor named `ina232` with a `power1_input` file in microwatts. Any user
can read it. It read 20.08 V and 548 mA, 11.0 W, with the board idle and
powered through its Universal Serial Bus (USB) Type-C connector, so it
measures the **whole board's input power**: every processor, the memory,
the regulators' losses and anything plugged in.

So a single reading says nothing about one engine. The benchmarks take:

- **an idle reading** first: the mean of readings 50 ms apart over 5 s,
  with the program asleep;
- **a busy reading** per kernel: the mean of readings while that kernel
  runs back to back for `--hold` seconds;
- and report the **difference**, `delta_w`, as the power the kernel added.

The difference still includes everything the kernel makes the rest of the
board do: the central processing unit (CPU) core that feeds the digital
signal processor (DSP) or the graphics processing unit (GPU), the memory
traffic, and the clock rises that frequency scaling makes in response. That
is the cost a program actually pays to use the engine, and it is all a
monitor on the input can show.

Not shown: which rail the monitor's shunt sits on beyond what the reading
itself implies, or how fast the monitor averages. Readings closer together
than its averaging time repeat the same value, which lowers the number of
independent samples but not the mean.

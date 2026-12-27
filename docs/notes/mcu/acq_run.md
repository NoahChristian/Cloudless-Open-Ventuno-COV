<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Acquisition: the microcontroller's converters to Linux

How samples from the microcontroller unit's (MCU's) analog-to-digital
converters (ADCs) reach Linux through the `acq` seam, and how a reader can
tell that none went missing. The code is `mcu/src/acq_run.c` on the MCU, and
`host/covlink.c` and `python/cov/acqstream.py` on Linux; the measurements
are in [`docs/MEASURED.md`](../../MEASURED.md), "2026-12-18, Phase 6",
"2026-12-20, image 0.6.6: 16-bit samples written straight into frames, and
a second channel", and the entries for images 0.6.7 to 0.6.10.

## The signal path

| Stage | What | Why this and not something else |
|---|---|---|
| Pacing | TIM6, a basic timer, its update event as trigger output | Conversions start on a hardware edge, so the sample rate does not depend on what the processor is doing. Zephyr's own ADC driver starts each conversion from software, timed by a kernel timer. |
| Signal | DAC1, the digital-to-analog converter (DAC): channel 1 on PA4 (A0), and for a second channel channel 2 on PA5 (A1), each stepping its built-in triangle on an edge of TIM7, which counts with TIM6 a little behind it, from 0.6.11; on TIM6's own edge before ("The outliers") | A known input with nothing wired. A0's triangle climbs one code per timer event from 1536 to 2559 and back, repeating every 2046 samples; A1's climbs to 2047 and repeats every 1022, so channels read the wrong way round fail a reader's check. A1 is driven only during a run that reads it. |
| Conversion | ADC1 channel 18 on PA4; for a second channel, ADC2 channel 19 on PA5 in dual regular simultaneous mode, started by ADC1's trigger. 12 bits, 12.5 sampling cycles, or 6.5 above 2.4 MHz, clocked at a quarter of the 240 MHz bus clock, 60 MHz. Above 3.158 MHz on one channel, ADC1 and ADC2 both read PA4, in turn ("Two converters on one pin"), from 0.6.10 clocked by the second phase-locked loop (PLL2) for the rate asked ("The converters' clock") | Each converter reads the pin its DAC channel drives, both at the same instant. |
| Transfer | Channel 7 of the general-purpose direct memory access (GPDMA) controller, circular over two halves of one block each. One channel: ADC1's 16-bit data register. Two: the common data register, ADC1's code in its low half and ADC2's in its high half, 32 bits a set | The buffer then holds the samples exactly as the wire carries them: 16-bit, little-endian, interleaved by set. The processor sees one interrupt per half, never per sample. |
| Frame | At each half, that block's whole frame written into a transfer buffer by `shared/acqframe.h`: its headers, a copy of the half, a flag per set, the check field. Timed by the processor's cycle counter at that half and at the one before | The interval in every block is measured, not computed from the rate (`shared/acq.h`, invariant 1). No block is built in memory first; see `docs/notes/shared/acqframe.md`. |
| Buffers | 16 transfer buffers of 4096 bytes | The callback never waits for room. A block that finds every buffer waiting to be sent is dropped and counted. |
| Send | One buffer per main-loop pass, as one Universal Serial Bus (USB) transfer of numbered chunks on stream 3 | See below. |

Every block takes the next production number whether it is sent, dropped or
refused. A reader therefore sees each block it did not get as a gap in the
numbers, and compares the last number with the MCU's count.

A set is flagged clipped when any of its codes is 0 or 4095, the
converters' rails.

## Block size

A block holds at least 48 sets, and enough more to last a twentieth of a
second, up to what one frame carries: 330 sets of one channel, 198 of two.
So from 6.6 kHz with one channel, and from 3.96 kHz with two, every block is
as large as a frame allows. The count is even, so that each half of the DMA
buffer starts on a word, and the start reply gives it.

Larger blocks mean fewer callbacks: at 800 kHz one channel, 2424 a second
where image 0.6.5 took 16667 with blocks of 48. Each callback has costs
that do not depend on its size: reading the clock and the DMA's position,
judging the interval, writing the headers.

The twentieth of a second bounds the wait for the first block at low
rates. At 10 Hz a block of 48 sets still takes 4.8 s.

## Why a queue and not the depth-one slot

`shared/acq.h` offers a depth-one slot: latest wins, and a put never waits.
That suits a display. For streaming it loses a block every time the reader
pauses for longer than one block, and a Linux reader does pause: on 0.5.2,
5 of 1042 blocks were lost at 10 kHz, where a block lasts 4.8 ms. With the
64-block queue on 0.5.3, the same 10 kHz run peaked at 6 blocks queued.
The 16 transfer buffers of 0.6.6 hold 64 blocks of the largest size.

## Why several blocks per transfer

Phase 4 found that what one USB transfer costs depends on how deeply the
Linux processor sleeps between transfers: 0.72 megabytes (MB) per second
stock against 3.33 MB/s with deep idle held off, for the same frames. On
0.5.2, with one block per transfer, about 800 blocks a second reached Linux
whatever the rate.

From 0.6.6 a buffer is sent once it holds as many blocks as last 2 ms, and
at most four of the largest, which fill 4080 of its 4096 bytes. A block of
2 ms or longer goes alone. At 800 kHz one channel that is four blocks a
transfer, 606 transfers a second, where 0.6.5, which sent whatever was
queued as soon as the transfer in flight completed, sent about 8000 of one
or two blocks each. What Linux spends on the reader fell with the
transfers. When a run ends, the buffer being filled is sent as it is.

## Why one transfer per main-loop pass

0.5.3 sent until its queue was empty. At 400 kHz blocks arrived faster than
USB took them, the queue never emptied, and the main loop never got back to
reading requests, so the request to stop the run was never read. It took a
reset to end. 0.5.4 sends one transfer, wakes itself if blocks remain, and
returns; from then on stop was answered at every rate up to 1.2 MHz.

Until 0.6.6 the send waited up to 100 ms for the link to take the transfer.
It now does not wait: if the transfer before it is still in flight, the
main loop goes back to its other work, and the end of that transfer wakes
it (`mcu/src/usb_link.c`).

## When the main thread cannot run

If the callback ever took all of the processor, the main thread would
never read the request to stop, as 0.5.x did at 2.4 MHz. So the callback
counts its calls since the main thread last serviced the run, and after
4096 the run stops itself, as a run of a set number of blocks does. A link
that stalls does not trigger it: a block that finds every buffer waiting
wakes the main thread, which services the run whether or not the link
takes anything. On 0.6.6 the callback took 19.4% of the processor at the
highest rate with two channels.

The stop fired once, wrongly, on 0.6.7. There every block of a run was
refused on its interval (see "Two converters on one pin"). With nothing
waiting to be sent, nothing woke the main thread, so after 4096 callbacks
each of those runs stopped itself with the main thread idle. From 0.6.8 the
count starts again at each callback that finds no block waiting, because
then a main thread that has not run is not one that cannot.

## The ceiling on the rate

A conversion is its sampling time plus 12.5 cycles of the converters' 60
MHz clock, a quarter of the bus clock. PA4 and PA5 are slow channels, which
need at least 61 ns of sampling, so 6.5 cycles is the shortest sampling time
they take. TIM6 counts the 240 MHz bus clock, so a rate it paces is 240 MHz
divided by a whole number.

| Rate asked | Sampling | Converters | Rate delivered |
|---|---|---|---|
| to 2.4 MHz | 12.5 cycles, 25 a conversion | ADC1; for two channels ADC1 and ADC2 at the same instants | as asked |
| 2.4 to 3.158 MHz | 6.5 cycles, 19 a conversion | the same | as asked |
| 3.158 to about 6.4 MHz, one channel only, 0.6.7 to 0.6.9 | 6.5 cycles | ADC1 and ADC2 in turn on PA4 | 6.32 MHz, whatever was asked |
| 3.158 to 7.869 MHz, one channel only, 0.6.10 | 6.5 cycles | ADC1 and ADC2 in turn on PA4, clocked by PLL2 | as asked |
| above those | | refused with status 3 | |

3.158 MHz is 240 MHz / 76, one 19-cycle conversion. The third row is
measured, and is not what those images were written to do; see "Two
converters on one pin". The fourth is measured on 0.6.10, lossless at
every rate tried from 3.2 to 7.869 MHz; see "The converters' clock".

0.6.6 refused rates above 2 MHz. 0.6.7 took the sampling time to 6.5
cycles above 2.4 MHz and added the third row. Above 2 MHz on two channels
it then lost blocks, each dropped with every transfer buffer waiting to be
sent, so the link and not the converters set that limit. 0.6.8 lowered the
DMA interrupt's priority (see "Why the DMA interrupt ranks below USB's")
and was lossless to 2.4 MHz. From 0.6.9, with the USB controller moving
packets by its own DMA, two channels are lossless to 3.158 MHz, the
converters' limit at this clock.

Until 0.6.6 the processor set the limit. At 2.4 MHz the DMA callback, one
per 20 µs with blocks of 48 sets, left the main thread no time at all, and
the MCU answered nothing until reset. At 1.2 MHz it still answered, but
missed two halves, and every block it sent failed the shape check below;
why the shape broke was not traced. 800 kHz was the fastest rate measured
with neither problem. With blocks written in place, 0.6.6 was lossless at
every rate to 2 MHz, with one channel and with two, and every sample
checked at 2 MHz sat on its triangle.

## Two converters on one pin

Above 3.158 MHz on one channel, 0.6.7 and later read PA4 with both
converters in dual regular interleaved mode: ADC1 starts on the trigger,
and ADC2 starts a set delay after ADC1's sampling ends (RM0517, 30.4.18).
With 6.5 sampling cycles, the half cycle the manual adds, and the `DELAY`
field's 1 to 12 cycles, ADC2 trails ADC1 by 8 to 19 converter cycles, the
gap. The image asks for a gap of a quarter of the timer clocks a sample,
rounded; the smallest it takes is 10.

**Triggered, 0.6.7.** TIM6 triggered each pair, one trigger every two gaps.
The manual says a trigger that comes while a conversion is ongoing is
ignored, and a pair is converting for a gap plus 19 cycles after its
trigger. For triggers every two gaps to start every pair, the gap must
therefore be at least 19, which is one converter's own rate. Measured:
asked for 3.33 MHz, a gap of 18 with triggers every 36 cycles and each pair
busy for 37, every block was refused on its interval. Asked for 3.2 MHz,
which gives a gap of 19 and 3.158 MHz, every block arrived, none refused.
Every rate from 3.33 to 6 MHz was refused the same way.

**Continuous, 0.6.8 and 0.6.9.** So the converters were set to continuous
conversion and started by TIM6's first trigger alone. Every rate asked from
3.33 to 6 MHz then made about 95,700 blocks of 330 samples in 5 s, a block
every 52 µs: 6.32 million samples a second. That is two samples every 19
converter cycles at 60 MHz, each converter starting its next conversion as
its last one ends. The gap does not set the rate. It presumably sets only
how far ADC2's samples trail ADC1's, so that the spacing alternates the gap
and 19 minus the gap; that part is inferred and was not measured.

The MCU refuses a block whose measured interval is outside three quarters
to five quarters of the one the rate asked implies (`shared/acq.c`), and a
52 µs block is:

| Rate asked | Interval expected | On 0.6.9, of about 95,700 blocks |
|---|---|---|
| 3.33 to 4.29 MHz | 99 to 77 µs | every one refused |
| 4.62 MHz | 71.5 µs | 69,754 refused |
| 5 MHz | 66 µs | 48 refused |
| 5.45 and 6 MHz | 60.5 and 55 µs | none refused, and the run reports lossless |

The last row is the dangerous one: its blocks pass every check but carry
the rate asked, not the 6.32 MHz they were taken at. Times or frequencies
computed from them are wrong by 5 to 16%. Whether the samples themselves
are right was not shown: the DAC steps its triangle on TIM6's edge, which
in continuous mode no longer paces the samples, so the reader's values
check does not apply.

The pair's rate is two samples per conversion time of the converters'
clock: 2 x 60 / 19 MHz on 0.6.7 to 0.6.9. Other rates need another
converter clock, which is what 0.6.10 sets; see the next section.

## The converters' clock

Read from the reference manual RM0517 and the datasheet DS14971 on
2026-12-21; the image that acts on it, 0.6.10, was run the same day, in
[`docs/MEASURED.md`](../../MEASURED.md), "2026-12-21, image 0.6.10: the converters clocked by the second phase-locked loop while they take turns".

**Where it can come from.** In synchronous mode the converters divide the
bus clock by 1, 2 or 4; only by 4, 60 MHz, is under the datasheet's 75 MHz
ceiling for the converter clock. In asynchronous mode they take the kernel
clock that the reset and clock controller's (RCC's) `ADCDACSEL` selects:
the bus clock, the system clock, PLL2's R output, the 48 MHz crystal, or
an internal oscillator, then divide it by 1 to 256 (RM0517 30.4.3). PLL2
divides the crystal to a 1 to 16 MHz reference, multiplies it by a whole
number and a 13-bit fraction to 128 to 560 MHz, and divides that by R,
which must be even for the converters' 50% duty (RM0517 11.4.5 and the
kernel clock table's note 8). The board's devicetree sets only PLL1; USB
and the CAN controllers run from the crystal, so PLL2 is free. Zephyr's
clock driver can start PLL2 from devicetree; 0.6.10 programs it itself
instead, because its rate changes from run to run.

**What the clock decides.** Paced by TIM6, one converter or two at the same
instants, the timer sets the rate and the converter clock only the
ceiling: 3.158 MHz at 60 MHz, 3.95 MHz at 75 MHz. Taking turns, the clock
alone sets the rate, two samples every 19 cycles. The manual says an
asynchronous clock adds uncertainty to the instant a timer trigger takes
effect, from resynchronizing it to the converters' clock; that applies to
the paced modes and not to a continuous pair, which TIM6 only starts. So
0.6.10 leaves the paced modes on the bus clock divided by four and clocks only the pair from PLL2.

**What 0.6.10 does.** A one-channel rate above 3.158 MHz becomes a whole
number of timer clocks per pair of samples, `pair`, as every other rate is
a whole number of timer clocks per sample. The converter clock that makes
two samples every 19 cycles take exactly `pair` timer clocks is 19 x 240
MHz / `pair`, and PLL2's R output is set to it: a 12 MHz reference, R the
smallest even number keeping the oscillator at 128 MHz or more, and the
multiplier rounded to 1/8192. The datasheet's 75 MHz sets the smallest
`pair` at 61. Modeled over every `pair` the image takes, 61 to 151:

| `pair` | Rate | Converter clock | R | Multiplier |
|---|---|---|---|---|
| 61 | 7.869 MHz | 74.754 MHz | 2 | 12 + 3760/8192 |
| 76 | 6.316 MHz | 60.000 MHz | 4 | 20 |
| 77 | 6.234 MHz | 59.221 MHz | 4 | 19 + 6064/8192 |
| 96 | 5.000 MHz | 47.500 MHz | 4 | 15 + 6827/8192 |
| 151 | 3.179 MHz | 30.199 MHz | 6 | 15 + 814/8192 |

Every clock is within 4.7 parts in a million of its target. With a fraction,
PLL2 dithers its oscillator to make the average; the datasheet gives about
25 ps of period jitter for the PLL and no figure for the fractional mode.
The reply's prescaler and reload describe `pair` timer clocks a trigger and
2 samples a trigger, so a reader computes the rate the converters take
without change. TIM6 still triggers once a pair, which steps the triangle
once a pair, and the samples climb half a code each, two to a step. The
gap from ADC1 to ADC2 is fixed at 10 cycles, the smallest 0.6.9 took. While
PLL2 is stopped and changed, the converters are synchronous and the kernel
clock selection is on the bus clock, so neither the converters nor the DAC,
which shares that selection, is left without a clock.

**The channels' own limits.** The datasheet's 2.30 million samples a second
for a slow channel at 12 bits is one worked case, 2.5 sampling cycles at
35 MHz, not a ceiling. What binds is the converter clock's 75 MHz and the
minimum sampling time, which grows with the source's resistance (Table 97,
12 bits):

| Source | Fast channel | Slow channel |
|---|---|---|
| 47 ohm | 37.5 ns | 61.2 ns |
| 220 ohm | 65.4 ns | 78.6 ns |
| 470 ohm | 117 ns | 123 ns |

6.5 cycles at 60 MHz is 108 ns, and at 74.75 MHz 87 ns. The DAC's output
resistance, which is the source here, has not been found. Fast channels are
inputs 0 to 5 of each converter. The board's variant overlay puts A0 to A5
on PA4, PA5 and PE12 to PE15, all slow. On the 25-pin block, D44 is PA0, D46
PA1 and D41 PA6: inputs 0, 1 and 3 of ADC1 and ADC2, which both converters
can read in turn. D6 is PB2, ADC3's input 0. None carries the DAC, so a fast
channel would be tested with a wire from A0. At 65 MHz a fast channel takes
2.5 sampling cycles, 38.5 ns, 15 cycles a conversion: 4.33 MHz from one
converter, 8.67 MHz from a pair, by arithmetic only.

**The DAC.** `ADCDACSEL` clocks the DAC as well as the converters: on the
board, a paced run changed with PLL2's frequency, which nothing else in it
uses (see "The outliers"). The image sets the DAC's slowest update timing,
for a clock above 160 MHz: 7 cycles, 94 ns at 74.75 MHz and 232 ns at 30.2
MHz, inside a pair's 254 to 629 ns.

**On the board.** Taking turns, 0.6.10 was lossless at 3.2, 4, 5, 6.25,
7, 7.8 and 7.869 MHz, with no block refused on its interval, and each run's
block count gave its reply's rate to within 0.03%. Asked for 6.25 MHz it
ran at 6.234 MHz, 480 MHz / 77; 7.9 MHz rounds to 7.869 MHz and ran there,
and 8 MHz was refused. The paced modes were unchanged at 1, 2 and 3.158 MHz
on one and two channels, and runs alternating between the two kinds of
clock were all lossless.

The triangle's values check failed on many blocks, paced and taking turns.
Recorded blocks follow the triangle at 1 code a sample paced and half a
code taking turns, so the rate and the step agree; what breaks the check's
48-code bound is single samples. The cause is traced in the next section.
The entry is in [`docs/MEASURED.md`](../../MEASURED.md), "2026-12-21, image
0.6.10: the converters clocked by the second phase-locked loop while they
take turns".

## The outliers

Traced on 0.6.10 from recorded blocks, without a flash.

**Where they are.** Each sample was compared with a straight line through
its 32 neighbors. In a paced run the error has a period of 8 samples: odd
samples sit on the line, every second sample reads about 7 codes low,
every fourth about 17 and every eighth 30 to 40. That is the count of the
DAC's bits that flip at the step before the sample, the DAC's glitch as a
step carries. The outliers are spread evenly through each block, 8.5 to 9%
of samples in every eighth of a block at 2 MHz, and fall high and low in
equal numbers, so they are not bursts of interference from the transfers.
Classed by code instead of by index, the largest errors fall on every
eighth code, low as the triangle climbs and high as it falls: the pattern
Phase 6 recorded as every eighth code reading about 20 low, at 1 and 10
kHz.

**What sets their size.** Paced, the converter and the DAC start from the
same TIM6 edge. The converter samples from about 2 of its cycles after it,
35 ns, for its sampling time; the DAC steps a fixed 7 of its own clock
cycles after it, and the step's glitch is in the sample when it comes too
close to the end of that window. The DAC's clock is `ADCDACSEL`'s, which
0.6.10 left on PLL2 after a run that took turns, at that run's frequency.
The window's end and the step, from those figures, against what the
values check found:

| Sampling window closes | DAC step | Rate, after a run at | Blocks failing |
|---|---|---|---|
| about 243 ns, 12.5 cycles | 94 ns, PLL2 at 74.75 MHz | 1 MHz, 7.869 MHz | 0 of 968; 12 of 920 repeated; 1 of 3,240 |
| about 243 ns | 94 ns | 2 MHz, 7.869 MHz | 0 of 1,072 |
| about 243 ns | 117 ns, 60 MHz | 1 MHz, 6.316 MHz | 644 of 974 |
| about 243 ns | 147 ns, 47.5 MHz | 1 MHz, 5 MHz | 1,009 of 1,024 |
| about 243 ns | 147 ns | 100 kHz and 2.4 MHz, 5 MHz | 152 of 152; 1,168 of 1,168 |
| about 243 ns | 230 ns, 30.4 MHz | 1 MHz, 3.2 MHz | 1,076 of 1,076 |
| about 143 ns, 6.5 cycles | 94 ns | 3.158 MHz, 7.869 MHz | 3,992 of 3,992 |
| about 143 ns | 147 ns, just after it closes | 2.424 and 3 MHz, 5 MHz | 389 of 1,188; 407 of 912 |

The window's end and the step are from the clock settings, not measured.
Within those, the rate itself does not matter: 100 kHz, 1 MHz and 2.4 MHz
after the same run gave the same root mean square (RMS) error, 14.2 codes.
Before 0.6.10 the DAC always ran from the 240 MHz bus clock, its step 29
ns after the edge, about 214 ns before a 12.5-cycle window closes, and
0.6.6 found every sample at 2 MHz on its triangle. Against a 6.5-cycle
window the same step comes about 114 ns before the close, nearer than the
117 ns step above, which failed most blocks; so paced rates above 2.4 MHz
are expected to fail the check on the bus clock too. 0.6.9 never checked
them.

**Taking turns** the converters run freely against the DAC's step, so some
sample always lands on it: at 5 MHz the RMS error was 12.3 codes with no
pattern by index, and the largest 60.

**0.6.11** steps the DAC from TIM7 instead, which counts with TIM6 from
the same prescaler and reload, its counter started short of a period so
that it updates a fixed lag after each of TIM6's: 36 timer clocks with
6.5 sampling cycles and 60 with 12.5. The DAC then moves 8 timer clocks
after the window's latest end, from the datasheet's 2.25-cycle trigger
latency and the DAC's 7 cycles. It also puts `ADCDACSEL` back on the bus
clock for every run that does not take turns. On the board, every paced
run passed the values check, from a fresh start and after a run that took
turns at 3.2 MHz:

| Paced, one channel | RMS error and largest, 0.6.10 | 0.6.11 |
|---|---|---|
| 1 MHz | 12.0 to 16.5 codes, 43 to 60 | 1.2 codes, 5.8 |
| 2.4 MHz | 14.2, 51.5 | 1.3, 6.4 |
| 2.424 MHz | 11.2, 47.4 | 1.3, 6.6 |
| 3.158 MHz | every block failing | 6.5, 23.7 |

At 3.158 MHz the step has about 42 timer clocks, 175 ns, before the next
window opens, and alternate samples still sit about 4.5 codes either side
of the line. Taking turns is unchanged: some sample still lands on each
step, and 336 to 940 blocks in about 1,500 to 2,000 failed the check at
3.2, 5 and 7.869 MHz. The entry is in
[`docs/MEASURED.md`](../../MEASURED.md), "2026-12-21, image 0.6.11: the
digital-to-analog converter stepped by its own timer, after the sample".

## Why the DMA interrupt ranks below USB's

On 0.6.7, two channels lost blocks above 2 MHz: 13,042 of 60,621 at 2.4
MHz, each dropped with every transfer buffer waiting to be sent, and with
no DMA or converter overrun. The GPDMA's and the USB controller's
interrupts had the same priority. Without its DMA engine, the USB
controller is refilled packet by packet from its interrupt handler, which
then waits while the DMA callback writes a frame; the change below was made
for that reason, and the reason itself was not observed.

Written over Serial Wire Debug (SWD) into the running 0.6.7, the priority
of GPDMA channel 7's interrupt one below USB's:

| Two channels | Dropped, same priority | Dropped, DMA one lower |
|---|---|---|
| 2.4 MHz | 13,042 of 60,621 | none of 60,620 |
| 3 MHz | 25,514 of 75,768 | 4,365 of 75,773 |
| 3.158 MHz | 29,588 of 79,756 | 11,959 of 79,751 |

0.6.8 sets it in the devicetree for all eight GPDMA1 channels, and its
sweep repeated the result: lossless at 2.4 MHz, 8,320 and 12,005 dropped
at 3 and 3.158 MHz. The callback can wait: each half of its circular buffer
lasts a block, at least 52 µs, before the GPDMA writes over it, and no run
since has counted a DMA overrun.

## How a reader checks the values

The first check written assumed neighboring samples differ by about one
code. They do not: captured at 1 and 10 kHz, the triangle is there and
climbs one code per sample, but every eighth code reads about 20 low, the
same at both rates. That was the DAC's step glitch, caught by a converter
sampling from the same edge the DAC stepped on; with the step moved after
the sample on 0.6.11, the largest distance from the line at 1 MHz is 6
codes ("The outliers").

`cov.acqstream` fits each channel's triangle phase and offset once, from the
first block. It then predicts every later block from its number alone,
because block N holds sets N x S to N x S + S - 1 of one continuous
triangle, where S is the run's sets per block from the start reply. A block
fails when, on any channel, its median distance from the prediction exceeds
24 codes or its largest exceeds 48. Every captured block passed; nine in
ten samples sat within 20 codes and the largest within 33. A block given a
number one off sits S codes away on a straight stretch and fails, which the
reader's selftest checks with S of 48. So the values check also catches a
block filed under the wrong number.

On a straight stretch, a phase d later with an offset d lower fits equally
well, so the fit takes the smallest offset. The converters' offset is a few
codes: A0 read 1533 to 1536 with the DAC held at 1536.

## The verb

`acq`, 0x09, on the bulk link only: start at a rate, stop, or report
counters. The layout is in [`docs/PROTOCOL.md`](../../PROTOCOL.md).
Starting holds the DAC still and reads each channel's pin once, so the
reply carries the loopback check before any block is sent.

The start request's tenth byte, the channel count, is new in 0.6.6, and a
request without it asks for one channel, as before. The reply keeps the 18
bytes it had, then adds the channel count, the blocks' layout byte, and for
each channel its reading with the DAC held and its triangle's amplitude.
From 0.6.7 the reply ends in one more byte: the samples each timer trigger,
and each step of the triangle, yields, which is 2 while the converters take
turns and 1 otherwise. `covlink` and `cov.acqstream` read every form of
the reply.

From 0.6.14 the verb has three more operations: op 3 stops a run and turns
the DAC off, op 4 collects from the pins it names and leaves the DAC alone,
and op 5 starts, stops or reports the test signal. A collect's reply is
the start's, then its pins, then the DAC's state, so a host knows which
pins it got and whether the test signal is on them. Each length the reply
can take is distinct from every other, so a reader tells them apart by
length alone. See "The test signal on its own" and "Choosing the pins".

## The test signal on its own

Until 0.6.14 every run drove the DAC's test triangle onto the pins it read,
so no signal from outside could be measured. From 0.6.14 the test signal
is its own operation, op 5, and a collect, op 4, only collects: it never
starts, stops or changes the DAC. The start of every image before, op 1,
stays as the legacy form, byte for byte, so hosts written for it keep
working; it still takes the DAC over, and stops op 5's signal to do so.

The DAC's two channels reach PA4 (A0) and PA5 (A1) and no other pin, so op
5 drives those two only. Someone streaming A3 applies either the test
signal, through a wire from A0 or A1, or a signal of their own.

Op 5 sets TIM7 alone to the rate asked, with the prescaler and reload a
run at that rate would take, and steps each channel's triangle on its
edges, at the amplitude asked: 2^n - 1, which is what the DAC's triangle
generator draws, from 1 to 2047, so the base, 1536, plus the amplitude
stays inside 12 bits. A triangle of amplitude A repeats every 2 x A steps.
Stopping it, or op 3, stops TIM7 and switches both channels off with their
triggers and their triangle generation; the pins stay in analog mode, so
the converters still read them. A request while a legacy run holds the DAC
is refused, status 5, rather than taking the DAC from under it.

TIM6 paces a collect and TIM7 the test signal, so their phases are not
tied as a legacy run ties them ("The outliers"): the test signal may step
while a sample is taken. Both count the same 240 MHz clock, so when one of
the test signal's steps lasts exactly k of the run's timer periods the two
keep a fixed phase, and a reader can predict the triangle from block
numbers: k x per_trigger samples a step, the phase fitted once from the
first block. The collect's reply carries both timers' prescaler and reload,
so the reader works out k itself. `cov acqstream` and `cov blocks` judge a
channel then and say `shape=checked`; when no whole k fits, or the test
signal is not on the pin, `shape=unchecked`, and `shape=partial` for a pair
of which one is judged. A collect's probe reads the pin as it is, and is
not judged.

On the board, 2026-12-21, with `cov dac start --pins A0` at 1 MHz and at
500 kHz, a collect on A0 at 1 MHz was judged, 30 blocks each, with no block
off the triangle. Whether an unaligned step costs a sample its check at
higher rates, as it did a legacy run's before 0.6.11, has not been
measured.

The first 0.6.14 flashed had a fault here. A legacy run kept its claim on
the DAC after it ended, and neither op 3 nor op 5 cleared it, so the next
collect's stop turned off TIM7 under op 5's test signal: the DAC held its
level, and the reply said so, `test=held:A0`, while `cov dac status`,
asked before the collect, had said on. The run now gives the claim up when
it ends or is stopped.

Before 0.6.14 was finished it had a start flag that left the DAC off for
one run. The separate call does the same, on any pin, and the flag was
taken out before the image was ever flashed.

A channel switched off leaves its pin undriven: with the triangle stopped,
A0 on a divider and A1 pulled to ground each read the voltage their
resistors set, and nothing else on the board drove them
([`MEASURED.md`](../../MEASURED.md), "2026-12-21, image 0.6.14: A0 and A1
undriven with the test signal stopped").

## Choosing the pins

A collect names one pin or two, by Arduino number. Which converter reads
which pin is fixed in the chip: a pin is an input of ADC1 and ADC2 alike,
at the same input number on each, or of ADC3 alone, or of none. The map
the image uses, from STMicroelectronics' (ST's) pin tables in Zephyr
(`modules/hal/stm32/dts/st/h5/stm32h5f5ljhxq-pinctrl.dtsi`, the `adc*_inp*`
entries) and Arduino's names for the pins
([`docs/PROVENANCE.md`](../../PROVENANCE.md)):

| Pin | Port | ADC1 and ADC2 input | ADC3 input | Fast input |
|---|---|---|---|---|
| A0 | PA4 | 18 | | no |
| A1 | PA5 | 19 | | no |
| A2 | PE12 | | 6 | no |
| A3 | PE13 | | 7 | no |
| A4 | PE14 | | 8 | no |
| A5 | PE15 | | 9 | no |
| D2 | PB0 | 9 | | no |
| D3 | PB1 | 5 | | yes |
| D6 | PB2 | | 0 | yes |
| D36 | PE7 | | 1 | yes |
| D38 | PE8 | | 2 | yes |
| D41 | PA6 | 3 | | yes |
| D44 | PA0 | 0 | | yes |
| D46 | PA1 | 1 | | yes |
| D48 | PA2 | 14 | | no |
| D50 to D53 | PC0 to PC3 | 10 to 13 | | no |

Arduino's own overlay for this board agrees for A0 to A5: its
`io-channels` are ADC1 inputs 18 and 19 and ADC3 inputs 6 to 9, with
`adc3_inp6_pe12` to `adc3_inp9_pe15` in its pin control. D23, PF14, is
ADC2's input 6 alone; no mode here samples ADC2 by itself, so it is left
out. Inputs 0 to 5 of each converter are its fast ones (the datasheet,
and "The converters' clock" above). Input 0 reaches its pin only through
a switch in each converter's option register, which ST's low-layer helper
says must be set to use it; the image sets it for ADC1 and ADC3 at start.
ADC2's input 0 is switched by ADC1's register, so that one covers both.

What each choice allows:

- **One pin on ADC1 and ADC2**: ADC1 alone to 3.158 MHz, and above that
  both in turn on the same pin, as for A0, to 7.869 MHz.
- **Two pins**: two different pins both converters reach, ADC1 on the first
  and ADC2 on the second at the same instants, to 3.158 MHz. A pin only
  ADC3 reaches cannot be one of a pair, since no second converter can read
  it at the same instant.
- **One pin on ADC3**: ADC3 alone, its own DMA request and data register,
  triggered by TIM6, to 3.158 MHz. ADC3 has no partner to take turns with.

Every input is sampled for at least 6.5 cycles, which fast and slow inputs
both take ("The channels' own limits" above), so a pin's fastest rate
depends only on the converters that reach it. A fast input could take 2.5
cycles and go faster alone; that is not used. A rate a chosen pin cannot
reach is refused with the reason, never scaled to one it can.

Each pin is set to analog mode before the run, which is how the chip
leaves it at reset and how the `gpio` verb leaves a released pin. The
`gpio` verb and a collect each refuse a pin the other holds: a collect a
pin `gpio` has in any other mode, and `gpio` a mode change on a pin a live
run samples. A pin wired to something that drives it has two drivers when
`gpio` makes it an output, and a run reading it would read that, so
neither takes it from the other silently.

TIM6 triggers ADC3: collects on A3 at 3.158 MHz and on D6 at 1 MHz ran
lossless at the rates asked ([`MEASURED.md`](../../MEASURED.md),
"2026-12-21, image 0.6.14"), and a 1 MHz sine on A3 came through at its
own frequency ("2026-12-21, image 0.6.14: a 1 MHz sine on A3"). Read but
not tried: that the switch for ADC3's input 0 connects D6's pin. The
project takes A3, A0 and A1 as proof points for the pin map and does not
check each pin.

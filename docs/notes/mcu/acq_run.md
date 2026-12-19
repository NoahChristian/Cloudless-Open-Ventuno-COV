# Acquisition: the microcontroller's converter to Linux

How samples from the microcontroller unit's (MCU's) analog-to-digital
converter (ADC) reach Linux through the `acq` seam, and how a reader can
tell that none went missing. The code is `mcu/src/acq_run.c` on the MCU and
`tools/acqstream.py` on Linux; the measurements are in
[`docs/MEASURED.md`](../../MEASURED.md), "2026-12-18, Phase 6".

## The signal path

| Stage | What | Why this and not something else |
|---|---|---|
| Pacing | TIM6, a basic timer, its update event as trigger output | Conversions start on a hardware edge, so the sample rate does not depend on what the processor is doing. Zephyr's own ADC driver starts each conversion from software, timed by a kernel timer. |
| Signal | DAC1 channel 1, the digital-to-analog converter (DAC), on PA4 (A0), stepping its built-in triangle on the same TIM6 edge | A known input with nothing wired. The triangle climbs one code per timer event from 1536 to 2559 and back, repeating every 2046 samples. |
| Conversion | ADC1 channel 18 on PA4, 12 bits, 12.5 sampling cycles, clocked at a quarter of the 240 MHz bus clock, 60 MHz | Reads the pin the DAC drives. |
| Transfer | Channel 7 of the general-purpose direct memory access (GPDMA) controller, circular over a 96-sample buffer | Two halves of 48 samples. The processor sees one interrupt per half, never per sample. |
| Block | At each half, one `acq` block of 48 samples, timed by the processor's cycle counter at that half and at the one before | The interval in every block is measured, not computed from the rate (`shared/acq.h`, invariant 1). |
| Queue | 64 encoded blocks of 256 bytes | The callback never waits for room. A block that finds the queue full is dropped and counted. |
| Send | Up to 4096 bytes of queued blocks per Universal Serial Bus (USB) transfer, one transfer per main-loop pass, as numbered chunks on stream 3 | See below. |

Every block takes the next production number whether it is sent, dropped or
refused. A reader therefore sees each block it did not get as a gap in the
numbers, and compares the last number with the MCU's count.

## Why a queue and not the depth-one slot

`shared/acq.h` offers a depth-one slot: latest wins, and a put never waits.
That suits a display. For streaming it loses a block every time the reader
pauses for longer than one block, and a Linux reader does pause: on 0.5.2,
5 of 1042 blocks were lost at 10 kHz, where a block lasts 4.8 ms. With the
64-block queue on 0.5.3, the same 10 kHz run peaked at 6 blocks queued.

## Why several blocks per transfer

Phase 4 found that what one USB transfer costs depends on how deeply the
Linux processor sleeps between transfers: 0.72 megabytes (MB) per second
stock against 3.33 MB/s with deep idle held off, for the same frames. On 0.5.2, with one block per
transfer, about 800 blocks a second reached Linux whatever the rate. Packing
the queue into transfers of up to 4096 bytes means a reader that falls
behind is handed more blocks per transfer, not more transfers.

## Why one transfer per main-loop pass

0.5.3 sent until its queue was empty. At 400 kHz blocks arrived faster than
USB took them, the queue never emptied, and the main loop never got back to
reading requests, so the request to stop the run was never read. It took a
reset to end. 0.5.4 sends one transfer, wakes itself if blocks remain, and
returns; from then on stop was answered at every rate up to 1.2 MHz.

## The ceiling on the rate

The converter itself could take 2.4 million samples per second. At 2.4 MHz the DMA callback,
one per 20 µs, left the main thread no time at all, and the MCU answered
nothing until reset. At 1.2 MHz it still answered, but missed two halves,
and every block it sent failed the shape check below; why the shape broke
was not traced. 800 kHz is the fastest rate measured with neither problem,
so the MCU refuses anything faster.

## How a reader checks the values

The first check written assumed neighboring samples differ by about one
code. They do not: captured at 1 and 10 kHz, the triangle is there and
climbs one code per sample, but every eighth code reads about 20 low, the
same at both rates. So the cause depends on the code, not on timing; whether
it is the DAC or the ADC was not traced.

`acqstream.py` fits the triangle's phase and offset once, from the first
block. It then predicts every later block from its number alone, because
block N holds samples 48N to 48N+47 of one continuous triangle. A block
fails when its median distance from the prediction exceeds 24 codes or its
largest exceeds 48. Every captured block passed; nine in ten samples sat
within 20 codes and the largest within 33. A block given a number one off
sits 48 codes away on a straight stretch and fails, which the reader's
selftest checks. So the values check also catches a block filed under the
wrong number.

On a straight stretch, a phase d later with an offset d lower fits equally
well, so the fit takes the smallest offset. The converters' offset is a few
codes: A0 read 1533 to 1536 with the DAC held at 1536.

## The verb

`acq`, 0x09, on the bulk link only: start at a rate, stop, or report
counters. The layout is in [`docs/PROTOCOL.md`](../../PROTOCOL.md).
Starting holds the DAC still and reads A0 once, so the reply carries the
loopback check before any block is sent.

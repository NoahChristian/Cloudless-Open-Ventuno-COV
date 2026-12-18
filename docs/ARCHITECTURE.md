# Architecture

Two processors on the Ventuno Q: a Linux system on chip (SoC) and an STM32
microcontroller (MCU). This project makes the MCU's firmware, the link
between the two, and the Linux side of that link fully open, while the
vendor's own stack keeps working beside it.

## The stock arrangement

```
Linux SoC                                     STM32 MCU
---------                                     ---------
App Lab / arduino-app-cli (GPL-3.0)
app_utils + Bricks, in containers (MPL-2.0)
arduino-router (GPL-3.0)  <-- Bridge, MessagePack-RPC -->  Arduino_RouterBridge (MPL-2.0)
                                                           Arduino Zephyr core (Apache-2.0)
            USB CDC-ACM, high speed
```

RPC is remote procedure call. USB CDC-ACM is the Universal Serial Bus
communications device class that presents the link as a serial port.

## What this project adds

```
Linux SoC                                     STM32 MCU
---------                                     ---------
MIT Python package, user space                this project's Zephyr image (MIT)
  transport client, whoami, acq reader,         linkverb  -> whoami, page, acq, ...
  page proxy                                    linkframe
  linkframe (the same C, or its mirror)
            USB vendor interface, bulk endpoints,
            beside the CDC interface stock Bridge uses
loader: signed image over SWD, gate, keep or revert
```

SWD is Serial Wire Debug.

Design points, each carried from a prior bring-up where it was paid for:

- **One framing layer, independent of the byte pipe.** Everything above it
  is portable C, tested once on the host.
- **The vendor path keeps working.** The CDC interface stays in the
  composite device beside this project's vendor interface.
- **The MCU has its own reset line.** A Linux reboot does not reset it, so
  link state can survive one side restarting. A boot-time unit reads
  identity first and resets only if the MCU is silent.
- **A gate marks an image good**, nothing else: the image answers
  `whoami` with the build that was flashed, and the length gate passes.
- **Wait on edges, never poll.** Handshake lines raise interrupts.

## Where things live

| Path | What |
|---|---|
| `shared/` | Portable C, standard library only, built for the MCU and the host |
| `vendor/` | Third-party code, unmodified, pinned by hash |
| `mcu/` | The MCU firmware (Phase 3) |
| `tools/` | Host tools and selftests |
| `tests/host/` | The host build of the shared libraries' selftests |
| `bench/` | Programs cross-built for a board's Linux side and its compute digital signal processor (DSP), to produce the numbers in `docs/MEASURED.md` |
| `docs/` | The evidence: measurements, provenance, licensing, plan |

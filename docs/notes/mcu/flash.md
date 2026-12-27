<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Writing the microcontroller from Linux

Phases 2 and 3 of [`docs/PLAN.md`](../../PLAN.md): Linux writes the Ventuno Q's
microcontroller unit (MCU) only from a signed image, checks what landed,
and keeps it only if the MCU then answers. The tools are
`tools/mcuimg.py` (the image format, signing and verifying) and
`tools/mcuflash.py` (everything that touches the chip, run on the board).
What they did on the board is in the 2026-12-18 entries of
[`MEASURED.md`](../../MEASURED.md).

## The key

One Elliptic Curve Digital Signature Algorithm (ECDSA) P-256 key, made
for this project with `mcuimg.py keygen`. The public half is
`keys/mcu-sketch-p256.pub.pem` and is the only half that goes on the
board. The private half lives outside the repository, and `keygen`
refuses a path inside it. Losing the private key means no new image can
be written by these tools; it does not stop the MCU or undo what is on
it, and a new key pair is a new public key file and nothing else.

## The image

A `.covimg` file is a manifest, the sketch exactly as the Arduino core
builds it (`.elf-zsk.bin`), and a signature over both; the layout is in
the docstring of `tools/mcuimg.py`. The manifest names the target, the
address (0x08100000, the sketch region), the size, the SHA-256 of the
sketch, a name, and the health method, or none.

The sketch is an executable and linkable format (ELF) file. The core's
sketch tool writes the file's length and Arduino's Universal Serial Bus
(USB) vendor ID, 0x2341, into the padding of the ELF identification
bytes, and both `sign` and `verify` require them, so a file that is not
a sketch is refused before it is signed and again before it is written.

## The refusals

Each is a distinct code, each is planted in `mcuimg.py --selftest`, and
the first three were also rehearsed on the board:

| Code | Means | Touches the chip |
|---|---|---|
| `bad-signature` | not signed by this key, or altered since (one bit is enough) | no |
| `bootloader-differs` | the bootloader on the chip is not the one the board's core ships | read only |
| `no-rollback` | the sketch region holds no readable sketch, so a revert would have nothing to write | read only |
| `bad-magic`, `truncated`, `trailing-bytes` | not a whole `.covimg` file | no |
| `bad-manifest`, `wrong-target`, `wrong-address`, `size-mismatch`, `hash-mismatch`, `too-large`, `not-a-sketch` | signed, but not something this tool writes | no |

The signature is checked before the manifest is read, so nothing a
manifest says is acted on unless the key signed it.

## A flash, step by step

1. Verify the file. A refusal exits 2 and nothing is touched.
2. One OpenOCD session: the bootloader on the chip against the shipped
   image, and the sketch header. A bootloader that differs exits 2.
3. Read the current sketch out, by the length in its header, and save it
   in `~/.local/state/cov-mcu/rollback.bin`. If this tool wrote that
   image, its health method comes with it.
4. Write the new image to the sketch region only.
5. A separate OpenOCD session reads the region back; its SHA-256 must
   equal the manifest's. OpenOCD's own verify is not used for this, so the
   check does not rest on the tool that did the write.
6. The health gate: call the manifest's method through the router with
   16 random bytes until they come back, for 20 s. An image with no
   health method is gated by the read-back alone.
7. Kept: exit 0. Otherwise the rollback is written and read back the same
   way and its own health checked, exit 1. If the revert's read-back
   fails, exit 3, and the message says the chip holds neither image.

Each run prints the kernel's `boot_id` and uptime at its start and end; the
same `boot_id` and a larger uptime show that Linux was not restarted.

**One level of rollback.** Every flash replaces `rollback.bin` with what it
found on the chip. The stock factory sketch stays recoverable from the
Phase 1 flash backup: it is bytes 0x100000 to 0x115348 of `bank0.bin`,
signed like any other image with no health method.

**Every session connects halted at the reset vector** (`reset halt`),
before any image code runs. OpenOCD's flash routine runs from static random-access memory (SRAM), and an
image that turns on the memory protection unit (MPU) marks SRAM
non-executable. Phase 2 connected with `reset` then `halt`, which let the
image run first; that worked under Arduino's bootloader, and every write
timed out once this project's own image was on the chip.

## Own images

Phase 3's image (`mcu/`, target `ventunoq-mcu-app`) goes at 0x08000000 in
place of Arduino's bootloader, so `flash` differs in four steps:

- **Step 2: no bootloader is required, and the router must be stopped.**
  The router opens `/dev/ttyACM0` by name, which is the name the own
  image's port takes. Four units are involved, and stopping the router
  alone is undone within seconds: it restarts itself
  (`Restart=always`), `arduino-app-cli` wants it, and
  `arduino-router-serial.path` restarts the serial proxy, which requires
  it. All four live in `/etc/systemd/system`, so a runtime mask in `/run`
  does not hold them either. The flasher cannot stop them without root;
  it refuses (`router-running`) and prints the command:

      sudo systemctl disable --now arduino-router-serial.path \
          arduino-app-cli arduino-router-serial arduino-router

  `enable --now` the same four after reverting to Arduino's bootloader.
- **Step 3: the rollback covers every byte the write can erase.** It is
  read from 0x08000000, the larger of what is there now and the new image,
  rounded up to the 8 KiB erase sector. What is there now is the own image
  `current.json` records, or else Arduino's bootloader, whose reach is the
  size of the `.bin` shipped beside its `.elf`. The rollback is always read
  from the chip, never rebuilt from the shipped file: the two differ in two
  4-byte words.
- **Step 4: the new image is padded with 0xFF to the rollback's length,**
  so nothing of a longer old occupant is left behind it.
- **Step 6: the health gate is `whoami:<token>`.** `python/cov/mcuwhoami.py`
  asks over the own image's port until a reply parses with the
  specification's reference parser and carries the token.

A revert from an own image to Arduino's bootloader cannot check the
bootloader's health, because that goes through the router, which is
stopped; the read-back is the evidence, and the flasher says so.

**Line 95 of GPIO chip 2.** The router unit drives it high after starting
and low after stopping. After a reset with it low, Arduino's bootloader
presented no USB device for as long as it was watched (45 s); about 11 s
after it went high, the bootloader presented 1209:ca01. Taking it low again
did not remove a device already present. The own image does not read it.

## Resync at boot

The MCU has its own reset line, so rebooting Linux leaves the MCU in
whatever state it was in, the router's included. `mcuflash.py resync`
reads `current.json`, calls the recorded health method, and only if it
goes unanswered pulses the reset line (78, low for 0.1 s), up to three
times, checking after each. With no health method recorded it does
nothing. For an own image the check is `whoami` on its port.
`board/systemd/cov-mcu-resync.service` runs it once at boot, ordered after
the router but not requiring it: a requirement would start the router
while it is disabled for an own image, and the router would take the
image's port.

On a clean reboot the stock router unit already resets the MCU as it
stops, so the MCU comes back answering. The unit is for the reboot where
that stop never runs: a crash, a power cut, a forced reboot. That is the
case it was tested in.

## BOOT0

Line 47 of GPIO chip 2 is the MCU's BOOT0. Held high across a reset, the
MCU starts ST's bootloader from system memory and presents a USB device
firmware upgrade (DFU) device, `0483:df11`; low, it starts the Arduino
bootloader, `1209:ca01`. `mcuflash.py boot0` shows this and leaves the
line low. Attaching over Serial Wire Debug (SWD) without a reset did not
read the program counter on this board, so the USB identity is the
evidence.

**Nothing drives BOOT0 once the router is disabled.** The stock router's
start-up drives line 47 low, and that was the only thing that did. With the
four router units disabled for the own image, a fresh boot leaves line 47 an
undriven input. On 2026-12-18, after a reboot, a reset from
`cov handshake ready` started ST's bootloader (`0483:df11`) instead of the
own image. Line 47 driven low and one more reset brought the own image back,
answering `whoami` 5 of 5. So `pulse_reset` now drives BOOT0 to a stated
level before every reset, low unless `boot0` asks for high, and `resync`,
which the boot unit runs, drives it low before anything else. With libgpiod
1.6 the level holds after `gpioset` exits: the line read back as an output.

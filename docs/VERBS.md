<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Adding a verb of your own

A verb is a numbered request that Linux sends the microcontroller unit
(MCU) and the MCU answers. Every feature the MCU offers Linux in this
project is one: `whoami`, the pages, the link tests, the handshake, the
converter's stream (`acq`), the header pins (`gpio`), and the fan and the
lights (`board`). Adding one is a
function, a row in a table, and a call from the host. This page walks
through it with the real code; the wire format is in
[`PROTOCOL.md`](PROTOCOL.md), "Verbs".

## 1. Pick a number

Verb numbers are defined in `shared/linkverb.h`:

```c
#define LINKV_V_ACQ      0x09u  /* start, stop or ask after acquisition: mcu/src/acq_run.h */
#define LINKV_V_GPIO     0x0Au  /* read and drive the header pins: mcu/src/gpio_verb.h */
#define LINKV_V_BOARD    0x0Bu  /* the fan and the lights as they are: mcu/src/board_verb.h */
```

Take the next free number, here 0x0C, and add a line in the same shape. The
number is one byte on the wire, so there are 255 to choose from.

## 2. Write the function

Every verb has the same signature, `linkv_fn` in `shared/linkverb.h`:

```c
uint8_t my_verb(void *ctx, const uint8_t *args, uint16_t args_len,
                uint8_t *out, size_t out_cap, size_t *out_len);
```

- `args` and `args_len` are the request's bytes after the verb number and
  the sequence byte. Check the length before reading any of them.
- Write the answer into `out`, at most `out_cap` bytes, set `*out_len`,
  and return `LINKV_S_OK`.
- To refuse, return another status and put a short reason in `out` as
  plain text. The host prints it, so a user sees why without reading the
  source. `mcu/src/gpio_verb.c` does this for every pin it refuses.

| Return | When |
|---|---|
| `LINKV_S_OK` | `out` holds the answer |
| `LINKV_S_BAD_ARGS` | the wrong length, or a value out of range |
| `LINKV_S_FAILED` | the arguments were fine and the work failed |
| `LINKV_S_TOO_BIG` | the answer will not fit one frame |

The layer itself returns `LINKV_S_UNKNOWN` for a number no row has, and
`LINKV_S_DENIED` for a verb that needs authorization (step 3).

The function runs on the main thread, between frames. While it runs, no
other request is answered and no converter block is sent, so it must not
wait: do the work, or start it and report on it with a later request, as
`acq` does with its start and status operations.

The smallest real example is `echo` in `mcu/src/main.c`, which sends its
arguments back:

```c
static uint8_t echo_verb(void *ctx, const uint8_t *args, uint16_t args_len,
			 uint8_t *out, size_t out_cap, size_t *out_len)
{
	ARG_UNUSED(ctx);
	if (args_len > out_cap) {
		*out_len = 0;
		return LINKV_S_TOO_BIG;
	}
	memcpy(out, args, args_len);
	*out_len = args_len;
	return LINKV_S_OK;
}
```

A verb of any size goes in its own file under `mcu/src/`, with a header
declaring the function; add the `.c` file to `target_sources` in
`mcu/CMakeLists.txt`, as `src/gpio_verb.c` is.

## 3. Add the row

The table is `rows[]` in `mcu/src/main.c`:

```c
	{ LINKV_V_ACQ, LINKV_OPEN, "acq", acq_verb },
	{ LINKV_V_GPIO, LINKV_OPEN, "gpio", gpio_verb },
```

Each row is the number, whether the verb needs authorization, a name used
only in diagnostics, and the function. The authorization field sits beside
the verb on purpose: a verb cannot be added without saying who may call it.

This image has no authorization hook, so a row marked `LINKV_AUTH` is
refused to everyone with `LINKV_S_DENIED`. Every verb here is
`LINKV_OPEN`, open to anyone who can open the ports, which on Linux is
root and each port's group: `plugdev` for the bulk link (`board/udev/`). A
verb that changes the board, as `gpio` and `acq` do, is open on those same
terms.

**Which port.** Requests arrive on two ports: the bulk link, and the
Universal Serial Bus (USB) serial port. A verb that sends anything besides
its reply, such as stream chunks, must answer on the bulk link only;
`acq_verb` in `mcu/src/main.c` shows how, returning `LINKV_S_FAILED` when
`on_link` is false. A verb that only replies, like `gpio`, works on both.

## 4. Call it from Linux

From Python, with the `cov` package:

```python
from cov import usblink

link = usblink.Link(usblink.find_interface())
try:
    status, body = link.call(0x0C, b"\x01\x02", timeout_s=2)
finally:
    link.close()
```

`call` returns the status and the reply's bytes, or `None` if no reply came
in time. `python/cov/gpio.py` is a complete client in under 250 lines:
argument encoding, reply parsing, refusals printed with their reason, and a
selftest that runs without the board.

From C, `lh_call()` in `host/linkhost.h` does the same; `covlink`'s `acq`
mode in `host/covlink.c` uses it.

## 5. Keep old hosts working

When a verb grows, add optional bytes at the end of the request, and grow
the reply only for a request that sent them. A host written for the
shorter form then keeps getting the reply it understands. Or add an
operation: in 0.6.14 `acq` gained ops 4 and 5 for collecting from other
pins and for the test signal, and left op 1 exactly as it was
(`PROTOCOL.md`, "Acquisition verb"). Its earlier additions, in 0.6.6 and
0.6.7, lengthened every reply, and every host had to learn the new length
at once. Refuse
a value you do not know with `LINKV_S_BAD_ARGS` rather than ignoring it, so
a newer host asking an older image for something fails instead of running
without it.

## 6. Document and test it

- Add the verb to [`PROTOCOL.md`](PROTOCOL.md): its request, its reply and
  its refusals.
- Give the host side a `--selftest` that encodes requests and decodes
  replies with no board. `tools/selftests.py` finds every file that mentions
  `--selftest` and runs it, in continuous integration (CI) as well.
- Build the image (`QUICKSTART.md`, "1. Build the image"). A wrong
  signature or a missing source file stops the build there.
- What only the board can show goes in `tools/linkgaps.py` as a gap, with
  what would close it, until it has been run there; `STATUS.md` gets a row
  once it has, pointing at the measurement.

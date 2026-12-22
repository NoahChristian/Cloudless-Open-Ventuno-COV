#!/usr/bin/env python3
"""Claims this project makes and has NOT exercised, named on every gate run.

SPDX-License-Identifier: MIT

    python tools/linkgaps.py              the full list
    python tools/linkgaps.py --quiet      one line, still naming each key
    python tools/linkgaps.py --selftest   the list's own rules

WHY THIS IS CODE AND NOT A DOCUMENT. A list of open questions kept in a
document grows, goes stale, and is read only by someone who already opened
it. This one is printed by `tools/selftests.py` at the end of every run, so
every gate run names what is still believed rather than measured.

A GAP IS A CLAIM THE PROJECT MAKES AND HAS NOT TESTED. Not a defect, and not
a measurement nobody has asked for yet: something stated in `STATUS.md`,
`LEDGER.md`, a header or a document, that no capture in `docs/MEASURED.md`
backs. Most entries today come from reading a schematic or a source tree.
Reading is evidence about what was drawn or written, not about what the
board does.

Each entry says what would exercise it, because the thing that gets
forgotten is not the gap but what closing it costs.

ENTRIES ARE REMOVED WHEN EXERCISED, AND THE REMOVAL IS THE RECORD. The
measurement goes to `docs/MEASURED.md` with its date and board; the entry
goes away. An entry that says it is finished and is still here is refused
by `--selftest`.

A gap is not a failure: this exits 0 either way. It is loud, not blocking.
"""
import argparse
import io
import re
import sys

# Each gap: a short key, the board it concerns, the claim as the project
# states it, why it is not yet evidence, and what would exercise it.
GAPS = [
    {
        "key": "vq-can-transceiver",
        "board": "Ventuno Q",
        "claim": "fdcan1 on PD0 and PD1 reaches the board's ATA6563 CAN "
                 "transceiver, whose standby pin is PI11, high for standby",
        "why": "taken from Arduino's generated devicetree, which drives PI11 "
               "as an active-low enable. The schematic's text places the "
               "transceiver near the label uC_FDCAN3 and does not name the "
               "MCU pin on its standby net, and no frame has crossed a real "
               "bus: the loopback test stops at the controller's pins",
        "exercise": "trace CAN_PHY's TXD, RXD and STBY nets on schematic "
                    "pages 1, 12 and 64, then exchange frames between can0 "
                    "with loopback off and a second CAN node on J8",
    },
    {
        "key": "vq-test-signal",
        "board": "Ventuno Q",
        "claim": "from image 0.6.14, with the DAC's triangle stopped by acq "
                 "op 5 or op 3, A0 and A1 are undriven",
        "why": "starting and stopping the triangle on its own was shown on "
               "2026-12-21 (MEASURED, image 0.6.14); with it stopped A0 "
               "read 524 codes against the DAC's base of 1536, which a "
               "floating pin also gives. That a DAC channel switched off "
               "leaves its pin undriven is read from the code's intent, "
               "and that nothing else on the board drives A0 or A1 is not "
               "shown",
        "exercise": "`cov dac stop`, then tie A0 to 3.3 V and to GND "
                    "through 10 kilohms in turn, `cov blocks run --rate "
                    "100000 --seconds 1 --pins A0` each time, and see the "
                    "samples follow the source; the same for A1",
    },
    {
        "key": "vq-acq-pins",
        "board": "Ventuno Q",
        "claim": "from image 0.6.14, a collect samples the signal on the "
                 "pin it names, not only a lossless stream of blocks from "
                 "it: A2 to A5, D6, D36 and D38 on ADC3, and A0, A1, D2, "
                 "D3, D41, D44, D46, D48 and D50 to D53 on ADC1 and ADC2",
        "why": "on 2026-12-21 collects on A3, D41, D6 and A0 with D2 were "
               "lossless at their highest rates with nothing on the pins "
               "(MEASURED, image 0.6.14), so the blocks arrive; that each "
               "carries the voltage on the pin named, and not another "
               "channel's, needs a known signal on it. The channel map is "
               "read from ST's pin tables in Zephyr and Arduino's board "
               "overlay",
        "exercise": "a 1 MHz sine, 0.3 to 3 V, on A3; `cov dac stop`; "
                    "`cov acqstream run --rate 3000000 --pins A3 --dump F`: "
                    "LOSSLESS, and the dump's strongest frequency 1 MHz. "
                    "Then jumper A0 to A3, `cov dac start --pins A0 --rate "
                    "1000000` and see the triangle on A3 at 1000000 samples "
                    "a second, and a pin of each other kind the same way",
    },
    {
        "key": "vq-gpio-verb",
        "board": "Ventuno Q",
        "claim": "from image 0.6.14, `cov gpio` reads and drives the 57 "
                 "header pins of header-gpios, by Arduino number",
        "why": "the verb lists its pins and refuses others on the board "
               "(MEASURED, 2026-12-21, image 0.6.14), but the pin list is "
               "Arduino's variant overlay read as text, and no pin has "
               "been driven and read back through the verb",
        "exercise": "jumper D25 to D26; make D25 an output and D26 an input "
                    "with pull-down; write D25 1 and 0 and read D26 each "
                    "time; then the same with D26 an output, and with "
                    "pull-up on an open pin",
    },
]

BOARDS = ("Ventuno Q", "UNO Q", "both")


def report(out=None, quiet=False):
    """Name every gap. Returns how many there are."""
    out = out or sys.stdout
    if not GAPS:
        print("linkgaps: nothing unexercised is recorded.", file=out)
        return 0
    if quiet:
        print("linkgaps: %d claim(s) NOT EXERCISED: %s"
              % (len(GAPS), ", ".join(g["key"] for g in GAPS)), file=out)
        return len(GAPS)
    print("", file=out)
    print("=" * 70, file=out)
    print("%d CLAIM(S) THIS PROJECT HAS NOT EXERCISED" % len(GAPS), file=out)
    print("=" * 70, file=out)
    for g in GAPS:
        print("", file=out)
        print("  %s  (%s)" % (g["key"], g["board"]), file=out)
        print("    claims:   %s" % g["claim"], file=out)
        print("    but:      %s" % g["why"], file=out)
        print("    exercise: %s" % g["exercise"], file=out)
    print("", file=out)
    print("Closing one means removing its entry here and dating the "
          "measurement", file=out)
    print("in docs/MEASURED.md.", file=out)
    return len(GAPS)


CLOSED = ("closed", "done", "fixed", "verified", "exercised 20",
          "no longer")


def closed_words(text):
    """The closing words found in text, matched on whole words only, so
    `abandoned` is not read as `done` and `prefixed` not as `fixed`."""
    text = text.lower()
    return [c for c in CLOSED
            if re.search(r"\b" + re.escape(c) + r"\b", text)]


def selftest():
    checks = []

    def check(cond, what):
        checks.append((what, cond))

    keys = [g["key"] for g in GAPS]
    check(len(keys) == len(set(keys)), "every key is unique")
    check(all(g["key"] and g["key"] == g["key"].strip() for g in GAPS),
          "no key is blank or padded")

    for g in GAPS:
        for field in ("claim", "why", "exercise"):
            check(bool(g.get(field)), "%s states its %s" % (g["key"], field))
        check(g.get("board") in BOARDS,
              "%s names its board as one of %s" % (g["key"], ", ".join(BOARDS)))
        hit = closed_words(g["claim"] + " " + g["why"] + " " + g["exercise"])
        check(not hit, "%s does not describe itself as closed%s"
              % (g["key"], (" (found %r)" % hit[0]) if hit else ""))

    # The cases below exist only to show the closed-word rule still fires.
    for word in CLOSED:
        check(closed_words("this one is %s now" % word) == [word],
              "a planted %r is still refused" % word)
    check(not closed_words("an abandoned exchange"),
          "and `abandoned` is not read as `done`")
    check(not closed_words("a prefixed value"),
          "and `prefixed` is not read as `fixed`")

    buf = io.StringIO()
    n = report(buf, quiet=False)
    text = buf.getvalue()
    check(n == len(GAPS), "the report counts every gap")
    check(all(g["key"] in text for g in GAPS), "and names every one")
    check("NOT EXERCISED" in text, "and says plainly what they are")

    buf = io.StringIO()
    report(buf, quiet=True)
    check(all(g["key"] in buf.getvalue() for g in GAPS),
          "the quiet form still names them, because a count alone is "
          "ignorable")

    bad = 0
    for what, ok in checks:
        if not ok:
            print("  FAILED    %s" % what)
            bad += 1
    print("selftest: %d of %d checks passed" % (len(checks) - bad, len(checks)))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(
        description="Name the claims this project has not exercised.")
    ap.add_argument("--quiet", action="store_true",
                    help="one line, still naming each key")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    report(quiet=args.quiet)
    return 0


if __name__ == "__main__":
    sys.exit(main())

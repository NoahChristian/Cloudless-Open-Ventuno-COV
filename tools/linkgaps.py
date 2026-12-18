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
        "key": "vq-mcu-boot0",
        "board": "Ventuno Q",
        "claim": "MD_GPIO_47 drives the microcontroller's BOOT0",
        "why": "read from the schematic. SWD on lines 70 and 71 and reset "
               "on 78 were exercised on 2026-12-17; line 47 the stock "
               "router unit only drives low, 'to put the micro in a ready "
               "state', which does not show what it is wired to",
        "exercise": "Phase 2: drive line 47 high across a reset and read "
                    "back over SWD whether the part started from system "
                    "memory",
    },
    {
        "key": "vq-pg9-pg14-spi",
        "board": "Ventuno Q",
        "claim": "PG9 to PG14 and the matching QCS8275 GPIOs can form an SPI "
                 "link",
        "why": "inferred from the variant's label `PG13 = Internal SPI RDY` "
               "and from the UNO Q, a board outside this project where the "
               "same pins carry SPI3. Neither "
               "the QCS8275 pin multiplexing nor the H5F5 alternate "
               "functions have been checked",
        "exercise": "Phase 7: the H5F5 alternate-function table for PG9 to "
                    "PG14 and the QCS8275 pin multiplexing for GPIO 69, 92, "
                    "42, 63, 95 and 96, both cited",
    },
    {
        "key": "whoami-tokens",
        "board": "Ventuno Q",
        "claim": "the firmware image answers to its own registered appid "
                 "token",
        "why": "no token is registered yet. shared/whoami_app.h refuses to "
               "compile for any target until one is, and the host selftests "
               "use a placeholder",
        "exercise": "Phase 3: register the image's token, map the target "
                    "to it in shared/whoami_app.h, and read it back from "
                    "the board 20 times out of 20",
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

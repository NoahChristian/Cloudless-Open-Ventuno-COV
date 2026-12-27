#!/usr/bin/env python3
"""Refuse a LEDGER.md row that does not say what it is and when it was read.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/ledgercheck.py              check LEDGER.md
    python tools/ledgercheck.py --selftest   planted bad rows, each refused

Every row of the Components table must carry:

    a license        an SPDX-style identifier, or text beginning `unverified`
    a board          Ventuno Q, UNO Q or both
    a tier           open, 1, 2, 3, 4 or unverified
    a date checked   YYYY-MM-DD, not in the future

`unverified` is allowed, because a seeded ledger has rows nobody has read
yet, and it is counted out loud on every run so it cannot pass quietly.

A TABLE THAT CANNOT BE FOUND IS A FAILURE. If the heading or the header row
is reworded so nothing parses, this says so; reporting zero bad rows out of
zero rows read would be a false clean.
"""

import datetime
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LEDGER = os.path.join(REPO, "LEDGER.md")

HEADING = "## Components"
COLUMNS = ["Component", "Board", "Runs on", "License", "Source",
           "Replaced here", "Cloud / container", "Closed-part cost", "Tier",
           "Checked"]
BOARDS = {"Ventuno Q", "UNO Q", "both"}
TIERS = {"open", "1", "2", "3", "4", "unverified"}
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")


def split_row(line):
    cells = line.strip()
    if not (cells.startswith("|") and cells.endswith("|")):
        return None
    return [c.strip() for c in cells[1:-1].split("|")]


def parse(text):
    """(rows, problem): rows as dicts, or a problem saying why none parsed."""
    lines = text.splitlines()
    try:
        start = lines.index(HEADING)
    except ValueError:
        return [], "no %r heading" % HEADING
    rows, header = [], None
    for line in lines[start + 1:]:
        if line.startswith("## "):
            break
        cells = split_row(line)
        if cells is None:
            continue
        if header is None:
            if cells != COLUMNS:
                return [], "the header row is not %s" % " | ".join(COLUMNS)
            header = cells
            continue
        if all(set(c) <= set("-: ") for c in cells):
            continue
        rows.append(cells)
    if header is None:
        return [], "no table under %r" % HEADING
    if not rows:
        return [], "the table has no rows"
    return rows, None


def row_problems(cells, today):
    if len(cells) != len(COLUMNS):
        return ["has %d cells, not %d" % (len(cells), len(COLUMNS))]
    r = dict(zip(COLUMNS, cells))
    out = []
    lic = r["License"]
    if not lic or lic in ("-", "?", "n/a", "none", "unknown"):
        out.append("has no license")
    if r["Board"] not in BOARDS:
        out.append("board %r is not one of %s" % (r["Board"], sorted(BOARDS)))
    if r["Tier"] not in TIERS:
        out.append("tier %r is not one of %s" % (r["Tier"], sorted(TIERS)))
    d = r["Checked"]
    if not DATE_RE.match(d):
        out.append("checked date %r is not YYYY-MM-DD" % d)
    else:
        try:
            when = datetime.date.fromisoformat(d)
            if when > today:
                out.append("checked date %s is in the future" % d)
        except ValueError:
            out.append("checked date %s is not a real date" % d)
    if not r["Component"]:
        out.append("has no component name")
    return out


def check(text, today):
    rows, problem = parse(text)
    if problem:
        return 0, 0, ["LEDGER.md: " + problem]
    problems, unverified = [], 0
    for cells in rows:
        name = cells[0] if cells else "(empty)"
        for p in row_problems(cells, today):
            problems.append("%s: %s" % (name, p))
        if any(c.startswith("unverified") for c in cells):
            unverified += 1
    return len(rows), unverified, problems


def selftest():
    today = datetime.date(2026, 12, 10)
    head = ("## Components\n\n| " + " | ".join(COLUMNS) + " |\n|"
            + "---|" * len(COLUMNS) + "\n")
    good = "| X | both | Linux | MIT | y | no | no | none | open | 2026-12-10 |\n"
    cases = [
        ("a good row passes", head + good, 0),
        ("an unverified license passes and is counted",
         head + good.replace("MIT", "unverified: Phase 1"), 0),
        # The cases below exist only to show it still fires.
        ("an empty license is refused", head + good.replace("MIT", ""), 1),
        ("a placeholder license is refused", head + good.replace("MIT", "?"), 1),
        ("a missing date is refused", head + good.replace("2026-12-10", ""), 1),
        ("a future date is refused",
         head + good.replace("2026-12-10", "2027-01-01"), 1),
        ("an impossible date is refused",
         head + good.replace("2026-12-10", "2026-02-30"), 1),
        ("an unknown board is refused", head + good.replace("both", "X8"), 1),
        ("an unknown tier is refused", head + good.replace("open", "5"), 1),
        ("a short row is refused", head + "| X | both | Linux |\n", 1),
        ("a missing heading is a failure, not a pass",
         head.replace("## Components", "## Parts") + good, 1),
        ("a reworded header is a failure, not a pass",
         head.replace("Checked", "Date") + good, 1),
        ("an empty table is a failure, not a pass", head, 1),
    ]
    fails = 0
    for name, text, want in cases:
        _, _, problems = check(text, today)
        got = min(len(problems), 1)
        ok = got == want
        fails += not ok
        print("  %s %s" % ("ok  " if ok else "FAIL", name))
    print("selftest: %d of %d cases passed" % (len(cases) - fails, len(cases)))
    return 1 if fails else 0


def main(argv):
    if "--selftest" in argv:
        return selftest()
    with open(LEDGER, encoding="utf-8") as fh:
        text = fh.read()
    n, unverified, problems = check(text, datetime.date.today())
    for p in problems:
        print("ledger: FAIL " + p)
    print("ledger: %d row(s), %d with an unverified cell, %d problem(s)"
          % (n, unverified, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

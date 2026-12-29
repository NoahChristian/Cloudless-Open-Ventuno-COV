#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Show that the selftest can fail.

Each entry breaks one thing in a copy of the code. The selftest must then fail in
the group named. An entry whose text is no longer in the code is an error, and so
is a group of checks that no entry covers.
"""

import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
CORE = HERE.parent / "src" / "core"

# Group, file, the text to replace, what replaces it.
BREAKS = [
    ("fan-registers", "fan_regs.c", "{0xFD, 0x34, REG_READ_ONLY}", "{0xFD, 0x34, REG_WRITABLE}"),
    ("fan-registers", "fan_regs.c", "{0x8, 0x66, REG_WRITABLE}", "{0x8, 0x67, REG_WRITABLE}"),
    ("fan-registers", "fan_regs.c", "if (!writable(reg)) {", "if (false) {"),
    ("fan-registers", "fan_regs.c", "\tf->pointer++;\n\tif", "\tif"),
    ("fan-speed", "fan_regs.c", "\t\tf->shadow_low = f->staged_low;\n", ""),
    ("fan-speed", "fan_regs.c", "return f->shadow_low;", "return f->speed & 0xFFu;"),
    ("fan-speed", "duties.h", "FAN_PULSES_PER_REV 2u", "FAN_PULSES_PER_REV 1u"),
    ("fan-speed", "duties.c", "? FAN_COUNT_SLOWEST : count", "? 8191u : count"),
    ("fan-speed", "duties.c", "count > FAN_COUNT_SLOWEST", "count > 65535u"),
    ("fan-speed", "fan_regs.h", "FAN_COUNT_SLOWEST 8000u", "FAN_COUNT_SLOWEST 8001u"),
    ("fan-speed", "fan_regs.h", "FAN_COUNT_SLOWEST 8000u", "FAN_COUNT_SLOWEST 8190u"),
    ("fan-speed", "fan_regs.h", "FAN_SPEED_STOPPED 0xFFF8u", "FAN_SPEED_STOPPED 0xFA00u"),
    ("fan-speed", "duties.c", "d->measure_ready ? pulses : 0u", "pulses"),
    ("fan-speed", "fan_regs.c", ">> 5) & 3u", ">> 5) & 1u"),
    ("light-registers", "light_regs.c", "value &= MODE2_WRITABLE;", ";"),
    ("light-registers", "light_regs.c", "l->reg[REG_GROUP] = 0xFF;", ";"),
    ("light-registers", "light_regs.c", "(l->reg[REG_MODE1] & MODE1_READ_ONLY) |", ""),
    ("light-steps", "light_regs.c", "reg == REG_BRIGHTNESSF ? REG_BRIGHTNESS0 : next", "next"),
    ("light-steps", "light_regs.c", "reg == REG_PERIOD ? REG_GROUP : next", "next"),
    ("light-steps", "light_regs.c", "reg == REG_LAST ? 0u :", ""),
    ("light-steps", "light_regs.c", "\t\tnext = reg;\n", ""),
    ("light-levels", "light_regs.c", "if (asleep) {", "if (false) {"),
    ("light-levels", "light_regs.c", "line % 4u * 2u", "6u - line % 4u * 2u"),
    ("light-levels", "light_regs.c", "+ 128u) / 256u", ") / 128u"),
    ("blinking", "light_regs.c", "* 1000000u / 24u", "* 1000000u / 25u"),
    ("blinking", "light_regs.c", "phase < lit ? lit : period", "period"),
    ("blinking", "light_regs.c", "return any_blinks ? change : TIME_NEVER;", "return change;"),
    ("dimming", "dim_table.c", "others | (lit", "(lit"),
    ("dimming", "dim_table.c", "fill(word, old, level[i]", "fill(word, old + 1u, level[i]"),
    ("dimming", "dim_table.c", "t->level[i] != LEVEL_FULL", "true"),
    ("saving", "saved.c", "if (!power_came_on) {", "if (true) {"),
    ("saving", "saved.c", "\t\t\tarea[i] = 0;\n", "\t\t\t;\n"),
    ("saving", "saved.c", "&& words[WORD_CHECK] == checksum(words)", ""),
    ("saving", "saved.c", "s->slot = 1u - s->slot;", ";"),
    ("saving", "saved.c", "ahead < 0x80000000u ? 1u : 0u", "0u"),
    ("saving", "duties.c", "\t\tfan_regs_restore(&d->fan, bytes);\n", ""),
    ("button-follows", "button.h", "BUTTON_SETTLE_US  5000u", "BUTTON_SETTLE_US  3000u"),
    ("button-follows", "button.h", "BUTTON_SETTLE_US  5000u", "BUTTON_SETTLE_US  30000u"),
    ("button-follows", "button.c", "b->raw_since + BUTTON_SETTLE_US;", "UINT64_MAX;"),
    ("restart", "button.h", "BUTTON_RESTART_US 10000000u", "BUTTON_RESTART_US 9900000u"),
    ("restart", "button.h", "BUTTON_RED_US     9000000u", "BUTTON_RED_US     8000000u"),
    ("restart", "button.c", "BUTTON_YELLOW_LIT : BUTTON_YELLOW_DARK",
     "BUTTON_YELLOW_DARK : BUTTON_YELLOW_LIT"),
    ("restart", "button.c", "return settled && b->raw ? BUTTON_RESTART : BUTTON_RED;",
     "return BUTTON_RESTART;"),
    ("restart", "duties.c", "d->cut = d->cut || d->can_cut;", ";"),
    ("restart-recorded", "duties.c", "d->cut = d->cut || d->can_cut;", "d->cut = true;"),
    ("restart-recorded", "duties.c", "d->restart_done || now", "now"),
    ("lockout", "button.c", "b->seen_released && ", ""),
    ("lockout", "button.c", " && b->press_start >= BUTTON_LOCKOUT_US", ""),
    ("lockout", "button.h", "BUTTON_LOCKOUT_US 120000000u", "BUTTON_LOCKOUT_US 118000000u"),
    ("supply", "duties.h", "SUPPLY_GRACE_US   2000000u", "SUPPLY_GRACE_US   1500000u"),
    ("supply", "duties.c", "!d->supply_seen && now", "!d->supply && now"),
    ("supply", "duties.c", "} else if (d->supply_missing) {", "}\n\tif (d->supply_missing) {"),
    ("fan-drive", "duties.h", "FAN_QUIET_DRIVE 51u", "FAN_QUIET_DRIVE 102u"),
    ("fan-drive", "duties.h", "FAN_FALLBACK_US   300000000u", "FAN_FALLBACK_US   290000000u"),
    ("fan-drive", "duties.c", "\tif (d->fan.drive_written) {\n\t\td->fallback = false;\n"
     "\t} else if (present) {", "\tif (present) {"),
    ("fan-drive", "duties.c", "(d->fallback ? FLAG_FALLBACK : 0u)", "0u"),
    ("fan-drive", "duties.c", "d->supply_seen || now >= SUPPLY_GRACE_US", "true"),
    ("fan-drive", "duties.c", "\t\td->supply_since = now;\n", "\t\t;\n"),
    ("fan-drive", "fan_regs.c", "\t\tf->drive_written = true;\n", "\t\t;\n"),
    ("sign-of-life", "duties.h", "START_LEVEL 25u", "START_LEVEL 26u"),
    ("sign-of-life", "duties.c", "START_LEVEL, 3)", "START_LEVEL, 4)"),
    ("sign-of-life", "duties.c", "(d->light.written ? 0u : FLAG_STARTING)", "0u"),
    ("sign-of-life", "duties.c", "(d->light.written ? 0u : FLAG_STARTING)", "FLAG_STARTING"),
    ("sign-of-life", "duties.c", "d->light.written = !power_came_on;", ";"),
    ("sign-of-life", "duties.c", "(d->light.written ? 0u : FLAG_STARTING);\n",
     "(d->light.written ? FLAG_STARTING : 0u);\n"),
    ("sign-of-life", "duties.c", "else if (d->supply_missing) {",
     "else if (d->supply_missing && d->light.written) {"),
    ("sign-of-life", "light_regs.c", "\tl->written = true;\n", ""),
    ("sign-of-life", "light_regs.c", "\tstep(l);\n\tif (reg > REG_LAST) {",
     "\tstep(l);\n\tl->written = true;\n\tif (reg > REG_LAST) {"),
]


def broken_groups(folder):
    """Build and run the selftest on a folder of code; return the groups that fail."""
    program = folder / "selftest"
    sources = [str(HERE / "selftest.c")] + sorted(str(p) for p in folder.glob("*.c"))
    built = subprocess.run(
        ["cc", "-std=c11", "-w", f"-I{folder}", *sources, "-o", str(program)],
        capture_output=True, text=True, check=False)
    if built.returncode != 0:
        raise RuntimeError(f"broken code does not compile:\n{built.stderr}")
    ran = subprocess.run([str(program)], capture_output=True, text=True, timeout=60, check=False)
    return set(re.findall(r"^FAIL ([a-z-]+):", ran.stdout, re.MULTILINE))


def try_entry(entry):
    """Apply one entry to a copy of the code; return what is wrong, or None."""
    group, name, old, new = entry
    with tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary)
        for source in CORE.iterdir():
            text = source.read_text()
            if source.name == name:
                if text.count(old) != 1:
                    return f"{name}: found {text.count(old)} times, not once: {old!r}"
                text = text.replace(old, new)
            (folder / source.name).write_text(text)
        if group in broken_groups(folder):
            return None
    return f"{group}: not noticed: {name}: {old!r} -> {new!r}"


def main():
    """Try every entry and report the ones the selftest missed."""
    groups = set(re.findall(r'group = "([a-z-]+)"', (HERE / "selftest.c").read_text()))
    missed = sorted(groups - {entry[0] for entry in BREAKS})
    problems = [f"no entry breaks group {name}" for name in missed]
    # Half the processors, so the computer stays usable.
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        problems += [result for result in pool.map(try_entry, BREAKS) if result]
    for problem in problems:
        print("MISSED", problem)
    print(f"{len(BREAKS)} ways to break the code, {len(problems)} missed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())

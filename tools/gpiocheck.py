#!/usr/bin/env python3
"""Check that the gpio verb's pins are used by nothing else in this image.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/gpiocheck.py              the board file, checked
    python tools/gpiocheck.py --selftest   planted faults, then the board file

The gpio verb (mcu/src/gpio_verb.c) drives exactly the pins listed in
header-gpios under zephyr,user in boards/cov/ventunoq_mcu/ventunoq_mcu.dts,
each with its Arduino number in header-pins. A pin on that list that this
image also uses - the handshake lines, the button, the lights, the fan, I2C,
CAN - could be driven from Linux against the image's own use of it. So:

  - every other pin the board file names, as a GPIO phandle (&gpiog 14) or
    a pin control label (i2c1_scl_pb8), is kept off the list;
  - so are the pins this image uses without naming them in the board file:
    PA4 and PA5, A0 and A1, which mcu/src/acq_run.c programs directly for
    the converters and the digital-to-analog converter (DAC); PA13 and PA14,
    Serial Wire Debug (SWD), which the flasher needs; PH0 and PH1, the
    48 MHz crystal;
  - the two lists are the same length, with no number or pin twice, and
    numbers 14 and 15 (A0 and A1) are on neither;
  - every pin a collect may sample (ains[] in mcu/src/acq_run.c, from
    image 0.6.14) is the port and pin the header list gives its number,
    or PA4 and PA5 for A0 and A1, so the two files cannot disagree about
    which pin a number is.

Exit 0 when all hold; 1, naming each fault, when one does not.
"""

import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DTS = os.path.join(REPO, "boards", "cov", "ventunoq_mcu", "ventunoq_mcu.dts")
ACQ = os.path.join(REPO, "mcu", "src", "acq_run.c")
# One ains[] row: { number, adc12, adc3, dac, GPIOx, LL_GPIO_PIN_n }.
AIN = re.compile(r"\{\s*(PIN_A0|PIN_A1|\d+)u?\s*,[^,]*,[^,]*,[^,]*,\s*GPIO([A-I])\s*,"
                 r"\s*LL_GPIO_PIN_(\d+)\s*\}")

# Used by this image and named nowhere in the board file; see the docstring.
UNNAMED = {"PA4": "A0, the converter and the DAC (acq_run.c)",
           "PA5": "A1, the converter and the DAC (acq_run.c)",
           "PA13": "SWD data, which the flasher uses",
           "PA14": "SWD clock, which the flasher uses",
           "PH0": "the 48 MHz crystal", "PH1": "the 48 MHz crystal"}
ACQ_NUMBERS = (14, 15)

PHANDLE = re.compile(r"&gpio([a-k])\s+(\d+)\b", re.I)
PINCTRL = re.compile(r"&\w+?_p([a-k])(\d+)\b", re.I)


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


def prop(text, name):
    """The text of property `name` up to its semicolon, and the text with it
    taken out. ValueError when it is absent or there twice."""
    found = list(re.finditer(r"(?<![\w-])%s\s*=\s*([^;]*);" % re.escape(name), text))
    if len(found) != 1:
        raise ValueError("%s appears %d times" % (name, len(found)))
    m = found[0]
    return m.group(1), text[:m.start()] + text[m.end():]


def pin(port, number):
    return "P%s%d" % (port.upper(), int(number))


def check(text):
    """Faults, as lines; none when the file holds."""
    faults = []
    text = strip_comments(text)
    try:
        gpios, rest = prop(text, "header-gpios")
        numbers_text, rest = prop(rest, "header-pins")
    except ValueError as e:
        return [str(e)]
    header = [pin(p, n) for p, n in PHANDLE.findall(gpios)]
    numbers = [int(x) for x in re.findall(r"\d+", numbers_text)]
    if not header:
        faults.append("header-gpios lists no pin")
    if len(header) != len(numbers):
        faults.append("header-gpios has %d pins and header-pins %d numbers"
                      % (len(header), len(numbers)))
    for what, items in (("pin", header), ("number", numbers)):
        twice = sorted({x for x in items if items.count(x) > 1}, key=str)
        if twice:
            faults.append("header %s twice: %s" % (what, ", ".join(map(str, twice))))
    for n in ACQ_NUMBERS:
        if n in numbers:
            faults.append("header-pins holds %d, A%d, which the converter uses" % (n, n - 14))
    used = {}
    for p, n in PHANDLE.findall(rest) + PINCTRL.findall(rest):
        used.setdefault(pin(p, n), "named elsewhere in the board file")
    used.update(UNNAMED)
    for h in header:
        if h in used:
            faults.append("%s is a header pin and %s" % (h, used[h]))
    return faults


def check_acq(dts, c):
    """Faults in ains[] against the header list; none when they agree."""
    try:
        gpios, rest = prop(strip_comments(dts), "header-gpios")
        numbers_text, _ = prop(rest, "header-pins")
    except ValueError as e:
        return [str(e)]
    by_number = dict(zip((int(x) for x in re.findall(r"\d+", numbers_text)),
                         (pin(p, n) for p, n in PHANDLE.findall(gpios))))
    by_number.update({14: "PA4", 15: "PA5"})
    rows = AIN.findall(strip_comments(c))
    if not rows:
        return ["acq_run.c lists no analog input"]
    faults = []
    for number, port, n in rows:
        k = {"PIN_A0": 14, "PIN_A1": 15}.get(number) or int(number)
        want = by_number.get(k)
        if want != pin(port, n):
            faults.append("acq_run.c samples %d on %s; the header list has it on %s"
                          % (k, pin(port, n), want or "no pin"))
    return faults


def selftest():
    fails = []

    def case(text, want_fault, name):
        got = check(text)
        if bool(got) != want_fault:
            fails.append("%s: %s" % (name, got or "no fault"))

    good = """/ { zephyr,user {
        ready-gpios = <&gpiog 14 0>;   /* PG14, a comment naming &gpiob 0 */
        header-gpios = <&gpiob 0 0>, <&gpioe 12 0>;
        header-pins = <2 16>;
    }; };
    &i2c1 { pinctrl-0 = <&i2c1_scl_pb8 &i2c1_sda_pb9>; };"""
    case(good, False, "a clean file")
    case(good.replace("&gpioe 12", "&gpiog 14"), True, "a header pin the handshake uses")
    case(good.replace("&gpioe 12", "&gpiob 8"), True, "a header pin I2C uses")
    case(good.replace("&gpioe 12", "&gpioa 4"), True, "A0's pin on the header list")
    case(good.replace("&gpioe 12", "&gpioa 13"), True, "an SWD pin on the header list")
    case(good.replace("<2 16>", "<2 14>"), True, "A0's number on the header list")
    case(good.replace("<2 16>", "<2>"), True, "a pin without its number")
    case(good.replace("<2 16>", "<2 2>"), True, "a number twice")
    case(good.replace("&gpioe 12", "&gpiob 0"), True, "a pin twice")
    case(good.replace("header-pins = <2 16>;", ""), True, "no header-pins")
    ains = ("{ PIN_A0, 18u, NO_INPUT, 1u, GPIOA, LL_GPIO_PIN_4 },\n"
            "{ 16u, NO_INPUT, 6u, 0u, GPIOE, LL_GPIO_PIN_12 },   /* A2 */\n"
            "{ 2u, 9u, NO_INPUT, 0u, GPIOB, LL_GPIO_PIN_0 },")
    for c, want, name in ((ains, False, "acq's inputs agree with the header list"),
                          (ains.replace("PIN_12", "PIN_13"), True,
                           "an acq input on another pin than its number's"),
                          (ains.replace("GPIOA", "GPIOB"), True, "A0 off PA4"),
                          (ains.replace("{ 2u", "{ 7u"), True,
                           "an acq input whose number the header does not list"),
                          ("", True, "no acq inputs at all")):
        if bool(check_acq(good, c)) != want:
            fails.append("%s: %s" % (name, check_acq(good, c) or "no fault"))
    with open(DTS, encoding="utf-8") as f:
        dts = f.read()
    with open(ACQ, encoding="utf-8") as f:
        real = check(dts) + check_acq(dts, f.read())
    if real:
        fails.append("the board file: " + "; ".join(real))
    print("gpiocheck selftest: 16 cases, %d failed" % len(fails))
    for f in fails:
        print("  FAIL", f)
    return 1 if fails else 0


def main():
    if "--selftest" in sys.argv[1:]:
        return selftest()
    with open(DTS, encoding="utf-8") as f:
        text = f.read()
    with open(ACQ, encoding="utf-8") as f:
        faults = check(text) + check_acq(text, f.read())
    gpios, _ = prop(strip_comments(text), "header-gpios")
    print("gpiocheck: %d header pins, %d fault(s)" % (len(PHANDLE.findall(gpios)), len(faults)))
    for f in faults:
        print("  FAULT", f)
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())

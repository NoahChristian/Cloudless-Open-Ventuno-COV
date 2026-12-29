#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Show the lights and time the power button, asking the person watching.

  python3 lightbutton.py lights | button     needs no password

Every light is put back as it was at the end. The answers are also written to
lightbutton.txt in the current folder. Holding the button for 10 s restarts the
board, so no step asks for that.
"""
import glob, os, re, select, struct, subprocess, sys, time
L = "/sys/class/leds/pca963x:"
NAMES = [c + s for s in ("", "_1", "_2", "_3") for c in ("red", "green", "blue")]
OUT = "lightbutton.txt"

def say(text):
    print(text, flush=True)
    with open(OUT, "a") as f:
        f.write(time.strftime("%F %T ") + text.strip() + "\n")

def ask(text):
    a = input("   " + text + " [y/n, or type what you saw] ").strip()
    say("   Q: %s A: %s" % (text, a))

def put(name, v):
    with open(L + name + "/brightness", "w") as f:
        f.write(str(v))

def get(name):
    return open(L + name + "/brightness").read().strip()

def every(r, g, b):
    for i in range(0, 12, 3):
        for n, v in zip(NAMES[i:i + 3], (r, g, b)):
            put(n, v)

def page(*words):
    t = subprocess.run([os.path.expanduser("~/.local/bin/cov"), "pageproxy", "--fetch", "index"],
                       capture_output=True, text=True, timeout=20).stdout
    rows = [re.sub(r"\s+", " ", re.sub("<[^>]*>", " ", x)).strip() for x in t.splitlines()]
    return [x for x in rows if x.startswith(words)]

def lights():
    say("Lights. Four questions about single colors, then fades and mixed colors.")
    every(0, 0, 0)
    for i in range(4):
        input("Watch the four lights, then press Enter ")
        for n in NAMES[3 * i:3 * i + 3]:
            put(n, 255); time.sleep(1.2); put(n, 0); time.sleep(0.2)
        ask("Light %d of 4: did ONE light show red, then green, then blue?" % (i + 1))
    input("Next, all four fade up and down in white. Press Enter ")
    for v in list(range(0, 256, 2)) + list(range(255, -1, -2)):
        every(v, v, v); time.sleep(0.02)
    ask("Was the fade smooth, with no flicker or jumps?")
    for what, rgb in (("orange", (255, 70, 0)), ("purple", (130, 0, 255)), ("dim white", (12, 12, 12))):
        every(*rgb); time.sleep(1)
        ask("All four %s now: right color, steady, no flicker?" % what)
    for k, n in enumerate(NAMES):
        put(n, 20 * k + 10)
    time.sleep(1)
    say("   All 12 at different levels: " + "; ".join(page("Lights")))
    ask("Four different colors now: steady, no flicker?")

def keys():
    """The input device that the power button reaches Linux through."""
    for d in glob.glob("/sys/class/input/event*"):
        if open(d + "/device/name").read().strip() == "gpio-keys":
            return "/dev/input/" + os.path.basename(d)
    sys.exit("no gpio-keys input device")

def watch(seconds, stop_after=1.5):
    """Print each key event; end a moment after the release."""
    fd = os.open(keys(), os.O_RDONLY | os.O_NONBLOCK)
    size, down, held, end, n = struct.calcsize("llHHi"), None, None, time.monotonic() + seconds, 0
    try:
        while time.monotonic() < end:
            if not select.select([fd], [], [], 0.1)[0]:
                continue
            data = os.read(fd, size * 64)
            for k in range(0, len(data), size):
                s, us, typ, code, val = struct.unpack("llHHi", data[k:k + size])
                if typ != 1:
                    continue
                t, n = s + us / 1e6, n + 1
                if val == 1:
                    down = t; print("   (pressed)", flush=True)
                elif val == 0 and down:
                    held = t - down; end = min(end, time.monotonic() + stop_after)
    finally:
        os.close(fd)
    say("   Linux saw %d key events%s" % (n, ", held %.2f s, key %d" % (held, code) if held else ""))

def button():
    say("Power button: the one lying flat, near the UNO marking. Do NOT hold it for 10 seconds: that restarts the board.")
    say("   Before: " + "; ".join(page("Power button", "Restarts")))
    every(0, 0, 60)
    say("The lights are dim blue. They should come back to dim blue after each press.")
    for what, q in (
        ("press it briefly, once", "Did light 1 flash yellow, then return to blue?"),
        ("hold about 5 seconds, then let go", "Did light 1 blink yellow once a second, the others stay blue, then all return to blue?"),
        ("hold about 8 seconds, and let go while light 1 is still yellow", "Yellow blinking, then back to blue?")):
        print("Now, within 40 seconds: " + what, flush=True)
        watch(40)
        time.sleep(1)
        say("   Now: " + "; ".join(page("Restarts")))
        ask(q)

if __name__ == "__main__":
    if sys.argv[1:] not in (["lights"], ["button"]):
        sys.exit(__doc__)
    before = {n: get(n) for n in NAMES}
    try:
        {"lights": lights, "button": button}[sys.argv[1]]()
    except (KeyboardInterrupt, EOFError):
        print("\nstopped")
    finally:
        for n, v in before.items():
            put(n, v)
        say("Lights put back as they were.")

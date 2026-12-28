#!/usr/bin/env python3
"""Measure what the fan does and how well it cools, at each drive, under one steady load.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    sudo python3 fancooltest.py check                       two minutes: do this first
    sudo python3 fancooltest.py run --image 0.6.15 --room 22.5 --out DIR
    sudo python3 fancooltest.py run ... --phases steps      one part: starts, steps, linux
    sudo python3 fancooltest.py restore                     put Linux back in charge
    python3 fancooltest.py report DIR --room-end 23.0       the table
    python tools/fancooltest.py --selftest                  no board

Runs ON the board, as root, with Python's standard library. The plan it
follows is docs/notes/mcu/board-duties-plan.md, "Cooling test".

WHAT IT CHANGES, and puts back however it ends, short of a power cut or
kill -9 (then use `restore`, or restart the board): the fan's drive; Linux's
control of the one temperature sensor that runs the fan; and the lowest and
highest clock of the cores. To put Linux back in charge it detaches the fan's
driver and attaches it again, so that nothing this test wrote is left in it. Every other sensor keeps its own protection.

IT STOPS AT 90 C on any processor sensor: the load ends, the fan goes to
100%, and it waits for 60 C before giving control back.
"""
import argparse
import csv
import glob
import json
import multiprocessing
import os
import signal
import statistics
import sys
import tempfile
import time

STEPS = (100, 80, 60, 40, 20, 40, 10, 0)
START_DRIVES = (10, 20, 40)
STARTS = 10
STOP_C, SAFE_C = 90.0, 60.0
SETTLE_BAND_C, SETTLE_S, SETTLE_MAX_S, RECORD_S = 0.5, 120, 600, 60
LINUX_PHASE_S = 900
CLOCK_KHZ = 1960000        # the highest clock at or below this, on every core
STATE = "/run/fancooltest.json"
DRIVER = "/sys/bus/i2c/drivers/emc2305"
FIELDS = ("t", "phase", "asked", "pwm", "rpm", "hottest", "mean", "watts")


class TooHot(Exception):
    pass


class Refused(Exception):
    """The board would not do what was asked, so a result would mean nothing."""


class Linux:
    """The board's files, clock and load. The selftest puts a model in its place."""

    def read(self, path):
        with open(path) as f:
            return f.read().strip()

    def write(self, path, value):
        with open(path, "w") as f:
            f.write(str(value))

    def glob(self, pattern):
        return sorted(glob.glob(pattern))

    now = staticmethod(time.monotonic)
    sleep = staticmethod(time.sleep)

    def __init__(self):
        self.workers = []

    def load(self, on):
        for p in self.workers:
            p.kill()
            p.join()
        self.workers = []
        if on:
            for cpu in sorted(os.sched_getaffinity(0)):
                p = multiprocessing.Process(target=_burn, args=(cpu,), daemon=True)
                p.start()
                self.workers.append(p)


def _burn(cpu):
    """The load: one core hashing the same block for ever."""
    import hashlib
    for s in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(s, signal.SIG_DFL)
    signal.signal(signal.SIGINT, signal.SIG_IGN)
    os.sched_setaffinity(0, {cpu})
    block = bytes(1 << 20)
    parent = os.getppid()
    while os.getppid() == parent:      # ends by itself if the test is killed
        hashlib.sha256(block).digest()


class Board:
    def __init__(self, sys_):
        self.s = sys_
        self.find()

    def find(self):
        sys_ = self.s
        fan = [h for h in sys_.glob("/sys/class/hwmon/hwmon*") if sys_.read(h + "/name") == "emc2305"]
        mon = [h for h in sys_.glob("/sys/class/hwmon/hwmon*") if sys_.read(h + "/name") == "ina232"]
        if len(fan) != 1 or len(mon) != 1:
            raise Refused("found %d fan controllers and %d power monitors, not one of each"
                          % (len(fan), len(mon)))
        self.pwm, self.rpm = fan[0] + "/pwm1", fan[0] + "/fan1_input"
        self.power = mon[0] + "/power1_input"
        self.temps, zone = [], []
        for z in sys_.glob("/sys/class/thermal/thermal_zone*"):
            if sys_.read(z + "/type").startswith("cpu"):
                self.temps.append(z + "/temp")
            for c in sys_.glob(z + "/cdev*"):
                if c.rsplit("cdev", 1)[1].isdigit() and sys_.read(c + "/type") == "emc2305_fan":
                    zone.append(z + "/mode")
        steps = [c for c in sys_.glob("/sys/class/thermal/cooling_device*")
                 if sys_.read(c + "/type") == "emc2305_fan"]
        if len(zone) != 1 or len(steps) != 1 or len(self.temps) < 2:
            raise Refused("found %d sensors that run the fan and %d processor sensors"
                          % (len(zone), len(self.temps)))
        self.zone, self.step = zone[0], steps[0]
        self.clocks = sys_.glob("/sys/devices/system/cpu/cpufreq/policy*")

    def sample(self):
        t = [int(self.s.read(p)) / 1000 for p in self.temps]
        try:
            rpm = int(self.s.read(self.rpm))
        except OSError:
            rpm = -1
        return {"pwm": int(self.s.read(self.pwm)), "rpm": rpm, "hottest": max(t),
                "mean": statistics.mean(t), "watts": int(self.s.read(self.power)) / 1e6}

    def take(self):
        """Save what will be changed, then take the fan from Linux and fix the clocks."""
        saved = {"pwm": self.s.read(self.pwm), "zone": self.s.read(self.zone),
                 "clocks": {c: [self.s.read(c + "/scaling_min_freq"),
                                self.s.read(c + "/scaling_max_freq")] for c in self.clocks}}
        if saved["zone"] != "enabled":
            raise Refused("Linux is not in charge of the fan; run `restore` first")
        self.s.write(STATE, json.dumps(saved))
        for c in self.clocks:
            fits = [int(k) for k in self.s.read(c + "/scaling_available_frequencies").split()
                    if int(k) <= CLOCK_KHZ]
            if not fits:
                raise Refused("no clock at or below %d kHz on %s" % (CLOCK_KHZ, c))
            self.s.write(c + "/scaling_min_freq", min(fits))
            self.s.write(c + "/scaling_max_freq", max(fits))
            self.s.write(c + "/scaling_min_freq", max(fits))
        self.s.write(self.zone, "disabled")
        self.s.write(self.step + "/cur_state", 0)

    def agrees(self):
        """Does the drive match the step Linux says the fan is at?"""
        step, top = (int(self.s.read(self.step + n)) for n in ("/cur_state", "/max_state"))
        return abs(int(self.s.read(self.pwm)) - round(255 * step / top)) <= 3

    def reattach(self):
        """Detach the fan's driver and attach it again, and find its files afresh."""
        name = [p.rsplit("/", 1)[1] for p in self.s.glob(DRIVER + "/*-002f")]
        if name:
            self.s.write(DRIVER + "/unbind", name[0])
            self.s.sleep(1)
        self.s.write(DRIVER + "/bind", name[0] if name else "13-002f")
        self.s.sleep(3)
        self.find()

    def give_back(self):
        """Undo take(). Tries every part even if one fails, and says which did."""
        failed = []

        def put(path, value):
            try:
                self.s.write(path, value)
            except OSError as e:
                failed.append("%s: %s" % (path, e))
        try:
            saved = json.loads(self.s.read(STATE))
        except (OSError, ValueError):
            saved = {"pwm": None, "zone": "enabled", "clocks": {}}
        for c, (low, high) in saved["clocks"].items():
            put(c + "/scaling_min_freq", self.s.read(c + "/cpuinfo_min_freq"))
            put(c + "/scaling_max_freq", high)
            put(c + "/scaling_min_freq", low)
        try:
            self.reattach()
            put(self.zone, "enabled")
            for _ in range(30):
                self.s.sleep(1)
                if self.agrees():
                    break
            else:
                failed.append("the fan's drive does not match the step Linux says it is at")
            if self.s.read(self.zone) != "enabled":
                failed.append("Linux is still not in charge of the fan")
        except (OSError, Refused) as e:
            failed.append("the fan's driver: %s" % e)
        return failed

    def drive(self, percent):
        """Set the drive, and refuse to go on if it did not take."""
        want = round(percent * 255 / 100)
        self.s.write(self.pwm, want)
        self.s.sleep(2)
        got = int(self.s.read(self.pwm))
        if abs(got - want) > 3:
            raise Refused("asked for a drive of %d of 255 and it reads %d" % (want, got))


class Test:
    def __init__(self, board, out, say=print, ask=None):
        self.b, self.s, self.out, self.say, self.ask = board, board.s, out, say, ask
        self.f = open(os.path.join(out, "samples.csv"), "a", newline="")
        self.csv = csv.DictWriter(self.f, FIELDS)
        if self.f.tell() == 0:
            self.csv.writeheader()

    def second(self, phase, asked):
        self.s.sleep(1)
        r = self.b.sample()
        self.csv.writerow(dict(r, t="%.1f" % self.s.now(), phase=phase, asked=asked,
                               mean="%.2f" % r["mean"]))
        self.f.flush()
        if r["hottest"] >= STOP_C:
            raise TooHot("%.1f C at %s" % (r["hottest"], phase))
        return r

    def starts(self):
        """Ten starts from rest at each low drive, with no load."""
        for d in START_DRIVES:
            for n in range(1, STARTS + 1):
                self.b.drive(0)
                for _ in range(10):
                    self.second("rest", 0)
                self.b.drive(d)
                for _ in range(6):
                    self.second("start-%d-%d" % (d, n), d)
                got = self.ask("start %d of %d at %d%%: is it turning? y/n " % (n, STARTS, d)) if self.ask else ""
                with open(os.path.join(self.out, "starts.csv"), "a") as f:
                    f.write("%d,%d,%s\n" % (d, n, {"y": "yes", "n": "no"}.get(got.strip().lower()[:1], "not answered")))

    def steps(self):
        self.s.load(True)
        for i, d in enumerate(STEPS):
            self.b.drive(d)
            self.say("step %d of %d: %d%%, waiting for a steady temperature" % (i + 1, len(STEPS), d))
            hot, t0, settled = [], self.s.now(), False
            while self.s.now() - t0 < SETTLE_MAX_S and not settled:
                hot.append(self.second("settle-%d" % i, d)["hottest"])
                last = [statistics.mean(hot[k:k + 10]) for k in range(max(0, len(hot) - SETTLE_S), len(hot) - 9)]
                settled = len(hot) >= SETTLE_S and max(last) - min(last) < SETTLE_BAND_C
            name = "step-%d-%s" % (i, "steady" if settled else "unsettled")
            for _ in range(RECORD_S):
                self.second(name, d)
        self.s.load(False)

    def linux(self):
        """Linux in charge: idle, the same load, idle."""
        failed = self.b.give_back()
        if failed:
            raise Refused("; ".join(failed))
        for part, on in (("idle-1", False), ("load", True), ("idle-2", False)):
            self.s.load(on)
            self.say("Linux in charge, %s, %d minutes" % (part, LINUX_PHASE_S // 60))
            for _ in range(LINUX_PHASE_S):
                self.second("linux-" + part, "")
        self.s.load(False)

    def end(self, hot):
        """Make the board safe first, then say so."""
        self.s.load(False)
        if hot:
            try:
                self.s.write(self.b.zone, "disabled")
                self.s.write(self.b.pwm, 255)
                self.say("TOO HOT: load off, fan to 100%%, waiting for %d C" % SAFE_C)
                for _ in range(600):
                    self.s.sleep(1)
                    if self.b.sample()["hottest"] <= SAFE_C:
                        break
            except (OSError, Refused) as e:
                self.say("could not hold the fan at 100%%: %s" % e)
        failed = self.b.give_back()
        for x in failed:
            self.say("NOT RESTORED: " + x)
        self.say("Linux is in charge of the fan again" if not failed
                 else "run `restore`, or restart the board")
        self.f.close()
        return not failed

    def check(self):
        """Take the fan, set three drives, give it back."""
        for d in (0, 40, 100):
            self.b.drive(d)
            self.say("%d%%: %s" % (d, self.second("check", d)))


def safely(say):
    """Say things, and carry on when nobody is listening any more."""
    def speak(text):
        try:
            say(text)
        except (OSError, ValueError):
            pass
    return speak


def run(sys_, out, image, room, phases, say=print, ask=None):
    """Returns 0, 1 when the test stopped itself, or 3 when something was not put back."""
    say = safely(say)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "about.json"), "w") as f:
        json.dump({"image": image, "room_start": room, "phases": phases,
                   "when": time.strftime("%Y-%m-%d %H:%M:%S%z")}, f, indent=1)
    board = Board(sys_)
    test, code, hot = Test(board, out, say, ask), 0, False
    try:
        for p in phases:
            if p != "linux" and sys_.read(board.zone) == "enabled":
                board.take()
            getattr(test, p)()
    except TooHot as e:
        hot, code = True, 1
        say("stopped: %s" % e)
    except (Refused, OSError) as e:
        code = 1
        say("stopped: %s" % e)
    except KeyboardInterrupt:
        code = 1
        say("stopped by hand")
    finally:
        for s in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            signal.signal(s, signal.SIG_IGN)       # nothing may cut the clean-up short
        if not test.end(hot):
            code = 3
    return code


def report(out, room_end=None):
    with open(os.path.join(out, "about.json")) as f:
        about = json.load(f)
    groups = {}
    with open(os.path.join(out, "samples.csv"), newline="") as f:
        for r in csv.DictReader(f):
            groups.setdefault(r["phase"], []).append(r)

    def col(rows, k):
        return [float(r[k]) for r in rows]
    room = about["room_start"] if room_end is None else (about["room_start"] + room_end) / 2
    lines = ["Image %s, %s, room %.1f C to %s" % (about["image"], about["when"], about["room_start"],
             "not given" if room_end is None else "%.1f C" % room_end), "",
             "| Drive | Speed Linux reads, middle (lowest to highest) | Hottest | Power | Rise per watt | Steady |",
             "|---|---|---|---|---|---|"]
    forty = []
    for name in sorted((g for g in groups if g.startswith("step-")), key=lambda g: int(g.split("-")[1])):
        r = groups[name]
        rpm, hot, w = col(r, "rpm"), statistics.mean(col(r, "hottest")), statistics.mean(col(r, "watts"))
        if r[0]["asked"] == "40":
            forty.append(hot)
        lines.append("| %s%% | %.0f (%.0f to %.0f) | %.1f C | %.2f W | %.2f C/W | %s |"
                     % (r[0]["asked"], statistics.median(rpm), min(rpm), max(rpm), hot, w,
                        (hot - room) / w, "yes" if name.endswith("steady") and "un" not in name else "NO"))
    lines.append("")
    if len(forty) == 2:
        d = abs(forty[0] - forty[1])
        lines.append("The two 40%% steps differ by %.1f C: %s" % (d, "good" if d <= 1 else
                     "THE RUN DOES NOT COUNT, the room or the load moved"))
    else:
        lines.append("INCOMPLETE: %d of the two 40%% steps recorded" % len(forty))
    if os.path.exists(os.path.join(out, "starts.csv")):
        with open(os.path.join(out, "starts.csv")) as f:
            rows = [x.strip().split(",") for x in f]
        for d in START_DRIVES:
            a = [x[2] for x in rows if x[0] == str(d)]
            lines.append("Starts from rest at %d%%: %d turned, %d did not, %d not answered"
                         % (d, a.count("yes"), a.count("no"), a.count("not answered")))
    for part in ("idle-1", "load", "idle-2"):
        r = groups.get("linux-" + part)
        if r:
            on = [v > 0 for v in col(r, "pwm")]
            lines.append("Linux in charge, %s: %d starts, on %.0f%% of the time, hottest %.1f C"
                         % (part, sum(b and not a for a, b in zip(on, on[1:])),
                            100 * sum(on) / len(on), max(col(r, "hottest"))))
    return "\n".join(lines)


class Model(Linux):
    """A pretend board: one warm lump, a fan, and the files Linux shows."""

    def __init__(self, ambient=22.0, cooling=1.0, floor=0):
        super().__init__()
        self.t, self.temp, self.on, self.lazy = 0.0, 36.0, False, False
        self.ambient, self.cooling, self.floor = ambient, cooling, floor
        h, z, c = "/sys/class/hwmon/hwmon", "/sys/class/thermal/thermal_zone", "/sys/devices/system/cpu/cpufreq/policy0"
        self.d = {h + "0/name": "emc2305", h + "0/pwm1": "102", h + "1/name": "ina232",
                  z + "0/type": "cpu-0-thermal", z + "1/type": "cpuss-0-0-thermal",
                  z + "0/cdev0/type": "idle-cpu1", z + "1/cdev2/type": "emc2305_fan",
                  z + "1/mode": "enabled", "/sys/class/thermal/cooling_device0/type": "emc2305_fan",
                  "/sys/class/thermal/cooling_device0/cur_state": "4", "/sys/class/thermal/cooling_device0/max_state": "10",
                  DRIVER + "/13-002f": "", c + "/scaling_min_freq": "300000",
                  c + "/scaling_max_freq": "2361600", c + "/cpuinfo_min_freq": "300000",
                  c + "/scaling_available_frequencies": "300000 1958400 2361600"}
        self.first = dict(self.d)

    def now(self):
        return self.t

    def sleep(self, s):
        for _ in range(int(s)):
            fan = int(self.d["/sys/class/hwmon/hwmon0/pwm1"]) / 255
            end = self.ambient + self.watts() * (3.0 - 1.6 * fan) * self.cooling
            self.temp += (end - self.temp) * 0.05
            self.t += 1

    def watts(self):
        return 20.0 if self.on else 5.0

    def load(self, on):
        self.on = on

    def glob(self, pattern):
        import fnmatch
        depth = pattern.count("/")
        return sorted({"/".join(p.split("/")[:depth + 1]) for p in self.d
                       if fnmatch.fnmatch("/".join(p.split("/")[:depth + 1]), pattern)})

    def read(self, p):
        if p.endswith("/temp"):
            return str(int(self.temp * 1000))
        if p.endswith("power1_input"):
            return str(int(self.watts() * 1e6))
        if p.endswith("fan1_input"):
            return str(int(self.d["/sys/class/hwmon/hwmon0/pwm1"]) * 20)
        if p not in self.d:
            raise OSError("no " + p)
        return self.d[p]

    def write(self, p, v):
        pwm, step = "/sys/class/hwmon/hwmon0/pwm1", "/sys/class/thermal/cooling_device0/cur_state"
        if p == pwm:
            v = max(int(v), self.floor)
        if p == DRIVER + "/bind":
            self.d[pwm], self.d[step] = "0", "0"
        self.d[p] = str(v)
        if p.endswith("/mode") and v == "enabled" and not self.lazy:
            self.d[step], self.d[pwm] = "4", "102"

    def restored(self):
        return all(self.d[k] == v for k, v in self.first.items())


def selftest():
    bad = []

    def check(ok, what):
        print("%s  %s" % ("pass" if ok else "FAIL", what))
        if not ok:
            bad.append(what)
    quiet = lambda *_: None
    every = ["starts", "steps", "linux"]
    with tempfile.TemporaryDirectory() as d:
        m = Model()
        check(run(m, d + "/a", "x", 22.0, every, quiet) == 0, "a whole run ends well")
        check(m.restored() and not m.on, "the fan, its control and the clocks are put back, the load is off")
        check("Starts from rest at 10%: 0 turned, 0 did not, 10 not answered" in report(d + "/a"),
              "starts nobody answered for are not counted as good")
        text = report(d + "/a", 22.0)
        check(text.count("| yes |") == len(STEPS) and "good" in text, "every step is steady and the two 40% steps agree")
        check("| 100% | 5100 (5100 to 5100) | 50.0 C | 20.00 W | 1.40 C/W |" in text, "the table's figures are the model's")
        check(text.count("Linux in charge") == 3, "all three parts with Linux in charge are reported")

        m = Model(cooling=1.6)
        check(run(m, d + "/b", "x", 22.0, every, quiet) == 1, "too hot stops the run")
        check(m.temp <= SAFE_C + 1 and m.restored() and not m.on, "it cools to 60 C, then puts everything back")
        check("INCOMPLETE" in report(d + "/b"), "the report of a stopped run says it is incomplete")

        m = Model(floor=76)
        check(run(m, d + "/c", "x", 22.0, ["steps"], quiet) == 1 and m.restored(),
              "a drive that does not take stops the run")

        m = Model()
        real, m.count = m.sleep, 0

        def interrupted(s):
            m.count += 1
            if m.count == 50:
                raise KeyboardInterrupt
            real(s)
        m.sleep = interrupted
        check(run(m, d + "/d", "x", 22.0, ["steps"], quiet) == 1 and m.restored() and not m.on,
              "stopped by hand, everything is put back")

        m = Model()
        said = []

        def gone(text):
            said.append(text)
            raise BrokenPipeError
        hot = Model(cooling=1.6)
        check(run(hot, d + "/h", "x", 22.0, ["steps"], gone) == 1 and hot.restored() and hot.temp <= SAFE_C + 1,
              "with nobody listening, a hot board is still cooled and put back")

        m = Model()
        real_bind = m.write

        def floor_left(p, v):
            real_bind(p, v)
            if p.endswith("/mode") and v == "enabled":
                m.d["/sys/class/thermal/cooling_device0/cur_state"] = "0"
        m.write = floor_left
        check(run(m, d + "/i", "x", 22.0, ["check"], quiet) == 3, "a drive that does not match Linux's step is reported")

        answers = iter("yynyyyyyyy" * 3)
        run(Model(), d + "/j", "x", 22.0, ["starts"], quiet, lambda _: next(answers))
        check("at 20%: 9 turned, 1 did not, 0 not answered" in report(d + "/j"), "the answers about starts are counted")

        m = Model()
        m.stuck = m.write
        m.write = lambda p, v: None if p.endswith("/mode") and v == "enabled" else m.stuck(p, v)
        check(run(m, d + "/e", "x", 22.0, ["steps"], quiet) == 3, "a control that is not put back is reported")

        m = Model()
        m.d["/sys/class/thermal/thermal_zone1/mode"] = "disabled"
        check(run(m, d + "/f", "x", 22.0, ["linux"], quiet) == 0 and
              m.d["/sys/class/thermal/thermal_zone1/mode"] == "enabled", "with nothing saved, Linux is still put in charge")

        m = Model(ambient=22.0)
        slow = m.sleep

        def drifting(s):
            m.ambient += 0.0035 * s
            slow(s)
        m.sleep = drifting
        run(m, d + "/g", "x", 22.0, ["steps"], quiet)
        check("DOES NOT COUNT" in report(d + "/g"), "a room that warms makes the run not count")
    print("fancooltest selftest: %d failed" % len(bad))
    return 1 if bad else 0


def main():
    if "--selftest" in sys.argv[1:]:
        return selftest()
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--image", required=True, help="the firmware on the microcontroller, such as 0.6.15")
    r.add_argument("--room", type=float, required=True, help="the room's temperature now, in C")
    r.add_argument("--out", required=True)
    r.add_argument("--phases", default="starts,steps,linux")
    sub.add_parser("restore")
    sub.add_parser("check")
    p = sub.add_parser("report")
    p.add_argument("dir")
    p.add_argument("--room-end", type=float)
    a = ap.parse_args()
    if a.cmd == "report":
        print(report(a.dir, a.room_end))
        return 0
    if os.geteuid() != 0:
        ap.error("this needs root: run it with sudo")
    if a.cmd == "restore":
        failed = Board(Linux()).give_back()
        print("\n".join(failed) or "Linux is in charge of the fan again")
        return 3 if failed else 0
    if a.cmd == "check":
        a.phases, a.image, a.room, a.out = "check", "check", 0.0, tempfile.mkdtemp(prefix="fancheck")
    phases = a.phases.split(",")
    if a.cmd == "run" and set(phases) - {"starts", "steps", "linux"}:
        ap.error("--phases takes starts, steps and linux")

    def stop(*_):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGHUP, stop)
    return run(Linux(), a.out, a.image, a.room, phases, ask=input if sys.stdin.isatty() else None)


if __name__ == "__main__":
    sys.exit(main())

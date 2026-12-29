#!/usr/bin/env python3
"""Measure what the fan does and how well it cools, at each drive, under one steady load.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    sudo python3 fancooltest.py check                       two minutes: do this first
    sudo python3 fancooltest.py run --image 0.6.15 --room 22.5 --out DIR
    sudo python3 fancooltest.py run ... --phases steps      one part: starts, steps
    python3 fancooltest.py cycles --image 0.6.15 --room 22.5 --out DIR2
                                                            Linux in charge; no root
    sudo python3 fancooltest.py restore                     put Linux back in charge
    python3 fancooltest.py report DIR --room-end 23.0       the results of run or cycles
    python tools/fancooltest.py --selftest                  no board

Runs ON the board, as root, with Python's standard library. The plan it
follows is docs/notes/mcu/board-duties-plan.md, "Cooling test".

`cycles` heats the processor and lets it cool, six times, and only watches what
Linux does with the fan. It writes no setting.

WHAT `run` CHANGES, and puts back however it ends, short of a power cut or
kill -9 (then use `restore`, or restart the board): the fan's drive; the policy
of the one temperature sensor that runs the fan; and the lowest and highest
clock of the cores. To put Linux back in charge it detaches the fan's driver
and attaches it again, so that nothing this test wrote is left in it. That
starts the fan at 40%, and below 38 C Linux does not turn it off, so the test
does.

NO SENSOR IS EVER SWITCHED OFF. The policy `user_space` leaves the sensor on
and only stops it from driving the fan. Linux ignores the alarm of a sensor
that is off, so above its limit the alarm repeats without end and takes a whole
core. The test counts these alarms and stops if they flood.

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
HOLDS_S = (0, 0, 30, 30, 60, 60)     # cycles: load kept on this long after the fan starts
HEAT_MAX_S = COOL_MAX_S = 240
AFTER_OFF_S = 20
CLOCK_KHZ = 1960000        # the highest clock at or below this, on every core
FLOOD_PER_S = 1000         # sensor alarms; a sensor that is answered gives a few
STOP_LOAD_S = 10           # how long the load gets to end
SLOWEST_RPM = (980, 985)   # image 0.6.16 gives Linux 983 for any slower turning fan
LINUX_ON_C = 38.0          # Linux turns the fan on here
HANDS_OFF, LINUX_POLICY = "user_space", "step_wise"
STATE = "/run/fancooltest.json"
DRIVER = "/sys/bus/i2c/drivers/emc2305"
CYCLE_FIELDS = ("t", "round", "phase", "zone", "step", "pwm", "rpm", "hottest", "watts")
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
        """Start or end the load. Never waits for ever for it to end."""
        for p in self.workers:
            p.kill()
        end = time.monotonic() + STOP_LOAD_S
        for p in self.workers:
            p.join(max(0.0, end - time.monotonic()))
        self.workers = [p for p in self.workers if p.is_alive()]
        if self.workers:
            raise Refused("%d of the load's processes did not end in %d s"
                          % (len(self.workers), STOP_LOAD_S))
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
        self.s, self.taken = sys_, False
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
                    zone.append(z)
        steps = [c for c in sys_.glob("/sys/class/thermal/cooling_device*")
                 if sys_.read(c + "/type") == "emc2305_fan"]
        if len(zone) != 1 or len(steps) != 1 or len(self.temps) < 2:
            raise Refused("found %d sensors that run the fan and %d processor sensors"
                          % (len(zone), len(self.temps)))
        self.zone, self.mode, self.policy, self.step = zone[0] + "/temp", zone[0] + "/mode", zone[0] + "/policy", steps[0]
        self.clocks = sys_.glob("/sys/devices/system/cpu/cpufreq/policy*")

    def sample(self):
        t = [int(self.s.read(p)) / 1000 for p in self.temps]
        try:
            rpm = int(self.s.read(self.rpm))
        except OSError:
            rpm = -1
        return {"pwm": int(self.s.read(self.pwm)), "rpm": rpm, "hottest": max(t),
                "mean": statistics.mean(t), "watts": int(self.s.read(self.power)) / 1e6}

    def linux_has_it(self):
        return self.s.read(self.policy) != HANDS_OFF and self.s.read(self.mode) == "enabled"

    def alarms(self):
        """How many times the temperature sensors have interrupted a core."""
        n = 0
        for line in self.s.read("/proc/interrupts").splitlines():
            if "thermal-sensor" in line:
                for word in line.split()[1:]:
                    if not word.isdigit():
                        break
                    n += int(word)
        return n

    def take(self):
        """Save what will be changed, then take the fan from Linux and fix the clocks."""
        saved = {"pwm": self.s.read(self.pwm), "policy": self.s.read(self.policy),
                 "clocks": {c: [self.s.read(c + "/scaling_min_freq"),
                                self.s.read(c + "/scaling_max_freq")] for c in self.clocks}}
        if not self.linux_has_it():
            raise Refused("Linux is not in charge of the fan; run `restore` first")
        if HANDS_OFF not in self.s.read(self.policy.replace("policy", "available_policies")).split():
            raise Refused("this Linux has no %s policy, so the fan cannot be taken" % HANDS_OFF)
        self.s.write(STATE, json.dumps(saved))
        for c in self.clocks:
            fits = [int(k) for k in self.s.read(c + "/scaling_available_frequencies").split()
                    if int(k) <= CLOCK_KHZ]
            if not fits:
                raise Refused("no clock at or below %d kHz on %s" % (CLOCK_KHZ, c))
            self.s.write(c + "/scaling_min_freq", min(fits))
            self.s.write(c + "/scaling_max_freq", max(fits))
            self.s.write(c + "/scaling_min_freq", max(fits))
        self.hold()
        self.s.write(self.step + "/cur_state", 0)
        self.taken = True

    def hold(self):
        """Stop Linux from driving the fan, with its sensor still on."""
        self.s.write(self.policy, HANDS_OFF)
        if self.s.read(self.policy) != HANDS_OFF or self.s.read(self.mode) != "enabled":
            raise Refused("Linux did not let go of the fan with its sensor on")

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

    def below_on(self):
        """Is the sensor that runs the fan below where Linux turns it on?"""
        return int(self.s.read(self.zone)) < LINUX_ON_C * 1000

    def leave_off(self):
        """Turn off a fan that Linux did not ask for, unless it asks meanwhile."""
        step = self.s.read(self.step + "/cur_state")
        self.s.write(self.step + "/cur_state", 0)
        self.s.sleep(1)
        if not self.below_on():
            self.s.write(self.step + "/cur_state", max(int(step), 4))
        elif not self.agrees():
            raise Refused("it did not turn off")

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
            saved = {"clocks": {}}
        for c, (low, high) in saved["clocks"].items():
            put(c + "/scaling_min_freq", self.s.read(c + "/cpuinfo_min_freq"))
            put(c + "/scaling_max_freq", high)
            put(c + "/scaling_min_freq", low)
        # The policy goes back first: attaching the driver is what makes Linux look again.
        policy = saved.get("policy", LINUX_POLICY)
        put(self.policy, policy)
        if self.s.read(self.mode) != "enabled":
            put(self.mode, "enabled")
        try:
            cool = self.below_on()
            self.reattach()
            for _ in range(30):
                self.s.sleep(1)
                cool = cool and self.below_on()
                if self.agrees():
                    if cool and policy == LINUX_POLICY:
                        self.leave_off()
                    break
            else:
                failed.append("the fan's drive does not match the step Linux says it is at")
            if self.s.read(self.mode) != "enabled" or self.s.read(self.policy) != policy:
                failed.append("Linux is still not in charge of the fan")
        except (OSError, Refused) as e:
            failed.append("the fan's driver: %s" % e)
        self.taken = False
        return failed

    def drive(self, percent):
        """Set the drive, and refuse to go on if it did not take."""
        want = round(percent * 255 / 100)
        self.s.write(self.pwm, want)
        self.s.sleep(2)
        got = int(self.s.read(self.pwm))
        if abs(got - want) > 3:
            raise Refused("asked for a drive of %d of 255 and it reads %d" % (want, got))


class Flood:
    """Refuses to go on when the sensors' alarms come so fast that they take a core."""

    def __init__(self, board):
        self.b, self.last = board, None

    def look(self, phase):
        now, n = self.b.s.now(), self.b.alarms()
        if self.last and n - self.last[1] > FLOOD_PER_S * max(1.0, now - self.last[0]):
            raise Refused("%d sensor alarms in %.0f s at %s: a core is busy with them, not with the load"
                          % (n - self.last[1], now - self.last[0], phase))
        self.last = now, n


class Test:
    def __init__(self, board, out, say=print, ask=None):
        self.b, self.s, self.out, self.say, self.ask = board, board.s, out, say, ask
        self.flood = Flood(board)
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
        self.flood.look(phase)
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

    def end(self, hot):
        """Make the board safe first, then say so."""
        stuck = []
        try:
            self.s.load(False)
        except Refused as e:
            stuck.append(str(e))
        if hot:
            try:
                self.b.hold()
                self.s.write(self.b.pwm, 255)
                self.say("TOO HOT: load off, fan to 100%%, waiting for %d C" % SAFE_C)
                for _ in range(600):
                    self.s.sleep(1)
                    if self.b.sample()["hottest"] <= SAFE_C:
                        break
            except (OSError, Refused) as e:
                self.say("could not hold the fan at 100%%: %s" % e)
        failed = self.b.give_back()
        if stuck:           # an answered sensor may have given them their core back
            try:
                self.s.load(False)
            except Refused as e:
                failed.append(str(e))
        for x in failed:
            self.say("NOT RESTORED: " + x)
        self.say("Linux is in charge of the fan again, and the load has ended" if not failed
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
            if not board.taken:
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


def cycles(sys_, out, image, room, say=print):
    """Heat and cool with Linux in charge, writing no setting. Returns 0, or 1 if it stopped itself."""
    say, code = safely(say), 0
    try:
        board = Board(sys_)
        if not board.linux_has_it():
            raise Refused("Linux is not in charge of the fan; run `restore` first")
        os.makedirs(out)
        with open(os.path.join(out, "about.json"), "w") as f:
            json.dump({"image": image, "room_start": room, "phases": ["cycles"],
                       "when": time.strftime("%Y-%m-%d %H:%M:%S%z")}, f, indent=1)
        flood = Flood(board)
        with open(os.path.join(out, "cycles.csv"), "x", newline="") as f:
            table = csv.DictWriter(f, CYCLE_FIELDS)
            table.writeheader()

            def second(n, phase):
                sys_.sleep(1)
                r = board.sample()
                del r["mean"]
                r.update(t="%.1f" % sys_.now(), round=n, phase=phase, step=int(sys_.read(board.step + "/cur_state")),
                         zone=int(sys_.read(board.zone)) / 1000)
                table.writerow(r)
                f.flush()
                if r["hottest"] >= STOP_C:
                    raise TooHot("%.1f C in round %d" % (r["hottest"], n))
                flood.look("round %d" % n)
                return r

            for n, hold in enumerate(HOLDS_S, 1):
                say("round %d of %d" % (n, len(HOLDS_S)))
                sys_.load(True)
                t0, on = sys_.now(), None
                while sys_.now() - t0 < HEAT_MAX_S and (on is None or sys_.now() - on < hold):
                    if second(n, "heat")["step"] > 0 and on is None:
                        on = sys_.now()
                sys_.load(False)
                t0, off = sys_.now(), None
                while sys_.now() - t0 < COOL_MAX_S and (off is None or sys_.now() - off < AFTER_OFF_S):
                    if second(n, "cool")["step"] == 0 and off is None:
                        off = sys_.now()
    except TooHot as e:
        code = 1
        say("stopped: %s" % e)
    except (Refused, OSError) as e:
        code = 1
        say("stopped: %s" % e)
    except KeyboardInterrupt:
        code = 1
        say("stopped by hand")
    finally:
        try:
            sys_.load(False)
        except Refused as e:
            code = 1
            say("NOT ENDED: %s" % e)
    return code


def report_cycles(out, about):
    with open(os.path.join(out, "cycles.csv"), newline="") as f:
        rows = [{k: v if k == "phase" else float(v) for k, v in r.items()} for r in csv.DictReader(f)]
    lines = ["Image %s, %s, room %.1f C, Linux in charge of the fan" % (about["image"], about["when"], about["room_start"]), "",
             "| Round | Fan on at | Hottest | Fan off at | Off after the load ended |", "|---|---|---|---|---|"]
    good = apart = longest = still = 0
    for n in range(1, len(HOLDS_S) + 1):
        heat, cool = ([r for r in rows if r["round"] == n and r["phase"] == p] for p in ("heat", "cool"))
        on = next((r for r in heat if r["step"] > 0), None)
        off = next((r for r in cool if r["step"] == 0), None)
        good += bool(on and off)
        lines.append("| %d | %s | %s | %s | %s |" % (
            n, "%.1f C" % on["zone"] if on else "NEVER", "%.1f C" % max(r["zone"] for r in heat + cool) if heat else "-",
            "%.1f C" % off["zone"] if off else "NEVER", "%.0f s" % (off["t"] - cool[0]["t"]) if off else "-"))
    top = max([r["step"] for r in rows] + [0])
    zero = 0
    for r in rows:
        differ = (r["step"] > 0) != (r["pwm"] > 0)
        apart = apart + 1 if differ else 0
        longest = max(longest, apart)
        zero = zero + 1 if r["pwm"] == 0 and r["rpm"] != 0 else 0
        still = max(still, zero)
    lines += ["", "The fan went on and off in %d of %d rounds%s" % (good, len(HOLDS_S), "" if good == len(HOLDS_S) else ": NOT ALL"),
              "Highest step Linux asked for: %d" % top,
              "Linux's step and the drive disagreed for at most %d s in a row: %s" % (longest, "good" if longest <= 3 else "NOT GOOD"),
              "With the drive at 0 the fan was read as turning for at most %d s in a row: %s" % (still, "good" if still <= 10 else "NOT GOOD")]
    return "\n".join(lines)


def report(out, room_end=None):
    with open(os.path.join(out, "about.json")) as f:
        about = json.load(f)
    if os.path.exists(os.path.join(out, "cycles.csv")):
        return report_cycles(out, about)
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
    forty, slow = [], False
    for name in sorted((g for g in groups if g.startswith("step-")), key=lambda g: int(g.split("-")[1])):
        r = groups[name]
        rpm, hot, w = col(r, "rpm"), statistics.mean(col(r, "hottest")), statistics.mean(col(r, "watts"))
        if r[0]["asked"] == "40":
            forty.append(hot)
        speed = "%.0f (%.0f to %.0f)" % (statistics.median(rpm), min(rpm), max(rpm))
        if r[0]["asked"] != "0" and max(rpm) == 0:
            speed, slow = "0: stopped, or too slow for Linux to show", True
        elif SLOWEST_RPM[0] <= min(rpm) and max(rpm) <= SLOWEST_RPM[1]:
            speed, slow = "%.0f: this speed or slower" % statistics.median(rpm), True
        lines.append("| %s%% | %s | %.1f C | %.2f W | %.2f C/W | %s |"
                     % (r[0]["asked"], speed, hot, w,
                        (hot - room) / w, "yes" if name.endswith("steady") and "un" not in name else "NO"))
    lines.append("")
    if slow:
        lines.append("Linux cannot show a slow fan's speed. `cov board` shows the speed counted from the fan's pulses.")
    if len(forty) == 2:
        d = abs(forty[0] - forty[1])
        lines.append("The two 40%% steps differ by %.1f C, which includes any change in the room "
                     "between them" % d)
    else:
        lines.append("INCOMPLETE: %d of the two 40%% steps recorded" % len(forty))
    if os.path.exists(os.path.join(out, "starts.csv")):
        with open(os.path.join(out, "starts.csv")) as f:
            rows = [x.strip().split(",") for x in f]
        for d in START_DRIVES:
            a = [x[2] for x in rows if x[0] == str(d)]
            lines.append("Starts from rest at %d%%: %d turned, %d did not, %d not answered"
                         % (d, a.count("yes"), a.count("no"), a.count("not answered")))
    return "\n".join(lines)


class Model(Linux):
    """A pretend board: one warm lump, a fan, and the files Linux shows."""

    def __init__(self, ambient=22.0, cooling=1.0, floor=0):
        super().__init__()
        self.t, self.temp, self.on, self.count, self.storm, self.stays, self.writes = 0.0, 36.0, False, 0, False, False, 0
        self.ambient, self.cooling, self.floor = ambient, cooling, floor
        h, z, c = "/sys/class/hwmon/hwmon", "/sys/class/thermal/thermal_zone", "/sys/devices/system/cpu/cpufreq/policy0"
        self.d = {h + "0/name": "emc2305", h + "0/pwm1": "102", h + "1/name": "ina232",
                  z + "0/type": "cpu-0-thermal", z + "1/type": "cpuss-0-0-thermal",
                  z + "0/cdev0/type": "idle-cpu1", z + "1/cdev2/type": "emc2305_fan",
                  z + "1/mode": "enabled", z + "1/policy": LINUX_POLICY,
                  z + "1/available_policies": "user_space step_wise", "/sys/class/thermal/cooling_device0/type": "emc2305_fan",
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
            z, step = "/sys/class/thermal/thermal_zone1", "/sys/class/thermal/cooling_device0/cur_state"
            off = self.d[z + "/mode"] == "disabled"
            if self.linux and not off and self.d[z + "/policy"] == LINUX_POLICY:
                want = 4 if self.temp >= 38 else 0 if self.temp < 35 and not self.stays else int(self.d[step])
                self.d[step], self.d["/sys/class/hwmon/hwmon0/pwm1"] = str(want), str(self.follow(want))
            self.count += 19000 if self.storm or (off and self.temp > 38) else 1

    linux = False                       # whether its Linux moves the fan with the temperature
    follow = staticmethod(lambda step: round(25.5 * step))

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
        if p == "/proc/interrupts":
            return "    CPU0 CPU1\n 11: 900000 900000 GICv3 27 Level arch_timer\n390: %d 0 GICv3 538 Level c263000.thermal-sensor" % self.count
        if p not in self.d:
            raise OSError("no " + p)
        return self.d[p]

    def write(self, p, v):
        pwm, step = "/sys/class/hwmon/hwmon0/pwm1", "/sys/class/thermal/cooling_device0/cur_state"
        self.writes += 1
        if p == pwm:
            v = max(int(v), self.floor)
        self.d[p] = str(v)
        if p == DRIVER + "/bind":
            z = "/sys/class/thermal/thermal_zone1"
            linux = self.d[z + "/mode"] == "enabled" and self.d[z + "/policy"] == LINUX_POLICY
            self.d[step], self.d[pwm] = ("4", "102") if linux else ("0", "0")
            self.asked = self.temp >= 38
        elif p == step:
            self.d[pwm] = str(self.follow(int(v)))

    asked = None                        # whether Linux asked for the fan when its driver was attached

    def restored(self):
        """All as it was, except the fan: on only if Linux asked for it."""
        want = dict(self.first)
        if self.asked is False:
            want.update({"/sys/class/hwmon/hwmon0/pwm1": "0", "/sys/class/thermal/cooling_device0/cur_state": "0"})
        return all(self.d[k] == v for k, v in want.items())


def selftest():
    bad = []

    def check(ok, what):
        print("%s  %s" % ("pass" if ok else "FAIL", what))
        if not ok:
            bad.append(what)
    quiet = lambda *_: None
    every = ["starts", "steps"]
    with tempfile.TemporaryDirectory() as d:
        m = Model()
        check(run(m, d + "/a", "x", 22.0, every, quiet) == 0, "a whole run ends well")
        check(m.restored() and not m.on, "the fan, its control and the clocks are put back, the load is off")
        check("Starts from rest at 10%: 0 turned, 0 did not, 10 not answered" in report(d + "/a"),
              "starts nobody answered for are not counted as good")
        text = report(d + "/a", 22.0)
        check(text.count("| yes |") == len(STEPS) and "steps differ by 0.0 C" in text,
              "every step is steady and the two 40% steps agree")
        check("| 100% | 5100 (5100 to 5100) | 50.0 C | 20.00 W | 1.40 C/W |" in text, "the table's figures are the model's")

        check("slow" not in text and "| 0% | 0 (0 to 0) |" in text, "a fan with a speed, or with no drive, is not called slow")
        with open(d + "/a/samples.csv", newline="") as f:
            rows = list(csv.DictReader(f))
        os.mkdir(d + "/slow")
        with open(d + "/slow/samples.csv", "w", newline="") as f, open(d + "/a/about.json") as a, open(d + "/slow/about.json", "w") as b:
            b.write(a.read())
            w = csv.DictWriter(f, rows[0].keys())
            w.writeheader()
            w.writerows(dict(x, rpm={"10": "0", "20": "982"}.get(x["asked"], x["rpm"])) for x in rows)
        text = report(d + "/slow")
        check("| 10% | 0: stopped, or too slow for Linux to show |" in text and "| 20% | 982: this speed or slower |" in text
              and "| 0% | 0 (0 to 0) |" in text and "`cov board`" in text, "a fan too slow for Linux to show is not given a speed")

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
            if p == DRIVER + "/bind":
                m.d["/sys/class/thermal/cooling_device0/cur_state"] = "0"
        m.write = floor_left
        check(run(m, d + "/i", "x", 22.0, ["check"], quiet) == 3, "a drive that does not match Linux's step is reported")

        answers = iter("yynyyyyyyy" * 3)
        run(Model(), d + "/j", "x", 22.0, ["starts"], quiet, lambda _: next(answers))
        check("at 20%: 9 turned, 1 did not, 0 not answered" in report(d + "/j"), "the answers about starts are counted")

        m = Model()
        m.stuck = m.write
        m.write = lambda p, v: None if p.endswith("/policy") and v == LINUX_POLICY else m.stuck(p, v)
        check(run(m, d + "/e", "x", 22.0, ["steps"], quiet) == 3, "a control that is not put back is reported")

        m = Model()
        m.d["/sys/class/thermal/thermal_zone1/mode"] = "disabled"
        check(Board(m).give_back() == [] and
              m.d["/sys/class/thermal/thermal_zone1/mode"] == "enabled", "a sensor found switched off is switched on again")

        for temp, want in ((34.0, "0"), (36.5, "0"), (45.0, "102")):
            m = Model()
            m.temp, m.sleep = temp, lambda s: None
            check(Board(m).give_back() == [] and m.d["/sys/class/hwmon/hwmon0/pwm1"] == want,
                  "given back at %.1f C, the drive is left at %s" % (temp, want))
        m = Model()
        m.temp = 37.0

        def warms(s):
            if m.d["/sys/class/hwmon/hwmon0/pwm1"] == "0":
                m.temp = 39.0
        m.sleep = warms
        check(Board(m).give_back() == [] and m.d["/sys/class/hwmon/hwmon0/pwm1"] == "102",
              "a board that passes 38 C just as the fan is turned off gets it back")

        m = Model()
        m.d["/sys/class/thermal/thermal_zone1/policy"] = HANDS_OFF
        check(run(m, d + "/k", "x", 22.0, ["steps"], quiet) == 1 and m.restored(),
              "a fan left in the test's hands is refused, then given back to Linux")

        modes = []
        for name, m in (("/l", Model()), ("/m", Model(cooling=1.6))):
            def watched(p, v, plain=m.write):
                if p.endswith("/mode"):
                    modes.append(v)
                plain(p, v)
            m.write = watched
            run(m, d + name, "x", 22.0, every, quiet)
        check(modes == [], "no sensor is switched on or off, in a whole run or a too hot one")

        m = Model()
        m.storm = True
        said = []
        check(run(m, d + "/n", "x", 22.0, ["steps"], said.append) == 1 and m.restored() and not m.on
              and "sensor alarms" in said[-2], "a flood of sensor alarms stops the run")

        m = Model()
        off = m.write
        m.write = lambda p, v: off(p.replace("/policy", "/mode"), "disabled") if v == HANDS_OFF else off(p, v)
        said = []
        check(run(m, d + "/o", "x", 22.0, ["steps"], said.append) == 1 and m.restored()
              and "did not let go" in said[0], "a sensor that goes off when the fan is taken stops the run")

        m = Model()
        m.d["/sys/class/thermal/thermal_zone1/available_policies"] = "step_wise"
        m.first = dict(m.d)
        check(run(m, d + "/p", "x", 22.0, ["steps"], quiet) == 1 and m.restored(),
              "a Linux without that policy is refused")

        class Stuck:
            def __init__(self, tries):
                self.tries = tries

            def kill(self):
                self.tries -= 1

            def join(self, timeout):
                assert timeout <= STOP_LOAD_S

            def is_alive(self):
                return self.tries > 0
        for tries, want, what in ((99, 3, "a load that never ends is reported, with the fan given back"),
                                  (2, 1, "a load that ends once Linux is back is not reported as left running")):
            m = Model()
            m.workers = [Stuck(tries)]
            m.load = lambda on, m=m: Linux.load(m, False)
            check(run(m, d + "/q%d" % tries, "x", 22.0, ["steps"], quiet) == want and m.restored(), what)

        def linux_model(**k):
            m = Model(**k)
            m.linux = True
            return m
        m = linux_model()
        m.d["/sys/class/thermal/cooling_device0/cur_state"] = m.d["/sys/class/hwmon/hwmon0/pwm1"] = "0"
        check(cycles(m, d + "/r", "x", 22.0, quiet) == 0 and not m.on, "the rounds with Linux in charge end well, with the load off")
        check(m.writes == 0, "they write no setting")
        text = report(d + "/r")
        check("in 6 of 6 rounds" in text and text.count(": good") == 2 and "NEVER" not in text, "every round is reported on and off")
        check(cycles(linux_model(), d + "/r", "other", 22.0, quiet) == 1 and report(d + "/r") == text, "an earlier result is never written over")

        m = linux_model()
        m.stays = True
        cycles(m, d + "/s", "x", 22.0, quiet)
        check("in 0 of 6 rounds: NOT ALL" in report(d + "/s"), "a fan that Linux never turns off is reported")

        m = linux_model()
        m.follow = lambda step: 102
        cycles(m, d + "/t", "x", 22.0, quiet)
        check("in a row: NOT GOOD" in report(d + "/t"), "a fan that does not do what Linux asks is reported")

        m = linux_model()
        plain_read = m.read
        m.read = lambda p: "2000" if p.endswith("fan1_input") else plain_read(p)
        cycles(m, d + "/u", "x", 22.0, quiet)
        text = report(d + "/u")
        check("turning for at most" in text and text.endswith("NOT GOOD"), "a fan that turns with its drive at 0 is reported")

        m = linux_model()
        m.d["/sys/class/thermal/thermal_zone1/policy"] = HANDS_OFF
        check(cycles(m, d + "/v", "x", 22.0, quiet) == 1 and not os.path.exists(d + "/v"), "the rounds refuse a fan that Linux does not have")

        m = linux_model(cooling=3.0)
        check(cycles(m, d + "/w", "x", 22.0, quiet) == 1 and not m.on, "too hot ends the load in the rounds too")

        m = linux_model()
        m.storm = True
        check(cycles(m, d + "/x", "x", 22.0, quiet) == 1 and not m.on, "a flood of alarms ends the rounds")

        m = Model(ambient=22.0)
        slow = m.sleep

        def drifting(s):
            m.ambient += 0.0035 * s
            slow(s)
        m.sleep = drifting
        run(m, d + "/g", "x", 22.0, ["steps"], quiet)
        gap = report(d + "/g").split("steps differ by ")[1]
        check(float(gap.split()[0]) > 1, "a room that warms shows between the two 40% steps")
    print("fancooltest selftest: %d failed" % len(bad))
    return 1 if bad else 0


def leave(board, code):
    if board.workers:           # an ordinary exit would wait for them for ever
        sys.stdout.flush()
        os._exit(code)
    return code


def main():
    if "--selftest" in sys.argv[1:]:
        return selftest()
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("run", "cycles"):
        r = sub.add_parser(name)
        r.add_argument("--image", required=True, help="the firmware on the microcontroller, such as 0.6.15")
        r.add_argument("--room", type=float, required=True, help="the room's temperature now, in C")
        r.add_argument("--out", required=True)
        if name == "run":
            r.add_argument("--phases", default="starts,steps")
    sub.add_parser("restore")
    sub.add_parser("check")
    p = sub.add_parser("report")
    p.add_argument("dir")
    p.add_argument("--room-end", type=float)
    a = ap.parse_args()
    if a.cmd == "report":
        print(report(a.dir, a.room_end))
        return 0

    def stop(*_):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGHUP, stop)
    if a.cmd == "cycles":
        board = Linux()
        code = cycles(board, a.out, a.image, a.room)
        if os.path.exists(os.path.join(a.out, "cycles.csv")):
            print(report(a.out), flush=True)
        return leave(board, code)
    if os.geteuid() != 0:
        ap.error("this needs root: run it with sudo")
    if a.cmd == "restore":
        failed = Board(Linux()).give_back()
        print("\n".join(failed) or "Linux is in charge of the fan again")
        return 3 if failed else 0
    if a.cmd == "check":
        a.phases, a.image, a.room, a.out = "check", "check", 0.0, tempfile.mkdtemp(prefix="fancheck")
    phases = a.phases.split(",")
    if a.cmd == "run" and set(phases) - {"starts", "steps"}:
        ap.error("--phases takes starts and steps")
    board = Linux()
    code = run(board, a.out, a.image, a.room, phases, ask=input if sys.stdin.isatty() else None)
    return leave(board, code)


if __name__ == "__main__":
    sys.exit(main())

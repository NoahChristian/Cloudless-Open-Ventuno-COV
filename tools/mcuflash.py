#!/usr/bin/env python3
"""Write the Ventuno Q microcontroller from Linux: signed, read back, health-gated, kept or reverted.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

Run ON the board, beside tools/mcuimg.py and tools/bridgebench.py:

    python3 mcuflash.py flash IMAGE.covimg     verify, write, read back, health gate, keep or revert
    python3 mcuflash.py revert                 write the saved rollback image back
    python3 mcuflash.py status                 what this tool believes is on the chip
    python3 mcuflash.py resync                 the boot-time check: identity first, reset only if silent
    python3 mcuflash.py boot0                  drive line 47 across a reset, report where the part started

Phase 2 in docs/PLAN.md. The chip is reached the way the stock image
reaches it: /opt/openocd/bin/openocd with /opt/openocd/openocd_gpiod.cfg,
Serial Wire Debug (SWD) on GPIO chip 2 lines 70 and 71, reset on line 78.
User `arduino` can run it (group `gpiod`), so no root is needed.

flash, in order, each step able to stop the run:

  1. verify the .covimg against the public key (tools/mcuimg.py). A
     refusal here touches nothing: exit 2.
  2. one OpenOCD session checks the bootloader on the chip against the
     shipped image and reads the sketch header; a bootloader that differs
     stops the run before any write: exit 2.
  3. the sketch now on the chip is read out and saved as the rollback.
  4. the new image is written to the sketch region only, 0x08100000.
  5. a separate OpenOCD session reads the region back, and its SHA-256 is
     compared here with the image's: the independent read-back.
  6. the health gate: the manifest's method is called through the router
     with a random payload until the MCU echoes it, or the time runs out.
  7. kept (exit 0), or the rollback written back and read back (exit 1).
     A revert that itself fails is exit 3, and says so.

Linux is never restarted: each run prints the kernel's boot_id and uptime
before and after, so an unbroken session is shown, not assumed.

THIS PROJECT'S OWN IMAGE (target ventunoq-mcu-app, Phase 3) goes at
0x08000000 in place of Arduino's bootloader, so steps 2 to 6 differ:

  2. no bootloader is required. The arduino-router units must be stopped
     instead, because the router opens /dev/ttyACM0 by name and the own
     image presents that port; a running router stops the run: exit 2.
  3. the rollback is read from 0x08000000, covering the larger of what is
     there now and the new image, rounded up to the 8 KiB erase sector, so
     every byte the write can erase is saved first.
  6. the health gate asks whoami over the image's own USB port
     (cov.mcuwhoami, from the package in python/) and requires the
     manifest's appid token.

Reverting an own image puts Arduino's bootloader back; the factory sketch
at 0x08100000 was never touched, because an own image must end below it.

State lives in ~/.local/state/cov-mcu: rollback.bin with rollback.json,
and current.json, which records what was last written and its health
method. See docs/notes/mcu/flash.md.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
# In a checkout the package is beside tools/; copied to the board alone,
# this uses the installed one.
if os.path.isdir(os.path.join(os.path.dirname(HERE), "python", "cov")):
    sys.path.insert(0, os.path.join(os.path.dirname(HERE), "python"))
import mcuimg  # noqa: E402

OPENOCD = "/opt/openocd/bin/openocd"
ADAPTER = "/opt/openocd/openocd_gpiod.cfg"
CORE_GLOB = "/home/arduino/.arduino15/packages/arduino/hardware/zephyr"
BOOTLOADER_NAME = "firmwares/zephyr-arduino_ventuno_q_stm32h5f5xx.elf"
STATE = os.path.expanduser("~/.local/state/cov-mcu")
ROUTER_SOCKET = "/var/run/arduino-router.sock"
GPIOCHIP = "2"
RESET_LINE = 78
BOOT0_LINE = 47

SECTOR = 8192
# Stopped while an own image is on the chip; see docs/notes/mcu/flash.md.
ROUTER_UNITS = ["arduino-router-serial.path", "arduino-app-cli",
                "arduino-router-serial", "arduino-router"]

# HALTED AT THE RESET VECTOR, before any image code runs. An image that
# turns on the memory protection unit marks SRAM non-executable, and
# OpenOCD's flash routine runs from SRAM: with `reset` then `halt`, this
# project's own image ran first and every later write timed out
# (2026-12-18, docs/MEASURED.md).
CONNECT = ["reset_config srst_only srst_nogate srst_push_pull connect_assert_srst",
           "init", "reset halt"]
# The stock upload's last steps, as recorded in docs/PROVENANCE.md: reset,
# then the write to 0x40036400 that lets the sketch start.
RESTART = ["reset", "sleep 100", "mww 0x40036400 0xCAFFEEEE"]


def say(*parts):
    print(" ".join(str(p) for p in parts), flush=True)


def session():
    with open("/proc/sys/kernel/random/boot_id") as f:
        boot_id = f.read().strip()
    with open("/proc/uptime") as f:
        uptime = float(f.read().split()[0])
    return boot_id, uptime


def shipped_bootloader():
    """The bootloader image of the core the board ships; exactly one."""
    found = []
    if os.path.isdir(CORE_GLOB):
        for v in sorted(os.listdir(CORE_GLOB)):
            p = os.path.join(CORE_GLOB, v, BOOTLOADER_NAME)
            if os.path.isfile(p):
                found.append(p)
    if len(found) != 1:
        raise SystemExit("mcuflash: expected one shipped bootloader under %s, found %d"
                         % (CORE_GLOB, len(found)))
    return found[0]


def ocd(work, name, lines):
    """Run one OpenOCD session; return its log. Lines are Tcl commands."""
    script = os.path.join(work, name + ".cfg")
    with open(script, "w") as f:
        f.write("\n".join(lines + ["shutdown"]) + "\n")
    p = subprocess.run([OPENOCD, "-f", ADAPTER, "-f", script],
                       capture_output=True, text=True, timeout=600)
    log = p.stdout + p.stderr
    with open(os.path.join(work, name + ".log"), "w") as f:
        f.write(log)
    return p.returncode, log


def marker(log, text):
    return ("COV " + text) in log


def inspect_chip(work, bootloader):
    """Check the bootloader and read the sketch header, in one session."""
    head = os.path.join(work, "head.bin")
    rc, log = ocd(work, "inspect", CONNECT + [
        "if {[catch {flash verify_image %s}] != 0} { echo \"COV BOOTLOADER DIFFERS\" } "
        "else { echo \"COV BOOTLOADER OK\" }" % bootloader,
        "dump_image %s 0x%08x 16" % (head, mcuimg.SKETCH_ADDR),
        "echo \"COV INSPECTED\""] + RESTART)
    if not marker(log, "INSPECTED") or not os.path.isfile(head):
        raise SystemExit("mcuflash: could not reach the MCU over SWD (see %s/inspect.log)" % work)
    with open(head, "rb") as f:
        h = f.read()
    return marker(log, "BOOTLOADER OK"), mcuimg.sketch_length(h + b"\0" * 16)


def read_region(work, name, length, addr=mcuimg.SKETCH_ADDR):
    out = os.path.join(work, name + ".bin")
    rc, log = ocd(work, name, CONNECT + [
        "dump_image %s 0x%08x %d" % (out, addr, length),
        "echo \"COV READ\""] + RESTART)
    if not marker(log, "READ") or not os.path.isfile(out):
        return None
    with open(out, "rb") as f:
        data = f.read()
    return data if len(data) == length else None


def write_region(work, name, image, addr=mcuimg.SKETCH_ADDR):
    path = os.path.join(work, name + ".img")
    with open(path, "wb") as f:
        f.write(image)
    rc, log = ocd(work, name, CONNECT + [
        "flash write_image erase %s 0x%08x bin" % (path, addr),
        "echo \"COV WRITTEN\""])
    return marker(log, "WRITTEN")


def write_and_read_back(work, tag, image, addr=mcuimg.SKETCH_ADDR):
    """Write, then read back in a separate session. True if they match."""
    if not write_region(work, "write-" + tag, image, addr):
        say("  write: OpenOCD did not report the write; see", work)
        return False
    back = read_region(work, "readback-" + tag, len(image), addr)
    want = hashlib.sha256(image).hexdigest()
    got = hashlib.sha256(back).hexdigest() if back is not None else None
    say("  read back:", "sha256", got, "MATCHES" if got == want else "DIFFERS from %s" % want)
    return got == want


def routers_active():
    """The router units that are running now. An own image needs none."""
    up = []
    for u in ROUTER_UNITS:
        p = subprocess.run(["systemctl", "is-active", "--quiet", u])
        if p.returncode == 0:
            up.append(u)
    return up


def shipped_bootloader_size(bootloader_elf):
    """How far Arduino's bootloader reaches from 0x08000000: the size of the
    .bin shipped beside its .elf. The rollback of an own-image write must
    cover it, or a revert would leave part of the bootloader erased."""
    b = os.path.splitext(bootloader_elf)[0] + ".bin"
    return os.path.getsize(b) if os.path.isfile(b) else None


def round_up(n, to=SECTOR):
    return (n + to - 1) // to * to


def whoami_health(token, timeout):
    """Ask whoami on the own image's USB port until it answers with `token`."""
    from cov import mcuwhoami
    deadline = time.monotonic() + timeout
    last = "no attempt"
    while time.monotonic() < deadline:
        ports = mcuwhoami.find_port()
        if len(ports) != 1:
            last = "no single port with USB ID %s:%s (%r)" % (mcuwhoami.VID, mcuwhoami.PID, ports)
        else:
            try:
                p = mcuwhoami.Port(ports[0])
                try:
                    got = p.ask(1, 2.0)
                finally:
                    p.close()
                if got is None:
                    last = "no reply on %s" % ports[0]
                else:
                    why = mcuwhoami.check(got[0], got[1], token)
                    if why is None:
                        return True, "whoami answered with %s after %.1f s" % (
                            token, timeout - (deadline - time.monotonic()))
                    last = why
            except OSError as e:
                last = str(e) or type(e).__name__
        time.sleep(0.5)
    return False, "no good whoami in %.0f s; last: %s" % (timeout, last)


def health(method, timeout):
    """The health gate: whoami:<token> for an own image, else a Bridge method
    called with a random payload until it is echoed."""
    if method.startswith("whoami:"):
        return whoami_health(method[len("whoami:"):], timeout)
    import bridgebench
    deadline = time.monotonic() + timeout
    last = "no attempt"
    while time.monotonic() < deadline:
        try:
            c = bridgebench.Conn(ROUTER_SOCKET, 2.0)
            try:
                nonce = os.urandom(16)
                err, result = c.call(method, [nonce])
            finally:
                c.close()
            if err is None and result == nonce:
                return True, "echoed after %.1f s" % (timeout - (deadline - time.monotonic()))
            last = "error %r" % (err,) if err is not None else "wrong payload back"
        except (OSError, ConnectionError) as e:
            last = str(e) or type(e).__name__
        time.sleep(0.5)
    return False, "no echo in %.0f s; last: %s" % (timeout, last)


def load_json(name):
    try:
        with open(os.path.join(STATE, name)) as f:
            return json.load(f)
    except FileNotFoundError:
        return None


def save_json(name, obj):
    os.makedirs(STATE, exist_ok=True)
    tmp = os.path.join(STATE, name + ".tmp")
    with open(tmp, "w") as f:
        json.dump(obj, f, indent=1, sort_keys=True)
    os.replace(tmp, os.path.join(STATE, name))


def cmd_flash(a):
    boot_id, up0 = session()
    say("mcuflash: boot_id", boot_id, "uptime_s %.1f" % up0)
    with open(a.image, "rb") as f:
        blob = f.read()
    try:
        m, image = mcuimg.verify(blob, mcuimg.load_public(a.pub))
    except mcuimg.Refusal as e:
        say("REFUSED", e.code, "-", e, "(nothing touched)")
        return 2
    say("  signature good:", m["name"], "%d bytes" % m["size"], "sha256", m["sha256"],
        "health", m["health"], "target", m["target"])
    if m["target"] == mcuimg.APP_TARGET:
        rc, result = flash_app(a, m, image, up0)
        boot_id2, up1 = session()
        say(result)
        say("mcuflash: boot_id", boot_id2, "uptime_s %.1f" % up1,
            "- Linux session unbroken" if boot_id2 == boot_id and up1 > up0
            else "- LINUX RESTARTED DURING THE RUN")
        return rc

    work = tempfile.mkdtemp(prefix="cov-mcu-", dir="/dev/shm")
    try:
        ok, cur_len = inspect_chip(work, a.bootloader or shipped_bootloader())
        if not ok:
            say("REFUSED bootloader-differs - the chip's bootloader is not the shipped one (nothing written)")
            return 2
        say("  bootloader matches the shipped image")
        if cur_len is None or cur_len > mcuimg.REGION_SIZE:
            say("REFUSED no-rollback - the sketch region holds no readable sketch header, "
                "so there is nothing to revert to (nothing written)")
            return 2
        rollback = read_region(work, "rollback", cur_len)
        if rollback is None:
            say("REFUSED no-rollback - the current sketch could not be read out (nothing written)")
            return 2
        prev = load_json("current.json") or {}
        rb_sha = hashlib.sha256(rollback).hexdigest()
        rb_health = prev.get("health") if prev.get("sha256") == rb_sha else None
        os.makedirs(STATE, exist_ok=True)
        with open(os.path.join(STATE, "rollback.bin"), "wb") as f:
            f.write(rollback)
        save_json("rollback.json", {"sha256": rb_sha, "size": len(rollback),
                                    "address": mcuimg.SKETCH_ADDR,
                                    "name": prev.get("name") if rb_health else "read from the chip",
                                    "health": rb_health, "saved_uptime_s": up0})
        say("  rollback saved: %d bytes, sha256 %s, health %s" % (len(rollback), rb_sha, rb_health))

        good = write_and_read_back(work, "new", image)
        if good and m["health"]:
            healthy, why = health(m["health"], a.health_timeout)
            say("  health:", m["health"], "-", why)
        else:
            healthy = good
            if good:
                say("  health: none named in the manifest; the read-back is the gate")
        if healthy:
            save_json("current.json", {"sha256": m["sha256"], "size": m["size"], "name": m["name"],
                                       "health": m["health"], "target": m["target"]})
            result, rc = "KEPT", 0
        else:
            say("  reverting to the rollback")
            if write_and_read_back(work, "revert", rollback):
                if rb_health:
                    h_ok, why = health(rb_health, a.health_timeout)
                    say("  rollback health:", rb_health, "-", why)
                save_json("current.json", {"sha256": rb_sha, "size": len(rollback),
                                           "name": "rollback", "health": rb_health})
                result, rc = "REVERTED", 1
            else:
                result, rc = "REVERT FAILED - the chip holds neither image; run `mcuflash.py revert`", 3
    finally:
        if a.keep_logs:
            say("  logs kept in", work)
        else:
            shutil.rmtree(work, ignore_errors=True)
    boot_id2, up1 = session()
    say(result)
    say("mcuflash: boot_id", boot_id2, "uptime_s %.1f" % up1,
        "- Linux session unbroken" if boot_id2 == boot_id and up1 > up0
        else "- LINUX RESTARTED DURING THE RUN")
    return rc


def flash_app(a, m, image, up0):
    """Steps 2 to 7 for an own image at 0x08000000. Returns (rc, result)."""
    up = routers_active()
    if up:
        return 2, ("REFUSED router-running - %s still running; the router opens the own "
                   "image's port. Stop them first: sudo systemctl disable --now %s "
                   "(nothing written)" % (", ".join(up), " ".join(ROUTER_UNITS)))
    addr = mcuimg.APP_ADDR
    prev = load_json("current.json") or {}
    if prev.get("target") == mcuimg.APP_TARGET and prev.get("size"):
        occupant, occ_health = prev["size"], prev.get("health")
        say("  on the chip now: own image %s, %d bytes" % (prev.get("name"), occupant))
    else:
        occupant = shipped_bootloader_size(a.bootloader or shipped_bootloader())
        occ_health = None
        if occupant is None:
            return 2, "REFUSED no-rollback - cannot tell how far the bootloader reaches (nothing written)"
        say("  on the chip now: Arduino's bootloader, reaching %d bytes" % occupant)
    length = round_up(max(occupant, len(image)))
    if length > mcuimg.APP_REGION:
        return 2, "REFUSED no-rollback - the rollback would reach the sketch region (nothing written)"

    work = tempfile.mkdtemp(prefix="cov-mcu-", dir="/dev/shm")
    try:
        rollback = read_region(work, "rollback", length, addr)
        if rollback is None:
            return 2, "REFUSED no-rollback - 0x%08x could not be read out (nothing written)" % addr
        rb_sha = hashlib.sha256(rollback).hexdigest()
        os.makedirs(STATE, exist_ok=True)
        with open(os.path.join(STATE, "rollback.bin"), "wb") as f:
            f.write(rollback)
        save_json("rollback.json", {
            "sha256": rb_sha, "size": len(rollback), "address": addr,
            "target": prev.get("target") if occ_health else None,
            "name": prev.get("name") if occ_health else "Arduino's bootloader, read from the chip",
            "health": occ_health, "saved_uptime_s": up0})
        say("  rollback saved: %d bytes from 0x%08x, sha256 %s" % (len(rollback), addr, rb_sha))

        # Pad to the saved length with erased flash, so the write leaves
        # nothing of the old occupant behind the new image.
        padded = image + b"\xff" * (length - len(image))
        good = write_and_read_back(work, "new", padded, addr)
        healthy = good
        if good and m["health"]:
            healthy, why = health(m["health"], a.health_timeout)
            say("  health:", m["health"], "-", why)
        if healthy:
            save_json("current.json", {"sha256": m["sha256"], "size": m["size"], "name": m["name"],
                                       "health": m["health"], "target": m["target"]})
            return 0, "KEPT"
        say("  reverting to the rollback")
        if not write_and_read_back(work, "revert", rollback, addr):
            return 3, "REVERT FAILED - the chip holds neither image; run `mcuflash.py revert`"
        if occ_health:
            h_ok, why = health(occ_health, a.health_timeout)
            say("  rollback health:", occ_health, "-", why)
        else:
            say("  rollback health: not checked - Arduino's bootloader answers through the "
                "router, which is stopped; the read-back is the evidence")
        save_json("current.json", {"sha256": rb_sha, "size": len(rollback), "name": "rollback",
                                   "health": occ_health, "target": prev.get("target") if occ_health else None})
        return 1, "REVERTED"
    finally:
        if a.keep_logs:
            say("  logs kept in", work)
        else:
            shutil.rmtree(work, ignore_errors=True)


def cmd_revert(a):
    path = os.path.join(STATE, "rollback.bin")
    meta = load_json("rollback.json")
    if not os.path.isfile(path) or not meta:
        say("mcuflash: no rollback saved in", STATE)
        return 2
    with open(path, "rb") as f:
        rollback = f.read()
    if hashlib.sha256(rollback).hexdigest() != meta["sha256"]:
        say("mcuflash: rollback.bin does not match rollback.json; not writing it")
        return 2
    addr = meta.get("address", mcuimg.SKETCH_ADDR)
    work = tempfile.mkdtemp(prefix="cov-mcu-", dir="/dev/shm")
    try:
        if addr == mcuimg.SKETCH_ADDR:
            # A sketch runs under Arduino's bootloader; check it is there.
            ok, _ = inspect_chip(work, a.bootloader or shipped_bootloader())
            if not ok:
                say("REFUSED bootloader-differs (nothing written)")
                return 2
        if not write_and_read_back(work, "revert", rollback, addr):
            return 3
    finally:
        shutil.rmtree(work, ignore_errors=True)
    save_json("current.json", {"sha256": meta["sha256"], "size": meta["size"],
                               "name": "rollback", "health": meta.get("health"),
                               "target": meta.get("target")})
    say("REVERTED to", meta["sha256"])
    return 0


def cmd_status(a):
    for name in ("current.json", "rollback.json"):
        say(name, json.dumps(load_json(name), sort_keys=True))
    return 0


def gpioset(line, value):
    """Set one line on chip 2 the way the stock router unit does."""
    v = subprocess.run(["gpioset", "--version"], capture_output=True, text=True).stdout
    if re.search(r"v1\.", v):
        argv = ["gpioset", GPIOCHIP, "%d=%d" % (line, value)]
    else:
        argv = ["gpioset", "-c" + GPIOCHIP, "-t0", "%d=%d" % (line, value)]
    subprocess.run(argv, check=True)


def pulse_reset(boot0=0):
    """Reset the MCU with BOOT0 driven to BOOT0 first. With the router
    disabled nothing else drives it, and a floating BOOT0 started ST's
    bootloader instead of the flash. See docs/notes/mcu/flash.md, "BOOT0"."""
    gpioset(BOOT0_LINE, boot0)
    gpioset(RESET_LINE, 0)
    time.sleep(0.1)
    gpioset(RESET_LINE, 1)


def cmd_resync(a):
    """Identity first; reset only if silent; at most three resets."""
    # Every boot, before anything else: the router's start-up used to drive
    # BOOT0 low, and with the router disabled this is what does it.
    gpioset(BOOT0_LINE, 0)
    say("resync: line %d (BOOT0) driven low" % BOOT0_LINE)
    cur = load_json("current.json") or {}
    method = cur.get("health")
    if not method:
        say("resync: no health method recorded for the image on the chip; nothing to check")
        return 0
    ok, why = health(method, a.health_timeout)
    say("resync: check 0:", method, "-", why)
    for attempt in range(1, 4):
        if ok:
            say("resync: in step after %d reset(s)" % (attempt - 1))
            return 0
        say("resync: silent; reset", attempt, "of 3")
        pulse_reset()
        ok, why = health(method, a.health_timeout)
        say("resync: check %d:" % attempt, method, "-", why)
    if ok:
        say("resync: in step after 3 resets")
        return 0
    say("resync: STILL SILENT after 3 resets; leaving the MCU as it is")
    return 1


def cmd_boot0(a):
    """Where does the part start with line 47 (BOOT0) high, and with it low?"""
    # Reset by the reset line alone, so the part starts the way it would
    # with no debugger attached, then see which USB device it presents:
    # this project's sketch loader is 1209:ca01, and ST's bootloader in
    # system memory is 0483:df11. Attaching over SWD without a reset never
    # read the program counter (2026-12-18), so the USB identity is the
    # evidence.
    work = tempfile.mkdtemp(prefix="cov-mcu-", dir="/dev/shm")
    results = {}
    try:
        for level in (0, 1, 0):
            pulse_reset(boot0=level)
            time.sleep(3)
            usb = subprocess.run(["lsusb"], capture_output=True, text=True).stdout
            seen = [l.split("ID ", 1)[1] for l in usb.splitlines()
                    if re.search(r"ID (1209:ca01|0483:)", l)]
            say("boot0: line %d = %d, after a reset the MCU presents: %s"
                % (BOOT0_LINE, level, "; ".join(seen) or "no USB device"))
            results.setdefault(level, []).append(seen[0] if len(seen) == 1 else None)
        gpioset(BOOT0_LINE, 0)
        ocd(work, "boot0-restart", CONNECT + RESTART)
    finally:
        gpioset(BOOT0_LINE, 0)
        if a.keep_logs:
            say("boot0: logs kept in", work)
        else:
            shutil.rmtree(work, ignore_errors=True)
    say("boot0: line 47 left low and the MCU restarted")
    # A probe that saw nothing has shown nothing: that is a failure, and so
    # is a level that did not give the same device both times it was set.
    if not all(d for ds in results.values() for d in ds):
        return 1
    return 0 if len(set(results[0])) == 1 and results[0][0] != results[1][0] else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--pub", default=os.path.join(HERE, "mcu-sketch-p256.pub.pem")
                    if os.path.isfile(os.path.join(HERE, "mcu-sketch-p256.pub.pem"))
                    else mcuimg.DEFAULT_PUB)
    ap.add_argument("--bootloader", help="the bootloader image to require (default: the shipped one)")
    ap.add_argument("--health-timeout", type=float, default=20.0)
    ap.add_argument("--keep-logs", action="store_true")
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("flash")
    f.add_argument("image")
    for name in ("revert", "status", "resync", "boot0"):
        sub.add_parser(name)
    a = ap.parse_args()
    return {"flash": cmd_flash, "revert": cmd_revert, "status": cmd_status,
            "resync": cmd_resync, "boot0": cmd_boot0}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())

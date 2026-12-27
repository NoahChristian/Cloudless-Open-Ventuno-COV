#!/usr/bin/env python3
"""Raw image of a board's storage over adb, verified at both ends.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/boardbackup.py --out DIR                  boot0, boot1, whole eMMC
    python tools/boardbackup.py --out DIR --device mmcblk0boot0
    python tools/boardbackup.py --out DIR --dry-run        print, touch nothing

The Phase 1 backup in `docs/PLAN.md`. Each block device is read with `dd` on
the board, compressed there with `zstd`, and streamed over `adb exec-out`,
which passes bytes unchanged. The result is `<device>.img.zst`, with the
SHA-256 of the raw image beside it as `<device>.img.sha256`.

Compressed because adb is the slowest stage: on the Ventuno Q on 2026-12-17
it carried 7.4 MB/s of plain zeros while the eMMC read at 220 MB/s, so a raw
59.3 GB image would take over two hours. Space that reads as zeros
compresses to almost nothing; how much of a board's does is visible in the
manifest, which records the compressed size beside the raw one.

The SHA-256 of the raw bytes is computed on the board before compression
(`tee` into `sha256sum`), on this machine by decompressing as the bytes
arrive, and again by decompressing the finished file from disk. All three
must agree, the byte count must equal the size the kernel reports, and the
compressed stream must reach its end mark, or the device is marked FAILED
and the run exits 1.

What the hashes prove: the bytes `dd` read on the board are the bytes on this
disk. They do not prove the image is consistent. A partition mounted
read-write keeps changing while it is read, so its image is what a power cut
at that moment would have left. The services named by `--quiesce` are stopped
for the duration and restarted afterwards, and `sync` runs first, to keep
that window small; the record of the run must say it was taken live.

Root comes from `sudo`. With `BOARD_SUDO_PASSWORD` set in the environment the
password is passed with `sudo -S`; without it, `sudo -n`, which works only
with a NOPASSWD rule. The password is never written to the output folder.
"""
import argparse
import hashlib
import json
import os
import shlex
import subprocess
import sys
import time

from compression import zstd  # Python 3.14 and newer

CHUNK = 4 * 1024 * 1024
DEFAULT_DEVICES = ["mmcblk0boot0", "mmcblk0boot1", "mmcblk0"]
DEFAULT_QUIESCE = ["arduino-app-cli", "arduino-router-serial", "arduino-router"]
REMOTE_SHA = "/dev/shm/boardbackup.sha256"
REMOTE_ERR = "/dev/shm/boardbackup.err"


class Board:
    def __init__(self, adb, serial, dry_run):
        self.base = [adb] + (["-s", serial] if serial else [])
        self.dry_run = dry_run
        pw = os.environ.get("BOARD_SUDO_PASSWORD")
        if pw:
            self.sudo = "echo %s | sudo -S -p ''" % shlex.quote(pw)
        else:
            self.sudo = "sudo -n"

    def root_cmd(self, script):
        return "%s bash -c %s" % (self.sudo, shlex.quote(script))

    def shell(self, script, root=False):
        cmd = self.root_cmd(script) if root else script
        if self.dry_run:
            print("  would run: %s" % redact(cmd))
            return ""
        out = subprocess.run(self.base + ["exec-out", cmd],
                             capture_output=True, check=False)
        return out.stdout.decode("utf-8", "replace")

    def stream(self, script):
        return subprocess.Popen(self.base + ["exec-out", self.root_cmd(script)],
                                stdout=subprocess.PIPE)


def redact(cmd):
    pw = os.environ.get("BOARD_SUDO_PASSWORD")
    return cmd.replace(shlex.quote(pw), "'***'") if pw else cmd


def file_sha256(path):
    """The hash of the image a .zst file decompresses to."""
    h = hashlib.sha256()
    with zstd.open(path, "rb") as f:
        while True:
            b = f.read(CHUNK)
            if not b:
                return h.hexdigest()
            h.update(b)


def image_device(board, dev, out_dir):
    size_txt = board.shell("cat /sys/class/block/%s/size" % dev).strip()
    if board.dry_run:
        size_txt = "0"
    if not size_txt.isdigit():
        return {"device": dev, "ok": False, "error": "no size for /dev/%s" % dev}
    expected = int(size_txt) * 512
    script = ("rm -f {sha} {sha}.tmp {err}; "
              "dd if=/dev/{dev} bs=4M status=none 2>{err} "
              "| tee >(sha256sum > {sha}.tmp && mv {sha}.tmp {sha}) "
              "| zstd -q -T0 -3 -c"
              ).format(dev=dev, sha=REMOTE_SHA, err=REMOTE_ERR)
    path = os.path.join(out_dir, dev + ".img.zst")
    print("%s: %d bytes -> %s" % (dev, expected, path))
    if board.dry_run:
        print("  would stream: %s" % redact(board.root_cmd(script)))
        return {"device": dev, "ok": True, "dry_run": True}

    h = hashlib.sha256()
    dec = zstd.ZstdDecompressor()
    got = 0
    wire = 0
    t0 = time.monotonic()
    last = t0
    proc = board.stream(script)
    with open(path, "wb") as f:
        while True:
            b = proc.stdout.read(CHUNK)
            if not b:
                break
            f.write(b)
            wire += len(b)
            # Bounded steps: a run of zeros expands by thousands of times,
            # and one unbounded call on a 4 MiB chunk of it ran this machine
            # out of memory on 2026-12-17.
            raw = dec.decompress(b, max_length=CHUNK)
            while True:
                h.update(raw)
                got += len(raw)
                if dec.eof or dec.needs_input:
                    break
                raw = dec.decompress(b"", max_length=CHUNK)
            now = time.monotonic()
            if now - last >= 30:
                print("  %5.1f%%  %.1f MB/s of image, %.1f MB/s on the wire"
                      % (100.0 * got / max(expected, 1),
                         got / (now - t0) / 1e6, wire / (now - t0) / 1e6),
                      flush=True)
                last = now
    proc.wait()
    seconds = time.monotonic() - t0
    pc_sha = h.hexdigest()

    board_sha = ""
    for _ in range(120):
        board_sha = board.shell("cat %s 2>/dev/null" % REMOTE_SHA, root=True).split()
        board_sha = board_sha[0] if board_sha else ""
        if board_sha:
            break
        time.sleep(1)
    dd_err = board.shell("cat %s 2>/dev/null" % REMOTE_ERR, root=True).strip()
    disk_sha = file_sha256(path)

    problems = []
    if got != expected:
        problems.append("byte count %d, kernel says %d" % (got, expected))
    if not board_sha:
        problems.append("no hash from the board")
    elif board_sha != pc_sha:
        problems.append("board hash differs from the stream hash")
    if disk_sha != pc_sha:
        problems.append("read-back hash differs from the stream hash")
    if not dec.eof:
        problems.append("the compressed stream stopped before its end mark")
    if dd_err:
        problems.append("dd stderr: %s" % dd_err)
    if proc.returncode != 0:
        problems.append("adb exited %d" % proc.returncode)

    with open(os.path.join(out_dir, dev + ".img.sha256"), "w", newline="\n") as f:
        f.write("%s  %s.img\n" % (pc_sha, dev))
    result = {"device": dev, "ok": not problems, "bytes": got,
              "compressed_bytes": wire,
              "expected_bytes": expected, "seconds": round(seconds, 1),
              "mb_per_s": round(got / seconds / 1e6, 1) if seconds else None,
              "sha256_board": board_sha, "sha256_stream": pc_sha,
              "sha256_readback": disk_sha, "problems": problems}
    print("  %s  %s" % ("ok    " if result["ok"] else "FAILED", pc_sha))
    for p in problems:
        print("  " + p)
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", required=True, help="folder for the images, outside the repo")
    ap.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    ap.add_argument("--serial", help="adb serial, when more than one device is attached")
    ap.add_argument("--device", action="append", help="block device name; repeatable")
    ap.add_argument("--quiesce", action="append",
                    help="service to stop during imaging; repeatable; 'none' for none")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    devices = a.device or DEFAULT_DEVICES
    quiesce = [] if a.quiesce == ["none"] else (a.quiesce or DEFAULT_QUIESCE)

    board = Board(a.adb, a.serial, a.dry_run)
    if not a.dry_run:
        whoami = board.shell("id -u", root=True).strip()
        if whoami != "0":
            print("boardbackup: no root on the board (sudo said %r); nothing imaged"
                  % whoami, file=sys.stderr)
            return 1
        os.makedirs(a.out, exist_ok=True)

    was_active = []
    for svc in quiesce:
        state = board.shell("systemctl is-active %s" % svc).strip()
        if a.dry_run or state == "active":
            was_active.append(svc)
    results = []
    started = time.strftime("%Y-%m-%dT%H:%M:%S%z")
    try:
        if was_active:
            print("stopping: %s" % " ".join(was_active))
            board.shell("systemctl stop %s" % " ".join(was_active), root=True)
        board.shell("sync", root=True)
        for dev in devices:
            try:
                r = image_device(board, dev, a.out)
            except Exception as e:  # recorded as a failure, not lost
                print("  FAILED  %s: %r" % (dev, e))
                r = {"device": dev, "ok": False, "problems": [repr(e)]}
            # A stopped service can be started again by another unit while
            # the image is taken; the record says which, per device.
            r["services_after"] = {
                svc: board.shell("systemctl is-active %s" % svc).strip()
                for svc in was_active}
            back = [s for s, st in r["services_after"].items() if st == "active"]
            if back:
                print("  running again during imaging: %s" % " ".join(back))
            results.append(r)
    finally:
        if was_active:
            print("restarting: %s" % " ".join(was_active))
            board.shell("systemctl start %s" % " ".join(was_active), root=True)
            for svc in was_active:
                state = board.shell("systemctl is-active %s" % svc).strip()
                print("  %s: %s" % (svc, state or "(dry run)"))

    if a.dry_run:
        return 0
    manifest = {"started_pc_local": started,
                "finished_pc_local": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
                "quiesced": was_active, "taken_live": True, "results": results}
    with open(os.path.join(a.out, "manifest.json"), "w", newline="\n") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    failed = [r["device"] for r in results if not r["ok"]]
    print("FAILED: %s" % " ".join(failed) if failed else "all %d verified" % len(results))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Build the `cov` package's wheel and source archive, with nothing else installed.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

pyproject.toml names this file as the build backend, so `pip install .`,
`pip wheel .` and `pip install -e .` work offline: the backend needs only
the standard library. It also runs by hand:

    python python/covwheel.py wheel [--covlink FILE] [--out DIR]
    python python/covwheel.py sdist [--out DIR]
    python python/covwheel.py --selftest

Through pip, the C reader is given as a config setting:
`pip wheel . -C covlink=build/covlink-dynamic`.

The wheel holds python/cov, the whoami specification's reference parser
copied unchanged from vendor/whoami-spec into cov/_vendor, and the license
files. Given `--covlink`, it also holds that program as cov/bin/covlink,
executable, and is tagged for 64-bit Arm Linux; without it the wheel is
pure Python. Only a dynamically linked aarch64 executable is accepted: a
static one contains glibc, licensed LGPL-2.1-or-later, and the wheel is
meant to carry this project's code alone. Every build of the same tree is
byte-identical: entries sorted, fixed timestamps, fixed permissions.
See docs/notes/python/cov.md.
"""
import base64
import hashlib
import io
import os
import re
import struct
import sys
import tarfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACKAGE = os.path.join(ROOT, "python", "cov")
WHOAMI_REF = os.path.join(ROOT, "vendor", "whoami-spec", "ref", "python", "whoami.py")
LICENSES = [("LICENSE", os.path.join(ROOT, "LICENSE")),
            ("vendor/whoami-spec/LICENSE.md",
             os.path.join(ROOT, "vendor", "whoami-spec", "LICENSE.md"))]

NAME = "cloudless-open-ventuno"
DIST = "cloudless_open_ventuno"
SUMMARY = ("Linux side of the Ventuno Q's open link to its microcontroller: "
           "transport, whoami, acquisition blocks, page proxy")
REQUIRES_PYTHON = ">=3.10"
EPOCH = (1980, 1, 1, 0, 0, 0)          # the earliest time a zip entry can hold
EM_AARCH64, PT_INTERP = 183, 3


class BuildError(Exception):
    pass


def version():
    with open(os.path.join(PACKAGE, "__init__.py"), encoding="utf-8") as f:
        m = re.search(r'^__version__ = "([0-9]+\.[0-9]+\.[0-9]+)"$', f.read(), re.M)
    if not m:
        raise BuildError("python/cov/__init__.py has no __version__")
    return m.group(1)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def package_files():
    """(path in the wheel, bytes) for the package, sorted."""
    out = []
    for name in sorted(os.listdir(PACKAGE)):
        if name.endswith(".py"):
            out.append(("cov/" + name, read(os.path.join(PACKAGE, name))))
    if not out:
        raise BuildError("no modules in python/cov")
    out.append(("cov/_vendor/__init__.py",
                b"# The whoami specification's reference parser, copied unchanged from\n"
                b"# vendor/whoami-spec/ref/python by python/covwheel.py.\n"))
    out.append(("cov/_vendor/whoami.py", read(WHOAMI_REF)))
    return out


def check_covlink(data):
    """Refuse anything but a dynamically linked aarch64 ELF executable."""
    if data[:4] != b"\x7fELF":
        raise BuildError("covlink: not an ELF file")
    if data[4] != 2 or data[5] != 1:
        raise BuildError("covlink: not 64-bit little-endian")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_machine != EM_AARCH64:
        raise BuildError("covlink: built for machine %d, not aarch64 (%d)" % (e_machine, EM_AARCH64))
    if e_type not in (2, 3):
        raise BuildError("covlink: not an executable")
    e_phoff, = struct.unpack_from("<Q", data, 32)
    e_phentsize, e_phnum = struct.unpack_from("<HH", data, 54)
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        if off + 4 > len(data):
            raise BuildError("covlink: truncated program headers")
        if struct.unpack_from("<I", data, off)[0] == PT_INTERP:
            return
    raise BuildError("covlink: statically linked; build it with "
                     "tools/covlinkbuild.py --dynamic, so the wheel carries no part of glibc")


def metadata(ver):
    lines = ["Metadata-Version: 2.1", "Name: " + NAME, "Version: " + ver,
             "Summary: " + SUMMARY, "License: MIT",
             "Classifier: License :: OSI Approved :: MIT License",
             "Classifier: Operating System :: POSIX :: Linux",
             "Requires-Python: " + REQUIRES_PYTHON]
    return ("\n".join(lines) + "\n").encode()


def record_line(path, data):
    digest = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=")
    return "%s,sha256=%s,%d" % (path, digest.decode(), len(data))


def write_wheel(out_dir, entries, ver, tag, purelib):
    """entries: (path, bytes, executable). Returns the wheel's file name."""
    info = "%s-%s.dist-info" % (DIST, ver)
    entries = list(entries)
    entries.append((info + "/METADATA", metadata(ver), False))
    entries.append((info + "/WHEEL", ("Wheel-Version: 1.0\nGenerator: covwheel %s\n"
                                      "Root-Is-Purelib: %s\nTag: %s\n"
                                      % (ver, "true" if purelib else "false", tag)).encode(), False))
    entries.append((info + "/entry_points.txt",
                    b"[console_scripts]\ncov = cov.__main__:main\n", False))
    for name, path in LICENSES:
        entries.append((info + "/licenses/" + name, read(path), False))
    entries.sort(key=lambda e: e[0])
    record = [record_line(p, d) for p, d, _ in entries] + [info + "/RECORD,,"]
    entries.append((info + "/RECORD", ("\n".join(record) + "\n").encode(), False))
    name = "%s-%s-%s.whl" % (DIST, ver, tag)
    os.makedirs(out_dir, exist_ok=True)
    with zipfile.ZipFile(os.path.join(out_dir, name), "w", zipfile.ZIP_DEFLATED) as z:
        for path, data, executable in entries:
            zi = zipfile.ZipInfo(path, EPOCH)
            zi.external_attr = (0o100755 if executable else 0o100644) << 16
            zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, data)
    return name


def wheel(out_dir, covlink=None):
    ver = version()
    entries = [(p, d, False) for p, d in package_files()]
    if covlink:
        data = read(covlink)
        check_covlink(data)
        entries.append(("cov/bin/covlink", data, True))
        return write_wheel(out_dir, entries, ver, "py3-none-linux_aarch64", False)
    return write_wheel(out_dir, entries, ver, "py3-none-any", True)


def editable(out_dir):
    """A wheel whose only content is a .pth file naming this checkout's python/."""
    ver = version()
    pth = (os.path.join(ROOT, "python") + "\n").encode()
    return write_wheel(out_dir, [(DIST + ".pth", pth, False)], ver, "py3-none-any", True)


def sdist(out_dir):
    ver = version()
    base = "%s-%s" % (DIST, ver)
    files = [("pyproject.toml", read(os.path.join(ROOT, "pyproject.toml"))),
             ("python/covwheel.py", read(os.path.abspath(__file__))),
             ("vendor/whoami-spec/ref/python/whoami.py", read(WHOAMI_REF)),
             ("PKG-INFO", metadata(ver))]
    files += [(name, read(path)) for name, path in LICENSES]
    files += [("python/" + p, d) for p, d in package_files() if not p.startswith("cov/_vendor/")]
    files.sort()
    name = base + ".tar.gz"
    os.makedirs(out_dir, exist_ok=True)
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.PAX_FORMAT) as t:
        for path, data in files:
            ti = tarfile.TarInfo(base + "/" + path)
            ti.size, ti.mode, ti.mtime = len(data), 0o644, 0
            ti.uid = ti.gid = 0
            ti.uname = ti.gname = ""
            t.addfile(ti, io.BytesIO(data))
    import gzip
    with open(os.path.join(out_dir, name), "wb") as f:
        with gzip.GzipFile(filename="", mode="wb", fileobj=f, mtime=0) as g:
            g.write(raw.getvalue())
    return name


# PEP 517 and PEP 660 hooks. Nothing has to be installed to build.

def get_requires_for_build_wheel(config_settings=None):
    return []


def get_requires_for_build_sdist(config_settings=None):
    return []


def get_requires_for_build_editable(config_settings=None):
    return []


def build_wheel(wheel_directory, config_settings=None, metadata_directory=None):
    covlink = (config_settings or {}).get("covlink")
    if covlink and not os.path.isabs(covlink):
        covlink = os.path.join(ROOT, covlink)
    return wheel(wheel_directory, covlink)


def build_sdist(sdist_directory, config_settings=None):
    return sdist(sdist_directory)


def build_editable(wheel_directory, config_settings=None, metadata_directory=None):
    return editable(wheel_directory)


def selftest():
    import shutil
    import subprocess
    import tempfile

    fails = []

    def check(cond, what):
        print("%s  %s" % ("ok  " if cond else "FAIL", what))
        if not cond:
            fails.append(what)

    def elf(machine, interp):
        """A minimal 64-bit little-endian ELF executable header, one program header."""
        h = bytearray(64 + 56)
        h[:6] = b"\x7fELF\x02\x01"
        struct.pack_into("<HH", h, 16, 2, machine)
        struct.pack_into("<Q", h, 32, 64)
        struct.pack_into("<HH", h, 54, 56, 1)
        struct.pack_into("<I", h, 64, PT_INTERP if interp else 1)
        return bytes(h)

    def entries_of(path):
        with zipfile.ZipFile(path) as z:
            return {i.filename: (z.read(i), i.external_attr >> 16) for i in z.infolist()}

    def record_matches(files):
        rec = [k for k in files if k.endswith(".dist-info/RECORD")]
        if len(rec) != 1:
            return False
        listed = {}
        for line in files[rec[0]][0].decode().splitlines():
            path, digest, size = line.rsplit(",", 2)
            listed[path] = (digest, size)
        for path, (data, _) in files.items():
            if path == rec[0]:
                continue
            want = record_line(path, data).split(",", 1)[1]
            if path not in listed or ",".join(listed[path]) != want:
                return False
        return set(listed) == set(files)

    tmp = tempfile.mkdtemp(prefix="covwheel-")
    try:
        ver = version()
        a = wheel(os.path.join(tmp, "a"))
        b = wheel(os.path.join(tmp, "b"))
        check(a == "%s-%s-py3-none-any.whl" % (DIST, ver), "a wheel without covlink is pure Python: " + a)
        check(read(os.path.join(tmp, "a", a)) == read(os.path.join(tmp, "b", b)),
              "two builds of the same tree are byte-identical")
        files = entries_of(os.path.join(tmp, "a", a))
        check(record_matches(files), "RECORD lists every file with its SHA-256 and size")
        check(files.get("cov/_vendor/whoami.py", (b"",))[0] == read(WHOAMI_REF),
              "the whoami parser is carried byte-identical to vendor/")
        check(b"Root-Is-Purelib: true" in files["%s-%s.dist-info/WHEEL" % (DIST, ver)][0],
              "a pure wheel installs to purelib")
        check(all(mode == 0o100644 for _, mode in files.values()), "every file is 0644")

        # Installed layout: a pure wheel unpacks as it is into site-packages.
        site = os.path.join(tmp, "site")
        with zipfile.ZipFile(os.path.join(tmp, "a", a)) as z:
            z.extractall(site)
        env = dict(os.environ, PYTHONPATH=site)
        p = subprocess.run([sys.executable, "-m", "cov", "--version"], env=env, cwd=tmp,
                           capture_output=True, text=True, stdin=subprocess.DEVNULL)
        check(p.returncode == 0 and p.stdout.strip() == "cov " + ver,
              "unpacked, `python -m cov --version` says cov %s" % ver)
        p = subprocess.run([sys.executable, "-m", "cov.mcuwhoami", "--selftest"], env=env,
                           cwd=tmp, capture_output=True, text=True, stdin=subprocess.DEVNULL)
        check(p.returncode == 0, "unpacked, cov.mcuwhoami's selftest passes on the carried parser")

        good = os.path.join(tmp, "covlink-good")
        with open(good, "wb") as f:
            f.write(elf(EM_AARCH64, True))
        c = wheel(os.path.join(tmp, "c"), good)
        files = entries_of(os.path.join(tmp, "c", c))
        check(c.endswith("-py3-none-linux_aarch64.whl"), "with covlink, tagged for aarch64 Linux")
        check(files.get("cov/bin/covlink", (b"", 0))[1] == 0o100755, "covlink is carried executable")
        check(b"Root-Is-Purelib: false" in files["%s-%s.dist-info/WHEEL" % (DIST, ver)][0],
              "a wheel with covlink installs to platlib")
        check(record_matches(files), "RECORD covers covlink too")
        for what, data in (("a static aarch64 executable", elf(EM_AARCH64, False)),
                           ("an x86-64 executable", elf(62, True)),
                           ("a file that is not ELF", b"#!/bin/sh\n")):
            bad = os.path.join(tmp, "covlink-bad")
            with open(bad, "wb") as f:
                f.write(data)
            try:
                wheel(os.path.join(tmp, "d"), bad)
                refused = False
            except BuildError:
                refused = True
            check(refused, "refused: " + what)
        check(not os.path.isdir(os.path.join(tmp, "d")) or not os.listdir(os.path.join(tmp, "d")),
              "a refused build writes no wheel")

        s = sdist(os.path.join(tmp, "s"))
        with tarfile.open(os.path.join(tmp, "s", s)) as t:
            if hasattr(tarfile, "data_filter"):
                t.extractall(os.path.join(tmp, "s", "x"), filter="data")
            else:
                t.extractall(os.path.join(tmp, "s", "x"))
        src = os.path.join(tmp, "s", "x", "%s-%s" % (DIST, ver))
        p = subprocess.run([sys.executable, os.path.join(src, "python", "covwheel.py"), "wheel",
                            "--out", os.path.join(tmp, "e")], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        check(p.returncode == 0 and read(os.path.join(tmp, "e", a)) == read(os.path.join(tmp, "a", a)),
              "the source archive builds the same wheel, byte for byte")
        e = editable(os.path.join(tmp, "f"))
        files = entries_of(os.path.join(tmp, "f", e))
        check(files.get(DIST + ".pth", (b"",))[0].decode().strip() == os.path.join(ROOT, "python"),
              "the editable wheel points at this checkout's python/")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("%d failed" % len(fails))
    return 1 if fails else 0


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("what", nargs="?", choices=("wheel", "sdist"))
    ap.add_argument("--covlink", help="a dynamically linked aarch64 covlink to carry")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "dist"))
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args(argv)
    if a.selftest:
        return selftest()
    if a.what is None:
        ap.error("wheel, sdist or --selftest")
    try:
        name = wheel(a.out, a.covlink) if a.what == "wheel" else sdist(a.out)
    except BuildError as e:
        print("covwheel: %s" % e)
        return 1
    path = os.path.join(a.out, name)
    print("%s  %s" % (hashlib.sha256(read(path)).hexdigest(), path))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

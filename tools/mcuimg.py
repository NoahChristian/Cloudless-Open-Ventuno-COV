#!/usr/bin/env python3
"""Signed images for the Ventuno Q microcontroller's sketch region.

SPDX-License-Identifier: MIT

    python tools/mcuimg.py keygen --key PRIVATE.pem --pub keys/mcu-sketch-p256.pub.pem
    python tools/mcuimg.py sign --key PRIVATE.pem --name NAME [--health METHOD] IN.bin OUT.covimg
    python tools/mcuimg.py verify [--pub PUB.pem] FILE.covimg
    python tools/mcuimg.py --selftest

Phase 2 in docs/PLAN.md: Linux writes the microcontroller unit (MCU) only
from an image signed with this project's key, Elliptic Curve Digital
Signature Algorithm (ECDSA) P-256 over SHA-256. The private key never goes
on the board; the board holds the public key from keys/ and runs verify()
from tools/mcuflash.py before anything touches the chip.

A .covimg file is, in order:

    "COVIMG1\\0"          8 bytes
    manifest length      4 bytes, big-endian
    manifest             UTF-8 JSON, keys sorted
    image length         4 bytes, big-endian
    image                the sketch, as the core builds it (.elf-zsk.bin)
    signature length     4 bytes, big-endian
    signature            DER ECDSA P-256, over every byte before its length

The manifest names the target, the address, the size, the image's SHA-256,
a name, and the health method the flasher calls after writing (or none).
Every check verify() makes is a refusal with its own code, and each one is
rehearsed in the selftest; see docs/notes/mcu/flash.md.

Needs the `cryptography` package: on the board it ships with the stock
image (python3-cryptography), and the selftest fails, never skips, without it.
"""
import argparse
import hashlib
import json
import os
import struct
import sys

MAGIC = b"COVIMG1\x00"
FORMAT = 1
TARGET = "ventunoq-mcu-sketch"
SKETCH_ADDR = 0x08100000
# The core reports a 1048576-byte maximum for a sketch; the region from
# 0x08100000 up to the end of the first bank holds that.
REGION_SIZE = 0x100000
ARDUINO_VID = 0x2341
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_PUB = os.path.join(REPO, "keys", "mcu-sketch-p256.pub.pem")


class Refusal(Exception):
    """An image this project will not write, and why."""

    def __init__(self, code, text):
        super().__init__("%s: %s" % (code, text))
        self.code = code


def sketch_length(image):
    """The length the sketch tool wrote into the ELF header, or None.

    The core's zephyr-sketch-tool stores the file length at bytes 8 to 11
    and Arduino's USB vendor ID at bytes 12 to 15 of the ELF identification
    padding, little-endian; the bootloader loads the sketch as an ELF."""
    if len(image) < 16 or image[:4] != b"\x7fELF":
        return None
    length, vid = struct.unpack_from("<II", image, 8)
    return length if vid == ARDUINO_VID else None


def _crypto():
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.exceptions import InvalidSignature
    return hashes, serialization, ec, InvalidSignature


def load_public(path):
    _, serialization, ec, _ = _crypto()
    with open(path, "rb") as f:
        key = serialization.load_pem_public_key(f.read())
    if not isinstance(key, ec.EllipticCurvePublicKey) or key.curve.name != "secp256r1":
        raise ValueError("%s is not a P-256 public key" % path)
    return key


def load_private(path):
    _, serialization, ec, _ = _crypto()
    with open(path, "rb") as f:
        key = serialization.load_pem_private_key(f.read(), password=None)
    if not isinstance(key, ec.EllipticCurvePrivateKey) or key.curve.name != "secp256r1":
        raise ValueError("%s is not a P-256 private key" % path)
    return key


def manifest_for(image, name, health):
    return {"format": FORMAT, "target": TARGET, "address": SKETCH_ADDR,
            "size": len(image), "sha256": hashlib.sha256(image).hexdigest(),
            "name": name, "health": health}


def pack(manifest, image, private_key):
    """Build a .covimg from a manifest and image, signed with private_key."""
    hashes, _, ec, _ = _crypto()
    m = json.dumps(manifest, sort_keys=True, separators=(",", ":")).encode()
    body = MAGIC + struct.pack(">I", len(m)) + m + struct.pack(">I", len(image)) + image
    sig = private_key.sign(body, ec.ECDSA(hashes.SHA256()))
    return body + struct.pack(">I", len(sig)) + sig


def sign(image, name, health, private_key):
    """Check that `image` is a sketch, then pack it with its manifest."""
    n = sketch_length(image)
    if n is None:
        raise Refusal("not-a-sketch", "no ELF header carrying the sketch tool's length")
    if n != len(image):
        raise Refusal("not-a-sketch", "the header says %d bytes, the file is %d" % (n, len(image)))
    if len(image) > REGION_SIZE:
        raise Refusal("too-large", "%d bytes, the region holds %d" % (len(image), REGION_SIZE))
    return pack(manifest_for(image, name, health), image, private_key)


def verify(blob, public_key):
    """Return (manifest, image) for a good .covimg, or raise Refusal.

    The signature is checked before the manifest is read, so nothing the
    manifest says is acted on unless the key signed it."""
    hashes, _, ec, InvalidSignature = _crypto()

    def field(off, what):
        if off + 4 > len(blob):
            raise Refusal("truncated", "ends inside the %s length" % what)
        n = struct.unpack_from(">I", blob, off)[0]
        if off + 4 + n > len(blob):
            raise Refusal("truncated", "ends inside the %s" % what)
        return blob[off + 4:off + 4 + n], off + 4 + n

    if blob[:len(MAGIC)] != MAGIC:
        raise Refusal("bad-magic", "not a .covimg file")
    m_raw, off = field(len(MAGIC), "manifest")
    image, off = field(off, "image")
    body_end = off
    sig, off = field(off, "signature")
    if off != len(blob):
        raise Refusal("trailing-bytes", "%d bytes after the signature" % (len(blob) - off))
    try:
        public_key.verify(sig, blob[:body_end], ec.ECDSA(hashes.SHA256()))
    except InvalidSignature:
        raise Refusal("bad-signature", "not signed by this project's key, or altered since")

    try:
        m = json.loads(m_raw.decode("utf-8"))
        if not isinstance(m, dict):
            raise ValueError("not an object")
    except (ValueError, UnicodeDecodeError) as e:
        raise Refusal("bad-manifest", str(e))
    if m.get("format") != FORMAT:
        raise Refusal("bad-manifest", "format %r, this tool reads %d" % (m.get("format"), FORMAT))
    if m.get("target") != TARGET:
        raise Refusal("wrong-target", "made for %r, this is %r" % (m.get("target"), TARGET))
    if m.get("address") != SKETCH_ADDR:
        raise Refusal("wrong-address", "for 0x%x, the sketch region is 0x%08x"
                      % (m.get("address") or 0, SKETCH_ADDR))
    if m.get("size") != len(image):
        raise Refusal("size-mismatch", "manifest says %r, image is %d" % (m.get("size"), len(image)))
    if len(image) > REGION_SIZE:
        raise Refusal("too-large", "%d bytes, the region holds %d" % (len(image), REGION_SIZE))
    if m.get("sha256") != hashlib.sha256(image).hexdigest():
        raise Refusal("hash-mismatch", "the image is not the one the manifest names")
    if sketch_length(image) != len(image):
        raise Refusal("not-a-sketch", "no ELF header carrying the sketch tool's length")
    health = m.get("health")
    if health is not None and not (isinstance(health, str) and health):
        raise Refusal("bad-manifest", "health must be a method name or null")
    return m, image


# ----------------------------------------------------------------- selftest

def fake_sketch(n=4096, seed=1):
    """A file shaped like the sketch tool's output: ELF magic, its length
    and Arduino's vendor ID in the header, then filler."""
    body = bytearray(hashlib.sha256(b"cov%d" % seed).digest() * (n // 32 + 1))[:n]
    body[:4] = b"\x7fELF"
    struct.pack_into("<II", body, 8, n, ARDUINO_VID)
    return bytes(body)


def selftest():
    try:
        _, _, ec, _ = _crypto()
    except ImportError:
        print("FAIL  the cryptography package is missing; verify() cannot run")
        return 1
    key = ec.generate_private_key(ec.SECP256R1())
    other = ec.generate_private_key(ec.SECP256R1())
    pub = key.public_key()
    img = fake_sketch()
    good = sign(img, "selftest", "cov_bench_echo", key)
    fails = []
    checks = 0

    def expect(code, blob, label):
        nonlocal checks
        checks += 1
        try:
            verify(blob, pub)
            fails.append("%s: accepted, expected %s" % (label, code))
        except Refusal as e:
            if e.code != code:
                fails.append("%s: refused as %s, expected %s" % (label, e.code, code))

    checks += 1
    m, back = verify(good, pub)
    if back != img or m["health"] != "cov_bench_echo" or m["address"] != SKETCH_ADDR:
        fails.append("a good image did not round-trip")

    def resign(change):
        m = manifest_for(img, "selftest", None)
        change(m)
        return pack(m, img, key)

    flipped = bytearray(good)
    flipped[len(good) // 2] ^= 1
    expect("bad-signature", bytes(flipped), "one image bit flipped")
    expect("bad-signature", sign(img, "selftest", None, other), "signed by another key")
    expect("bad-magic", b"X" + good[1:], "wrong magic")
    expect("truncated", good[:-1], "last byte missing")
    expect("truncated", good[:20], "cut inside the manifest")
    expect("trailing-bytes", good + b"\0", "a byte appended")
    expect("wrong-target", resign(lambda m: m.update(target="uno-q-mcu-sketch")), "other target")
    expect("wrong-address", resign(lambda m: m.update(address=0x08000000)), "bootloader address")
    expect("size-mismatch", resign(lambda m: m.update(size=len(img) + 1)), "size")
    expect("hash-mismatch", resign(lambda m: m.update(sha256="00" * 32)), "hash")
    expect("bad-manifest", resign(lambda m: m.update(format=2)), "format")
    expect("bad-manifest", resign(lambda m: m.update(health="")), "empty health")
    not_elf = b"\0" * 4096
    m = manifest_for(not_elf, "x", None)
    expect("not-a-sketch", pack(m, not_elf, key), "not an ELF")
    big = fake_sketch(REGION_SIZE + 32)
    expect("too-large", pack(manifest_for(big, "x", None), big, key), "larger than the region")

    for label, image in (("sign: not an ELF", not_elf),
                         ("sign: too large", big),
                         ("sign: header length wrong", img[:-1])):
        checks += 1
        try:
            sign(image, "x", None, key)
            fails.append(label + ": accepted")
        except Refusal:
            pass

    for f in fails:
        print("FAIL  " + f)
    print("mcuimg selftest: %d check(s), %d failed" % (checks, len(fails)))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--selftest", action="store_true")
    sub = ap.add_subparsers(dest="cmd")
    k = sub.add_parser("keygen", help="a new P-256 key pair")
    k.add_argument("--key", required=True, help="private key, written outside the repository")
    k.add_argument("--pub", default=DEFAULT_PUB)
    s = sub.add_parser("sign")
    s.add_argument("--key", required=True)
    s.add_argument("--name", required=True)
    s.add_argument("--health", help="the method the flasher calls after writing")
    s.add_argument("image")
    s.add_argument("out")
    v = sub.add_parser("verify")
    v.add_argument("--pub", default=DEFAULT_PUB)
    v.add_argument("file")
    a = ap.parse_args()
    if a.selftest:
        return selftest()

    if a.cmd == "keygen":
        _, serialization, ec, _ = _crypto()
        if os.path.exists(a.key):
            print("mcuimg: %s exists; not overwriting a key" % a.key, file=sys.stderr)
            return 1
        if os.path.commonpath([os.path.abspath(a.key), REPO]) == REPO:
            print("mcuimg: the private key must live outside the repository", file=sys.stderr)
            return 1
        key = ec.generate_private_key(ec.SECP256R1())
        with open(a.key, "xb") as f:
            f.write(key.private_bytes(serialization.Encoding.PEM,
                                      serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))
        with open(a.pub, "wb") as f:
            f.write(key.public_key().public_bytes(
                serialization.Encoding.PEM,
                serialization.PublicFormat.SubjectPublicKeyInfo))
        print("mcuimg: wrote %s and %s" % (a.key, a.pub))
        return 0
    if a.cmd == "sign":
        with open(a.image, "rb") as f:
            image = f.read()
        try:
            blob = sign(image, a.name, a.health, load_private(a.key))
        except Refusal as e:
            print("mcuimg: refused, %s" % e, file=sys.stderr)
            return 2
        with open(a.out, "wb") as f:
            f.write(blob)
        print("mcuimg: %s, %d bytes, sha256 %s, health %s"
              % (a.out, len(image), hashlib.sha256(image).hexdigest(), a.health))
        return 0
    if a.cmd == "verify":
        with open(a.file, "rb") as f:
            blob = f.read()
        try:
            m, _ = verify(blob, load_public(a.pub))
        except Refusal as e:
            print("mcuimg: refused, %s" % e)
            return 2
        print("mcuimg: good, %s" % json.dumps(m, sort_keys=True))
        return 0
    ap.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""`cov NAME ARGS`: run one of the package's tools.

    cov                      the tools, one line each
    cov --version            the package's version
    cov usblink whoami       the same as `python3 -m cov.usblink whoami`

Each tool keeps its own arguments and exit status; this only picks the
module and passes the rest of the command line to its main().
"""
import importlib
import sys

from . import __version__

TOOLS = (
    ("usblink", "the bulk link: whoami, frame lengths, latency, stream, sink"),
    ("mcuwhoami", "whoami over the microcontroller's USB serial port"),
    ("acqstream", "the converter's blocks over the bulk link; check a recording"),
    ("blocks", "the converter's blocks in Python, read off the link by covlink"),
    ("pageproxy", "the microcontroller's pages, served over HTTP"),
    ("handshake", "the handshake lines between the microcontroller and Linux"),
    ("gpio", "the header pins, read and driven over the bulk link"),
    ("board", "the fan's true speed and drive, and what each light shows"),
    ("dac", "the test signal on A0 and A1, started and stopped"),
    ("linksweep", "transfer sizes swept, and each transfer's cost split"),
    ("linkcap", "summarize a recording written by covlink"),
    ("covlink", "the link reader in C, carried by the aarch64 wheel"),
)


def usage(out):
    out.write("usage: cov NAME [ARGS]   (cov NAME --help for a tool's own)\n\n")
    for name, what in TOOLS:
        out.write("  %-10s %s\n" % (name, what))


def main(argv=None):
    argv = sys.argv[1:] if argv is None else list(argv)
    if not argv:
        usage(sys.stderr)
        return 2
    if argv[0] in ("-h", "--help"):
        usage(sys.stdout)
        return 0
    if argv[0] in ("-V", "--version"):
        print("cov %s" % __version__)
        return 0
    name = argv[0]
    if name not in dict(TOOLS):
        sys.stderr.write("cov: no tool named %r\n\n" % name)
        usage(sys.stderr)
        return 2
    module = importlib.import_module("." + name, __package__)
    # The tool parses sys.argv itself, and names itself after argv[0].
    sys.argv = ["cov " + name] + argv[1:]
    return module.main()


if __name__ == "__main__":
    sys.exit(main())

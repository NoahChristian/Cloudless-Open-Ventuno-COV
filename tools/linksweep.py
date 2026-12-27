#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Runs cov.linksweep from this checkout: python/cov/linksweep.py.

Kept so `python3 tools/linksweep.py ARGS` still works; installed, the same
tool is `cov linksweep ARGS`.
"""
import os
import sys

if __name__ == "__main__":
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "python"))
    from cov.__main__ import main
    sys.exit(main(["linksweep"] + sys.argv[1:]))

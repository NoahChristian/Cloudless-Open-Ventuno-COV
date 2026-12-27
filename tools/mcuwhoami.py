#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Runs cov.mcuwhoami from this checkout: python/cov/mcuwhoami.py.

Kept so `python3 tools/mcuwhoami.py ARGS` still works; installed, the same
tool is `cov mcuwhoami ARGS`.
"""
import os
import sys

if __name__ == "__main__":
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "python"))
    from cov.__main__ import main
    sys.exit(main(["mcuwhoami"] + sys.argv[1:]))

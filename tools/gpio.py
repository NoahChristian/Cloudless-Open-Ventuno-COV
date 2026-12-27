#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Runs cov.gpio from this checkout: python/cov/gpio.py.

So `python3 tools/gpio.py ARGS` works as the other tools here do;
installed, the same tool is `cov gpio ARGS`.
"""
import os
import sys

if __name__ == "__main__":
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "python"))
    from cov.__main__ import main
    sys.exit(main(["gpio"] + sys.argv[1:]))

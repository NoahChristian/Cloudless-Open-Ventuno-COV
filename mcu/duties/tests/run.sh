#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
# Build and run the selftest, then show that breaking the code makes it fail.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/duties.XXXXXX")
trap 'rm -rf "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -I"$here/../src/core" \
	"$here/selftest.c" "$here"/../src/core/*.c -o "$out/selftest"
"$out/selftest"
python3 -I "$here/breaktest.py"

<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Tenants

A tenant is code that produces or consumes sample blocks through the
acquisition seam, `shared/acq.h`, without this repository knowing what it
computes.

## What the seam promises

`docs/notes/shared/acq.md` gives the four invariants: a block carries the
interval it actually covered, a missing conversion is represented rather
than skipped, an implausible interval is refused rather than scaled, and
the producer never waits for the consumer. A tenant can rely on all four
without reading anything else in this tree.

## What ships here

Only `shared/acq_synth.c`: a synthetic source with a known answer, so every
layer above the seam can be tested end to end with no converter and no
private code.

## What does not ship here

Any tenant whose method is not meant to be public. It lives in its own
repository, builds against this one's headers, and links in at the seam.
Its details stay out of this repository's commits, issues, captures and
continuous integration logs, including in `docs/MEASURED.md`: a measurement
of a private tenant records rates, drops and latency, never what the tenant
computes.

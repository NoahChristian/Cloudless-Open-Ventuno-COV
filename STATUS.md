# Status

One claim per row. Each row points at the dated entry in
[`docs/MEASURED.md`](docs/MEASURED.md) that proves it; a claim with no entry
does not get a row. Claims believed but not yet exercised are printed by
`tools/linkgaps.py` on every selftest run, not listed here.

## Phase 0: repository (no board)

| Claim | Board | Evidence |
|---|---|---|
| The shared C libraries' selftests pass on the host compiler, with warnings as errors | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The vendored whoami reference matches its pinned upstream commit byte for byte | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The vendored whoami parser and emitter pass the specification's conformance corpus, in C and in Python | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| Every `LEDGER.md` row has a license, a tier and a date | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |
| The versions `QUICKSTART.md` names agree with `west.yml` and the continuous integration (CI) workflow | none | [2026-12-10, host selftests](docs/MEASURED.md#2026-12-10-host-selftests) |

| The above reproduces in CI on Ubuntu, and the Zephyr workspace resolves to the pinned revisions | none | [2026-12-11, Phase 0 gate](docs/MEASURED.md#2026-12-11-phase-0-gate-in-continuous-integration) |

**Phase 0 gate: passed 2026-12-11.** CI runs the selftests and
`buildpins.py` and both pass, and `LEDGER.md` is seeded.

## Phase 1 onward

Nothing yet. See [`docs/PLAN.md`](docs/PLAN.md) for the order and the gates.

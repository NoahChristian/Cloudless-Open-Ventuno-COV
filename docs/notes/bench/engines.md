# Notes on `tools/enginebench.py`

How to read what the Phase 8 benchmark prints. Each heading is a name a
comment in the source cites.

## Reading the report

The report starts with what was run: the board, its kernel, the user, each
compiler with its flags, the packages the engines depend on, and the hash
of every file copied to the board. Then one section per engine:

- `== cpu core K`: `bench/kernels.c` pinned to central processing unit
  (CPU) core K, as in Phase 1.
- `== dsp (scalar and hvx)`: `bench/hvx/`, each kernel as `impl=scalar`,
  which is `shared/dspref.c` compiled for the compute digital signal
  processor (DSP), and as `impl=hvx`, the Hexagon vector extensions (HVX)
  version.
- `== gpu (opencl)`: `bench/gpu/`, each kernel as `impl=opencl` on the
  graphics processing unit (GPU).

In the DSP and GPU sections, each `kernel` line starts with the check:
`bit_exact=yes` means every output equals the CPU's `dspref` output bit for
bit, and only then are timings printed. `result MISMATCH` names how many
outputs differ, the first one, and the largest difference, and that kernel
is not timed. What the timings include is in [`hvx.md`](hvx.md) and
[`gpu.md`](gpu.md), "What each number includes".

With `--hold`, a `power_idle_w` line comes first in each section, and a
`power` line follows each kernel: `busy_w` while it ran, and `delta_w`, the
rise over idle. What that covers is in [`power.md`](power.md), "What the
reading covers".

The last line is `result PASS` when every section exited 0, which includes
every check matching.

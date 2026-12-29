<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# Licensing

Not legal advice. This records what this repository does and why; anything
unclear is raised with the owner, not settled here.

## The boundary

- **Everything written for this repository is MIT.** Code, tools and
  documents, unless a file says otherwise.
- **One file closely follows Arduino's Apache-2.0 code:**
  `bench/bridge_echo/sketchflash.cfg`, a bench script. It was written for this
  project after reading Arduino's, and is under that license with Arduino's
  copyright line; the text is in
  [`LICENSES/Apache-2.0.txt`](../LICENSES/Apache-2.0.txt). It is in no release
  file.
- **The microcontroller image holds no code that follows Arduino's from 0.6.16.**
  Images 0.6.1 to 0.6.15 had one such file, `mcu/src/sysutil.c`. New MIT code,
  `mcu/duties/`, replaced it. How it was written is in
  [`PROVENANCE.md`](PROVENANCE.md).
- **`zephyr/patches/` is Apache-2.0**, as the Zephyr code it changes is.
- **`vendor/` keeps each upstream's license file.** Today that is the whoami
  specification, also MIT; Qualcomm's FastRPC headers, BSD-3-Clause; and
  the base interface file of Qualcomm's QAIC, BSD-3-Clause-Clear.
- **Code QAIC generates is not committed.** It is written to a temporary
  folder on each build, from QAIC's templates under QAIC's license.
- **Nothing from a GPL-3.0 source is read for implementation.** The
  `arduino-router` daemon and `arduino-app-cli` are run as black boxes and
  measured; their source is not consulted for how anything here works.
- **Apache-2.0 and MPL-2.0 sources may be read for facts.** A pin
  assignment, a vendor ID, a device-tree property. Each fact is logged in
  [`PROVENANCE.md`](PROVENANCE.md) with its source, license and date.
  Nothing is copied from them, apart from what the script above shares
  with Arduino's.
- **The Linux side runs in user space.** The transport client,
  `python/cov/usblink.py`, claims the bulk link through usbfs, so this
  project ships no kernel module and no GPL-2.0 driver.
- **The `cov` wheel carries no part of the C library.** It holds this
  project's MIT code, the whoami specification's MIT parser with its
  license file, and `covlink` linked dynamically, so the GNU C Library
  (glibc), under the GNU Lesser General Public License (LGPL) 2.1 or
  later, is the board's own copy and not one inside the wheel.
  `python/covwheel.py` refuses a statically linked `covlink`.
- **Closed components are never linked statically.** Where a closed runtime
  is needed (the neural processing unit (NPU) backend, for example), it runs
  in its own process, and [`LEDGER.md`](../LEDGER.md) names it.

## Tenants

Code that should not be public plugs in through the acquisition seam
(`shared/acq.h`) from outside this repository. The public tree ships only
the synthetic tenant (`shared/acq_synth.c`), which has a known answer. See
[`TENANT.md`](TENANT.md).

## Upstream licenses

The license of every component on the boards, as read, is in
[`LEDGER.md`](../LEDGER.md). The license texts behind it are listed in
[`PROVENANCE.md`](PROVENANCE.md).

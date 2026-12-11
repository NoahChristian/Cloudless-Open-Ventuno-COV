# Licensing

Not legal advice. This records what this repository does and why; anything
unclear is raised with the owner, not settled here.

## The boundary

- **Everything written for this repository is MIT.** Code, tools and
  documents, unless a file says otherwise.
- **`vendor/` keeps each upstream's license file.** Today that is the whoami
  specification, also MIT.
- **Nothing from a GPL-3.0 source is read for implementation.** The
  `arduino-router` daemon and `arduino-app-cli` are run as black boxes and
  measured; their source is not consulted for how anything here works.
- **Apache-2.0 and MPL-2.0 sources may be read for facts.** A pin
  assignment, a vendor ID, a device-tree property. Each fact is logged in
  [`PROVENANCE.md`](PROVENANCE.md) with its source, license and date.
  Nothing is copied from them.
- **The Linux side runs in user space.** The planned transport client uses
  libusb or usbfs on the Ventuno Q and spidev on the UNO Q, so this project
  ships no kernel module and no GPL-2.0 driver.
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

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
"""Linux side of the Ventuno Q's open link to its microcontroller.

`cov` is Cloudless Open Ventuno, this project's initials, the prefix its
programs and files share (covlink, cov-mcu). No container and no App Lab: the transport client, the identity report, the
acquisition block reader and the page proxy, one module each, plus the
handshake lines and the reader for link recordings.

    cov.linkframe   self-delimiting frames on a byte pipe (shared/linkframe.h)
    cov.usblink     the microcontroller's USB bulk link, through usbfs
    cov.mcuwhoami   `whoami` over the microcontroller's USB serial port
    cov.acq         acquisition blocks (shared/acq.h)
    cov.acqstream   the converter's blocks over the bulk link
    cov.blocks      the same blocks as they arrive, read off the link in C
    cov.gpio        the header pins, read and driven (image 0.6.14)
    cov.dac         the test signal on A0 and A1 (image 0.6.14)
    cov.pageproxy   the microcontroller's pages, served over HTTP
    cov.handshake   the handshake lines between the two processors
    cov.linkcap     recordings written by covlink, the link reader in C
    cov.covlink     covlink itself, run from the wheel that carries it

Each tool runs as `cov NAME ARGS`, or `python3 -m cov NAME ARGS`; `cov`
alone lists them. See docs/notes/python/cov.md.
"""

__version__ = "0.2.6"

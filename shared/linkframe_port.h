/*
 * linkframe_port - where a target places the framer's hot path, and whether
 * its hardware computes the frame check.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * linkframe.c tags its CRC table LINKF_HOT_RODATA and its encode/decode
 * functions LINKF_HOT_TEXT. Both are empty unless a target defines them
 * before this header is read, for example on the compiler command line.
 *
 * EMPTY BY DEFAULT, AND THAT IS THE RIGHT DEFAULT FOR BOTH BOARDS HERE. The
 * STM32H5F5 and the STM32U585 have no tightly-coupled memory, so a section
 * name for one would not exist in their linker scripts and the link would
 * fail. The host build for the selftests has no such sections either.
 *
 * A target that does have a faster memory region defines both macros to its
 * section attribute, and records the measured gain in docs/MEASURED.md
 * before keeping it.
 */

#ifndef LINKFRAME_PORT_H
#define LINKFRAME_PORT_H

#ifndef LINKF_HOT_TEXT
#define LINKF_HOT_TEXT
#endif

#ifndef LINKF_HOT_RODATA
#define LINKF_HOT_RODATA
#endif

/*
 * LINKF_CRC16_PORT: defined by a target whose hardware computes the frame
 * check, as the MCU image does. linkf_crc16_update() then calls
 * linkf_port_crc16_update(), which the target supplies and which may fall
 * back to linkf_crc16_table(). Left undefined, as in the host build and the
 * selftests, the table is the only path.
 * See docs/notes/shared/linkframe.md, "The CRC unit on the MCU".
 */
#ifdef LINKF_CRC16_PORT
#include <stddef.h>
#include <stdint.h>

uint16_t linkf_port_crc16_update(uint16_t crc, const uint8_t *data, size_t len);
#endif

#endif /* LINKFRAME_PORT_H */

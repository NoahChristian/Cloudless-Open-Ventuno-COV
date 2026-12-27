/*
 * The frame check in the MCU's CRC unit. See crc_unit.c and
 * docs/notes/shared/linkframe.md, "The CRC unit on the MCU".
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef CRC_UNIT_H
#define CRC_UNIT_H

#include <stdbool.h>

/* True when the unit passed its startup check and computes every frame
 * check; false when the table does. Published on the status page. */
bool crc_unit_in_use(void);

#endif /* CRC_UNIT_H */

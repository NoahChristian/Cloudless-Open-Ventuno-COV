/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#ifndef HW_H
#define HW_H

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/devicetree.h>

#include "core/light_regs.h"

/* The node in the devicetree that says which pins and timers are ours. */
#define DUTIES_NODE DT_NODELABEL(board_duties)

/* Set before the kernel starts: the power came on, and not only a reset. */
bool hw_power_came_on(void);

/* The processor's 1.8 V supply is present. */
bool hw_supply_present(void);

/* Take the gate of the power switch high. This cannot be undone. */
void hw_cut_power(void);

/* The fan: its drive, 0 to 255, and its pulses. */
int hw_fan_drive_init(uint8_t drive);
void hw_fan_drive(uint8_t drive);
int hw_fan_speed_init(void);
/* Pulses since start, and the kernel's cycle counter at the last of them. */
void hw_fan_pulses(uint32_t *pulses, uint32_t *stamp);

/* The lights. */
int hw_lights_init(void);
int hw_dimming_init(void);
void hw_lights_show(const uint8_t level[LIGHT_LINES]);
bool hw_lights_dimming(void);
uint32_t hw_lights_interrupts(void);

#endif

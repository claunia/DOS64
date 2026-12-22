// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file joystick.h
 * @brief The kernel's joysticks and gamepads: each device's axes, hats and buttons, which programs read (D349).
 *
 * A driver registers each device it takes with joystick_register(), describing its axes, hats and buttons and how its
 * axes are calibrated until JOYSTICK sets a calibration, then hands each of its reports to joystick_report(), from
 * an interrupt or not. The system calls of group 0x06 from 0x40 give programs the devices, numbered in the order they
 * were plugged in, and their state, calibrated.
 */

#ifndef DOS64_KERNEL_DEV_JOYSTICK_H
#define DOS64_KERNEL_DEV_JOYSTICK_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#define JOYSTICK_DEVICES 8  ///< Devices at once.

/** A device, as its driver describes it. */
typedef struct
{
    uint8_t                         kind;  ///< DOS64_JOYSTICK_HID, _XBOX360 or _XBOXONE.
    uint16_t                        vendor, product;
    char                            name[48];
    uint8_t                         axis_count, hat_count, button_count;
    uint8_t                         axes[DOS64_JOYSTICK_AXES];         ///< DOS64_JOYSTICK_AXIS_*.
    dos64_joystick_axis_calibration calibration[DOS64_JOYSTICK_AXES];  ///< The driver's.
} joystick_description;

/** Adds a device. Returns the number to give joystick_report(), or -1 when there are too many. */
int joystick_register(const joystick_description *description);

/** Takes a device away: unplugged. */
void joystick_unregister(int device);

/**
 * What device @p device reports: its axes as it gives them (@p axes holds its axis_count), its hats' directions (0 up
 * to 7, clockwise, or DOS64_JOYSTICK_HAT_CENTERED) and its buttons, bit n for button n + 1.
 */
void joystick_report(int device, const int32_t *axes, const uint8_t *hats, uint32_t buttons);

/** Registers the system calls. */
void joystick_syscalls_init(void);

#endif  // DOS64_KERNEL_DEV_JOYSTICK_H
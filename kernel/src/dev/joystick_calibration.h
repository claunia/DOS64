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
 * @file joystick_calibration.h
 * @brief Joysticks' axes calibrated, and the calibrations kept for each kind of device (D349).
 *
 * An axis's calibration gives, in the values its device reports, where it is at its least, at rest and at its most,
 * which become -32767, 0 and 32767, the values between spread evenly on each side, and a dead zone around 0. The
 * kernel keeps up to DOS64_JOYSTICK_CALIBRATIONS calibrations, one for each vendor and product, which JOYSTICK sets;
 * an axis without one uses its driver's.
 */

#ifndef DOS64_KERNEL_DEV_JOYSTICK_CALIBRATION_H
#define DOS64_KERNEL_DEV_JOYSTICK_CALIBRATION_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Whether an axis's calibration can be used: its minimum below its maximum, its centre between them. */
    bool joystick_axis_usable(const dos64_joystick_axis_calibration *axis);

    /** A value the device reported, calibrated: from -DOS64_JOYSTICK_AXIS_MAX to DOS64_JOYSTICK_AXIS_MAX. */
    int16_t joystick_calibrate(const dos64_joystick_axis_calibration *axis, int32_t value);

    /** The calibrations kept, one for each kind of device. */
    typedef struct
    {
        uint8_t                    count;
        dos64_joystick_calibration kept[DOS64_JOYSTICK_CALIBRATIONS];
    } joystick_calibrations;

    /**
     * Keeps @p calibration for its vendor and product, in place of one kept before; one with no usable axis forgets it.
     * False when there is no room left.
     */
    bool joystick_calibrations_set(joystick_calibrations *table, const dos64_joystick_calibration *calibration);

    /**
     * The calibration a device of @p vendor and @p product uses, in @p out: for each axis, the one kept for the device
     * when it is usable, the driver's @p defaults otherwise.
     */
    void joystick_calibrations_for(const joystick_calibrations *table, uint16_t vendor, uint16_t product,
                                   const dos64_joystick_axis_calibration defaults[DOS64_JOYSTICK_AXES],
                                   dos64_joystick_axis_calibration       out[DOS64_JOYSTICK_AXES]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KERNEL_DEV_JOYSTICK_CALIBRATION_H
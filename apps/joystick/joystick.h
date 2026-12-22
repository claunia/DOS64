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
 * @brief JOYSTICK.EXE's calibrations: computed from what the user did, and kept in JOYSTICK.INI (D349).
 */

#ifndef DOS64_APPS_JOYSTICK_H
#define DOS64_APPS_JOYSTICK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Kinds of devices JOYSTICK.INI keeps: more than the kernel does, which /LOAD tells of.
#define JOYSTICK_INI_DEVICES (2 * DOS64_JOYSTICK_CALIBRATIONS)

    /** A device's calibration in JOYSTICK.INI, with its name for whoever reads the file. */
    typedef struct
    {
        dos64_joystick_calibration calibration;
        char                       name[48];
    } joystick_ini_device;

    typedef struct
    {
        unsigned            count;
        joystick_ini_device devices[JOYSTICK_INI_DEVICES];
    } joystick_ini;

    /**
     * Reads JOYSTICK.INI's text: a section for each device, named by its vendor and product as [054C:05C4], with its
     * Name and an AxisN=minimum,centre,maximum,dead zone for each axis calibrated, N from 1. Sections and lines it does
     * not understand are left out.
     */
    void joystick_ini_parse(const char *text, size_t length, joystick_ini *ini);

    /** Writes @p ini as JOYSTICK.INI's text: its length, or 0 when @p size is too small. */
    size_t joystick_ini_write(const joystick_ini *ini, char *out, size_t size);

    /** Keeps @p calibration, in place of the device's one; false when the file is full. */
    bool joystick_ini_set(joystick_ini *ini, const dos64_joystick_calibration *calibration, const char *name);

    /** Forgets the calibration of @p vendor's @p product. */
    void joystick_ini_remove(joystick_ini *ini, uint16_t vendor, uint16_t product);

    /**
     * An axis's calibration from where it rested and the least and most it reached, keeping the dead zone of its
     * calibration @p before. A centre within a twentieth of the travel from an end, a trigger's, is put there. False,
     * with @p out left unusable, when it moved less than an eighth of @p before's travel: an axis left alone.
     */
    bool joystick_compute_axis(int32_t rest, int32_t least, int32_t most, const dos64_joystick_axis_calibration *before,
                               dos64_joystick_axis_calibration *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_APPS_JOYSTICK_H
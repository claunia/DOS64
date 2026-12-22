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
 * @file joystick_calibration.c
 * @brief Joysticks' axes calibrated, and the calibrations kept for each kind of device (D349).
 */

#include "dev/joystick_calibration.h"

bool joystick_axis_usable(const dos64_joystick_axis_calibration *a)
{ return a->minimum < a->maximum && a->center >= a->minimum && a->center <= a->maximum; }

int16_t joystick_calibrate(const dos64_joystick_axis_calibration *a, int32_t value)
{
    if(!joystick_axis_usable(a)) return 0;

    // Each side of the centre spread over its half; a side of no width (a trigger's, at rest at its least) is 0.
    int64_t offset = (int64_t)value - a->center;
    int64_t side   = offset >= 0 ? (int64_t)a->maximum - a->center : (int64_t)a->center - a->minimum;
    int64_t out    = side ? offset * DOS64_JOYSTICK_AXIS_MAX / side : 0;

    if(out > DOS64_JOYSTICK_AXIS_MAX) out = DOS64_JOYSTICK_AXIS_MAX;
    if(out < -DOS64_JOYSTICK_AXIS_MAX) out = -DOS64_JOYSTICK_AXIS_MAX;

    // The dead zone is 0, and what is beyond it is spread from 0 again.
    int64_t dead = a->dead_zone < DOS64_JOYSTICK_AXIS_MAX ? a->dead_zone : DOS64_JOYSTICK_AXIS_MAX - 1;
    int64_t size = out < 0 ? -out : out;

    if(size <= dead) return 0;

    size = (size - dead) * DOS64_JOYSTICK_AXIS_MAX / (DOS64_JOYSTICK_AXIS_MAX - dead);
    return (int16_t)(out < 0 ? -size : size);
}

static int find(const joystick_calibrations *t, uint16_t vendor, uint16_t product)
{
    for(int i = 0; i < t->count; i++)
        if(t->kept[i].vendor == vendor && t->kept[i].product == product) return i;

    return -1;
}

bool joystick_calibrations_set(joystick_calibrations *t, const dos64_joystick_calibration *c)
{
    bool usable = false;

    for(int i = 0; i < DOS64_JOYSTICK_AXES; i++)
        if(joystick_axis_usable(&c->axes[i])) usable = true;

    int at = find(t, c->vendor, c->product);

    if(!usable)
    {
        if(at >= 0)
        {
            for(int i = at; i + 1 < t->count; i++) t->kept[i] = t->kept[i + 1];

            t->count--;
        }

        return true;
    }

    if(at < 0)
    {
        if(t->count >= DOS64_JOYSTICK_CALIBRATIONS) return false;

        at = t->count++;
    }

    t->kept[at]      = *c;
    t->kept[at].size = sizeof(*c);
    return true;
}

void joystick_calibrations_for(const joystick_calibrations *t, uint16_t vendor, uint16_t product,
                               const dos64_joystick_axis_calibration defaults[DOS64_JOYSTICK_AXES],
                               dos64_joystick_axis_calibration       out[DOS64_JOYSTICK_AXES])
{
    int at = find(t, vendor, product);

    for(int i = 0; i < DOS64_JOYSTICK_AXES; i++)
        out[i] = at >= 0 && joystick_axis_usable(&t->kept[at].axes[i]) ? t->kept[at].axes[i] : defaults[i];
}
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
 * @file settings.c
 * @brief JOYSTICK.EXE's calibrations: computed from what the user did, and kept in JOYSTICK.INI (D349).
 *
 *     [054C:05C4]
 *     Name=Wireless Controller
 *     Axis1=0,128,255,0
 *     Axis2=3,126,252,0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>
#include "joystick.h"

static int find(const joystick_ini *ini, uint16_t vendor, uint16_t product)
{
    for(unsigned i = 0; i < ini->count; i++)
        if(ini->devices[i].calibration.vendor == vendor && ini->devices[i].calibration.product == product)
            return (int)i;

    return -1;
}

/** The device of section "VVVV:PPPP", added when it is new; NULL for another section, or when the file is full. */
static joystick_ini_device *section_device(joystick_ini *ini, const char *section)
{
    char         *end;
    unsigned long vendor = strtoul(section, &end, 16);

    if(end != section + 4 || *end != ':') return NULL;

    const char   *start   = end + 1;
    unsigned long product = strtoul(start, &end, 16);

    if(end != start + 4 || *end) return NULL;

    int at = find(ini, (uint16_t)vendor, (uint16_t)product);

    if(at >= 0) return &ini->devices[at];
    if(ini->count >= JOYSTICK_INI_DEVICES) return NULL;

    joystick_ini_device *d = &ini->devices[ini->count++];

    memset(d, 0, sizeof(*d));
    d->calibration.size    = sizeof(d->calibration);
    d->calibration.vendor  = (uint16_t)vendor;
    d->calibration.product = (uint16_t)product;
    return d;
}

static bool directive(void *context, const char *section, const char *name, const char *value, unsigned line)
{
    (void)line;

    joystick_ini_device *d = section_device(context, section);

    if(!d) return true;

    if(shell_ini_same(name, "Name"))
    {
        snprintf(d->name, sizeof(d->name), "%s", value);
        return true;
    }

    if(strlen(name) != 5 || !shell_ini_same((char[5]){name[0], name[1], name[2], name[3], 0}, "Axis")) return true;

    int axis = name[4] - '1';

    if(axis < 0 || axis >= DOS64_JOYSTICK_AXES) return true;

    long        numbers[4];
    const char *at = value;
    char       *end;
    int         got;

    for(got = 0; got < 4;)
    {
        numbers[got] = strtol(at, &end, 10);

        if(end == at) break;

        got++;
        at = end;

        while(*at == ' ' || *at == '\t') at++;

        if(*at != ',') break;

        at++;
    }

    if(got < 3) return true;

    dos64_joystick_axis_calibration *a = &d->calibration.axes[axis];

    a->minimum   = (int32_t)numbers[0];
    a->center    = (int32_t)numbers[1];
    a->maximum   = (int32_t)numbers[2];
    a->dead_zone = got == 4 && numbers[3] >= 0 && numbers[3] < DOS64_JOYSTICK_AXIS_MAX ? (uint16_t)numbers[3] : 0;
    return true;
}

void joystick_ini_parse(const char *text, size_t length, joystick_ini *ini)
{
    memset(ini, 0, sizeof(*ini));
    shell_ini_parse(text, length, directive, ini);
}

size_t joystick_ini_write(const joystick_ini *ini, char *out, size_t size)
{
    size_t used = 0;
    int    n = snprintf(out, size, "; The joysticks' calibrations, which JOYSTICK sets and JOYSTICK /LOAD loads.\r\n");

    if(n < 0 || (size_t)n >= size) return 0;

    used = (size_t)n;

    for(unsigned i = 0; i < ini->count; i++)
    {
        const joystick_ini_device *d = &ini->devices[i];

        n = snprintf(out + used, size - used, "[%04X:%04X]\r\nName=%s\r\n", d->calibration.vendor,
                     d->calibration.product, d->name);

        if(n < 0 || (size_t)n >= size - used) return 0;

        used += (size_t)n;

        for(int k = 0; k < DOS64_JOYSTICK_AXES; k++)
        {
            const dos64_joystick_axis_calibration *a = &d->calibration.axes[k];

            if(a->minimum >= a->maximum) continue;

            n = snprintf(out + used, size - used, "Axis%d=%ld,%ld,%ld,%u\r\n", k + 1, (long)a->minimum, (long)a->center,
                         (long)a->maximum, a->dead_zone);

            if(n < 0 || (size_t)n >= size - used) return 0;

            used += (size_t)n;
        }
    }

    return used;
}

bool joystick_ini_set(joystick_ini *ini, const dos64_joystick_calibration *calibration, const char *name)
{
    int at = find(ini, calibration->vendor, calibration->product);

    if(at < 0)
    {
        if(ini->count >= JOYSTICK_INI_DEVICES) return false;

        at = (int)ini->count++;
    }

    joystick_ini_device *d = &ini->devices[at];

    d->calibration      = *calibration;
    d->calibration.size = sizeof(d->calibration);
    snprintf(d->name, sizeof(d->name), "%s", name ? name : "");
    return true;
}

void joystick_ini_remove(joystick_ini *ini, uint16_t vendor, uint16_t product)
{
    int at = find(ini, vendor, product);

    if(at < 0) return;

    for(unsigned i = (unsigned)at; i + 1 < ini->count; i++) ini->devices[i] = ini->devices[i + 1];

    ini->count--;
}

bool joystick_compute_axis(int32_t rest, int32_t least, int32_t most, const dos64_joystick_axis_calibration *before,
                           dos64_joystick_axis_calibration *out)
{
    memset(out, 0, sizeof(*out));

    if(least > rest) least = rest;
    if(most < rest) most = rest;

    // An axis that moved less than an eighth of the travel its calibration had was left alone: a stick that is still
    // wobbles by a few counts.
    int64_t range  = (int64_t)most - least;
    int64_t travel = (int64_t)before->maximum - before->minimum;

    if(range < 2 || range < travel / 8) return false;

    int64_t near = range / 20;

    out->minimum   = least;
    out->maximum   = most;
    out->center    = rest - least <= near ? least : most - rest <= near ? most : rest;
    out->dead_zone = before->dead_zone;
    return true;
}
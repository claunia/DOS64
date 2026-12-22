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
 * @file pen.c
 * @brief Graphics tablets' pens (D350): the pointer, the buttons, and the reports kept for programs.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "dev/mouse.h"
#include "dev/pen.h"
#include "dev/timer.h"

static struct
{
    bool present;
    int  mouse;
} tablets[PEN_TABLETS];

static dos64_pen last;                    ///< The last report of any tablet.
static dos64_pen queue[DOS64_PEN_QUEUE];  ///< The reports not taken yet, from head, count of them.
static unsigned  head, queued;

int pen_register(int mouse)
{
    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < PEN_TABLETS; i++)
        if(!tablets[i].present)
        {
            tablets[i].present = true;
            tablets[i].mouse   = mouse;
            cpu_restore_flags(flags);
            return i;
        }

    cpu_restore_flags(flags);
    return -1;
}

void pen_unregister(int tablet)
{
    if(tablet < 0 || tablet >= PEN_TABLETS || !tablets[tablet].present) return;

    uint64_t flags = cpu_save_flags_and_disable();

    mouse_report(tablets[tablet].mouse, 0, 0, 0, 0);
    tablets[tablet].present = false;

    if(last.tablet == tablet) base_memset(&last, 0, sizeof(last));

    cpu_restore_flags(flags);
}

static int32_t clamp(int32_t value, int32_t low, int32_t high)
{ return value < low ? low : value > high ? high : value; }

void pen_report(int tablet, const pen_sample *s)
{
    if(tablet < 0 || tablet >= PEN_TABLETS || !tablets[tablet].present) return;

    bool     in_range = s->flags & DOS64_PEN_IN_RANGE;
    bool     tip      = in_range && (s->flags & DOS64_PEN_TIP);
    uint32_t buttons  = 0;

    if(tip) buttons |= MOUSE_LEFT;
    if(in_range && (s->flags & DOS64_PEN_BARREL)) buttons |= MOUSE_RIGHT;
    if(in_range && (s->flags & DOS64_PEN_BARREL2)) buttons |= MOUSE_MIDDLE;

    // The pointer stays where the pen left it.
    if(in_range)
        mouse_report_absolute(tablets[tablet].mouse, s->x, s->x_max, s->y, s->y_max, 0, buttons);
    else
        mouse_report(tablets[tablet].mouse, 0, 0, 0, 0);

    dos64_pen p = {0};

    p.flags  = (s->flags &
                (DOS64_PEN_IN_RANGE | DOS64_PEN_BARREL | DOS64_PEN_BARREL2 | DOS64_PEN_ERASER | DOS64_PEN_HAS_TILT)) |
               (tip ? DOS64_PEN_TIP : 0) | (s->pressure_max ? DOS64_PEN_HAS_PRESSURE : 0);
    p.tablet = (uint8_t)tablet;

    if(tip && s->pressure_max)
        p.pressure = (uint16_t)((uint64_t)(s->pressure < s->pressure_max ? s->pressure : s->pressure_max) *
                                DOS64_PEN_PRESSURE_FULL / s->pressure_max);

    if(s->flags & DOS64_PEN_HAS_TILT)
    {
        p.tilt_x = (int16_t)clamp(s->tilt_x, -90, 90);
        p.tilt_y = (int16_t)clamp(s->tilt_y, -90, 90);
    }

    mouse_position(&p.x, &p.y);
    p.tablet_x        = s->x;
    p.tablet_y        = s->y;
    p.tablet_x_max    = s->x_max;
    p.tablet_y_max    = s->y_max;
    p.pressure_levels = s->pressure_max ? s->pressure_max + 1 : 0;
    p.time            = timer_ticks();

    uint64_t flags = cpu_save_flags_and_disable();

    last = p;

    // A full queue loses its oldest report.
    if(queued == DOS64_PEN_QUEUE)
    {
        head = (head + 1) % DOS64_PEN_QUEUE;
        queued--;
    }

    queue[(head + queued++) % DOS64_PEN_QUEUE] = p;
    cpu_restore_flags(flags);
}

int pen_state(dos64_pen *out)
{
    uint64_t flags = cpu_save_flags_and_disable();
    int      count = 0;

    for(int i = 0; i < PEN_TABLETS; i++)
        if(tablets[i].present) count++;

    *out = count ? last : (dos64_pen){0};
    cpu_restore_flags(flags);
    return count;
}

unsigned pen_take(dos64_pen *out, unsigned count)
{
    uint64_t flags = cpu_save_flags_and_disable();
    unsigned taken = 0;

    for(; taken < count && queued; taken++, queued--)
    {
        out[taken] = queue[head];
        head       = (head + 1) % DOS64_PEN_QUEUE;
    }

    cpu_restore_flags(flags);
    return taken;
}
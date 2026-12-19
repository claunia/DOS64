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
 * @file input.c
 * @brief MAXVIEW's events: keys, and the mouse's moves, presses, releases and double clicks.
 *
 * The keyboard and the mouse are polled: a key typed first, then what the mouse did since the last look, every 10
 * milliseconds while nothing happens.
 */

#include <stdlib.h>

#include <dos64/dos64.h>

#include "input.h"

#define DOUBLE_CLICK 400  ///< Milliseconds within which a second press is a double click.
#define DOUBLE_NEAR  4    ///< Pixels it may be from the first.

static int      last_x = -1, last_y = -1;
static unsigned last_buttons;
static int64_t  last_press = -DOUBLE_CLICK;
static int      press_x, press_y;

static unsigned shift_state(void)
{
    int64_t  flags = dos64_keyboard_state(-1);
    unsigned shift = 0;

    if(flags < 0) return 0;

    if(flags & 0x03) shift |= INPUT_SHIFT;
    if(flags & 0x04) shift |= INPUT_CTRL;
    if(flags & 0x08) shift |= INPUT_ALT;

    return shift;
}

/** What the mouse did since the last look, or false when nothing. */
static bool mouse_event(event *e)
{
    dos64_mouse_status status;

    if(dos64_mouse_get_status(&status) < 0) return false;

    e->x       = status.x;
    e->y       = status.y;
    e->buttons = status.buttons;
    e->shift   = shift_state();

    bool was = last_buttons & DOS64_MOUSE_LEFT, is = status.buttons & DOS64_MOUSE_LEFT;

    last_buttons = status.buttons;

    if(is && !was)
    {
        int64_t now = dos64_ticks();

        e->kind =
            now - last_press < DOUBLE_CLICK && abs(e->x - press_x) <= DOUBLE_NEAR && abs(e->y - press_y) <= DOUBLE_NEAR
                ? EVENT_DOUBLE
                : EVENT_PRESS;

        // A double click ends the pair: a third press starts another.
        last_press = e->kind == EVENT_DOUBLE ? -DOUBLE_CLICK : now;
        press_x    = e->x;
        press_y    = e->y;
    }
    else if(!is && was)
        e->kind = EVENT_RELEASE;
    else if(e->x != last_x || e->y != last_y)
        e->kind = EVENT_MOVE;
    else
        return false;

    last_x = e->x;
    last_y = e->y;
    return true;
}

void input_next(event *e, unsigned milliseconds)
{
    int64_t until = dos64_ticks() + milliseconds;

    for(;;)
    {
        int64_t key = dos64_keyboard_read();

        if(key >= 0)
        {
            *e = (event){.kind = EVENT_KEY, .x = last_x, .y = last_y, .key = (uint16_t)key, .shift = shift_state()};
            return;
        }

        if(mouse_event(e)) return;

        if(dos64_ticks() >= until) break;

        dos64_sleep(10);
    }

    *e = (event){.kind = EVENT_NONE, .x = last_x, .y = last_y};
}
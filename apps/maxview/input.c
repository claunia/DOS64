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

static int64_t double_click = 400;  ///< Milliseconds within which a second press is a double click.
#define DOUBLE_NEAR 4               ///< Pixels it may be from the first.

static int     last_x = -1, last_y = -1;
static int64_t last_press = -100000;  ///< When the last press that may start a double click came.
static int     press_x, press_y;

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

/// Events the mouse made between two looks, given out one at a time.
static event pending[8];
static int   pending_count, pending_next;
static bool  down;  ///< The left button, as the events given out have it.

/** A press or a release, a press a double click when it comes soon after the last one near it. */
static void queue_button(bool press, int x, int y, unsigned buttons, unsigned shift)
{
    if(pending_count == (int)(sizeof(pending) / sizeof(pending[0]))) return;

    event *e = &pending[pending_count++];

    *e = (event){.kind = press ? EVENT_PRESS : EVENT_RELEASE, .x = x, .y = y, .buttons = buttons, .shift = shift};

    if(press)
    {
        int64_t now = dos64_ticks();

        if(now - last_press < double_click && abs(x - press_x) <= DOUBLE_NEAR && abs(y - press_y) <= DOUBLE_NEAR)
            e->kind = EVENT_DOUBLE;

        // A double click ends the pair: a third press starts another.
        last_press = e->kind == EVENT_DOUBLE ? -100000 : now;
        press_x    = x;
        press_y    = y;
    }

    down = press;
}

/**
 * What the mouse did since the last look, or false when nothing. The button's presses and releases are counted by
 * DOS64 between looks, so that a click quicker than a look is not lost.
 */
static bool mouse_event(event *e)
{
    if(pending_next < pending_count)
    {
        *e = pending[pending_next++];
        return true;
    }

    pending_count = pending_next = 0;

    dos64_mouse_status status;
    dos64_mouse_count  presses = {0}, releases = {0};

    if(dos64_mouse_get_status(&status) < 0) return false;

    dos64_mouse_presses(0, &presses);
    dos64_mouse_releases(0, &releases);

    unsigned shift = shift_state();
    int      p = presses.count, r = releases.count;

    // The transitions in turn, from the state the last events left.
    while(p > 0 || r > 0)
    {
        if(!down && p > 0)
        {
            queue_button(true, presses.x, presses.y, status.buttons, shift);
            p--;
        }
        else if(down && r > 0)
        {
            queue_button(false, releases.x, releases.y, status.buttons, shift);
            r--;
        }
        else
            break;
    }

    if(pending_count)
    {
        last_x = status.x;
        last_y = status.y;
        *e     = pending[pending_next++];
        return true;
    }

    if(status.x == last_x && status.y == last_y) return false;

    *e     = (event){.kind = EVENT_MOVE, .x = status.x, .y = status.y, .buttons = status.buttons, .shift = shift};
    last_x = status.x;
    last_y = status.y;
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
            // The extended keys, as the arrows and Home, come with E0h for a character: the same as the keypad's.
            if((key & 0xFF) == 0xE0 && (key >> 8)) key &= 0xFF00;

            *e = (event){.kind = EVENT_KEY, .x = last_x, .y = last_y, .key = (uint16_t)key, .shift = shift_state()};
            return;
        }

        if(mouse_event(e)) return;

        if(dos64_ticks() >= until) break;

        dos64_sleep(10);
    }

    *e = (event){.kind = EVENT_NONE, .x = last_x, .y = last_y};
}

void input_double_click(unsigned milliseconds) { double_click = milliseconds; }
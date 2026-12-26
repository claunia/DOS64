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
 * @brief SAPPHIRE's host backend for input: polls the keyboard and mouse through DOS64's calls and feeds the
 * portable event queue of lib/sapphire.
 *
 * Grown from MAXVIEW's input.c (D402). The double-click detection and event queuing are portable, in
 * lib/sapphire/src/window.c; this file only reads the hardware.
 */

#include <stdlib.h>
#include <threads.h>

#include <dos64.h>

#include "sap_window.h"

#include "input.h"

static unsigned shift_state(void)
{
    int64_t  flags = dos64_keyboard_state(-1);
    unsigned shift = 0;

    if(flags < 0) return 0;

    if(flags & 0x03) shift |= SAP_MOD_SHIFT;
    if(flags & 0x04) shift |= SAP_MOD_CTRL;
    if(flags & 0x08) shift |= SAP_MOD_ALT;

    return shift;
}

void host_input_poll(sap_event_queue *q, unsigned milliseconds)
{
    int64_t until = dos64_ticks() + milliseconds;

    for(;;)
    {
        int64_t key = dos64_keyboard_read();

        if(key >= 0)
        {
            /* The extended keys, as the arrows and Home, come with E0h for a character: the same as the keypad's. */
            if((key & 0xFF) == 0xE0 && (key >> 8)) key &= 0xFF00;

            sap_event_queue_key(q, (uint16_t)key, (uint8_t)shift_state(), 0, 0);
            return;
        }

        /* What the mouse did since the last look. The button's presses and releases are counted by DOS64 between
         * looks, so that a click quicker than a look is not lost. */
        dos64_mouse_status status;
        dos64_mouse_count  presses = {0}, releases = {0};

        if(dos64_mouse_get_status(&status) >= 0)
        {
            dos64_mouse_presses(0, &presses);
            dos64_mouse_releases(0, &releases);

            unsigned shift = shift_state();
            int      p = presses.count, r = releases.count;
            bool     down = false;

            /* The transitions in turn. */
            while(p > 0 || r > 0)
            {
                if(!down && p > 0)
                {
                    sap_event_queue_press(q, presses.x, presses.y, (uint8_t)status.buttons, (uint8_t)shift,
                                          dos64_ticks());
                    p--;
                    down = true;
                }
                else if(down && r > 0)
                {
                    sap_event_queue_release(q, releases.x, releases.y, (uint8_t)status.buttons, (uint8_t)shift);
                    r--;
                    down = false;
                }
                else
                    break;
            }

            /* The position, or a button transition the counts brought, even at the screen's corner. */
            if(status.x != 0 || status.y != 0 || status.buttons != 0 || presses.count || releases.count)
                sap_event_queue_move(q, status.x, status.y, (uint8_t)status.buttons, (uint8_t)shift);
        }

        if(!sap_event_queue_empty(q)) return;

        if(dos64_ticks() >= until) break;

        /* Sleeps a millisecond between polls, letting the other programs' coroutines run (D253). */
        const struct timespec pause = {0, 1000000};
        thrd_sleep(&pause, NULL);
    }
}

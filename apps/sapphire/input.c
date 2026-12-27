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
 * @brief SAPPHIRE's host backend for input: polls the keyboard and mouse through DOS64's calls and routes each
 *        event to the program it is for (D253).
 *
 * Grown from MAXVIEW's input.c (D402). The double-click detection and event queuing are portable, in
 * lib/sapphire/src/window.c; this file only reads the hardware and hands each event to the router in host.c.
 */

#include <stdlib.h>
#include <threads.h>

#include <dos64.h>

#include "sap_window.h"

#include "input.h"

/* ----- Ctrl+C (D411). The kernel's break check takes a Ctrl+C waiting in the type-ahead buffer at a console
 * system call and, the program having no Ctrl+C handler, ends it: SAPPHIRE would drop back to the prompt. The
 * handler below keeps the session and notes the key; the poll loop gives the program the key event it would
 * have received. Key event mode (D252) would keep the word out of the buffer too, but the mode is global while
 * SAPPHIRE lives, and the DOS programs MAXVIEW runs as children read that buffer, so they would go deaf. */

#define KEY_CTRL_C 0x2E03  ///< Ctrl+C as the layout gives it: C's scan code << 8 | 'c' & 0x1F.

static volatile bool ctrl_c_taken;  ///< The kernel's Ctrl+C handler ran; the poll loop owes the program the key.

/** The kernel calls this for a Ctrl+C (and Ctrl+Break) its break check took, in the middle of a system call, so
 *  it only takes note; returning 1 lets the session go on instead of ending it. */
static int on_ctrl_c(void)
{
    ctrl_c_taken = true;

    return 1;
}

void host_input_ctrl_c(void) { dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_ctrl_c); }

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

void host_input_poll(host_program *p, unsigned milliseconds)
{
    int64_t until = dos64_ticks() + milliseconds;

    for(;;)
    {
        /* A Ctrl+C the break check took reaches the program as the key it was, through the same router. */
        if(ctrl_c_taken)
        {
            ctrl_c_taken = false;
            host_route_key(p, KEY_CTRL_C, SAP_MOD_CTRL);
        }

        int64_t key = dos64_keyboard_read();

        if(key >= 0)
        {
            /* The extended keys, as the arrows and Home, come with E0h for a character: the same as the keypad's. */
            if((key & 0xFF) == 0xE0 && (key >> 8)) key &= 0xFF00;

            host_route_key(p, (uint16_t)key, (uint8_t)shift_state());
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
            int      pc = presses.count, rc = releases.count;
            bool     down = false;

            /* The transitions in turn. */
            while(pc > 0 || rc > 0)
            {
                if(!down && pc > 0)
                {
                    host_route_press(p, presses.x, presses.y, (uint8_t)status.buttons, (uint8_t)shift,
                                     dos64_ticks());
                    pc--;
                    down = true;
                }
                else if(down && rc > 0)
                {
                    host_route_release(p, releases.x, releases.y, (uint8_t)status.buttons, (uint8_t)shift);
                    rc--;
                    down = false;
                }
                else
                    break;
            }

            /* The position, or a button transition the counts brought, even at the screen's corner. */
            if(status.x != 0 || status.y != 0 || status.buttons != 0 || presses.count || releases.count)
                host_route_move(p, status.x, status.y, (uint8_t)status.buttons, (uint8_t)shift);

            /* The pointer follows the mouse and is put back on top of whatever was drawn since the last look. */
            host_pointer_refresh(p, status.x, status.y);
        }

        if(host_input_waiting(p)) return;

        if(dos64_ticks() >= until) break;

        /* Sleeps a millisecond between polls, letting the other programs' coroutines run (D253). */
        const struct timespec pause = {0, 1000000};
        thrd_sleep(&pause, NULL);
    }
}

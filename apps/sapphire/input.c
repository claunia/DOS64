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

/* ----- The keyboard in key event mode (D252, D411). Keys go through the layout, the locks and the access
 * aids as ever, but what they give is queued as key events for dos64_keyboard_keys() instead of the
 * type-ahead buffer: the kernel's break check never sees a Ctrl+C, so it neither echoes ^C on the screen
 * nor ends the session, and the key reaches the program as the event it was, with nothing synthesized. The
 * mode is the whole session's and ends with it; a DOS program run at the command line reads the type-ahead
 * buffer, so host_exec_dos() leaves the mode while it runs. Ctrl+Break is still a break in this mode, as
 * DOS64 documents it. */

/** The shift state a DOS64_KEY_* word gives, as SAP_MOD_*. */
static unsigned shift_bits(uint32_t shifts)
{
    unsigned shift = 0;

    if(shifts & 0x03) shift |= SAP_MOD_SHIFT;
    if(shifts & 0x04) shift |= SAP_MOD_CTRL;
    if(shifts & 0x08) shift |= SAP_MOD_ALT;

    return shift;
}

static unsigned shift_state(void)
{
    int64_t flags = dos64_keyboard_state(-1);

    if(flags < 0) return 0;

    return shift_bits((uint32_t)flags);
}

/** Puts the keyboard in key event mode (D252) and empties the type-ahead buffer: what was typed before the
 *  mode took over waits there, where the mode never looks, and a Ctrl+C among it the break check would
 *  still take at the next console-group call. Called once at start-up and after each DOS program run at
 *  the command line (D411). */
void host_input_keys(void)
{
    dos64_keyboard_raw(DOS64_KEYBOARD_MODE_KEYS);
    dos64_console_flush();
}

void host_input_poll(host_program *p, unsigned milliseconds)
{
    int64_t until = dos64_ticks() + milliseconds;

    for(;;)
    {
        /* The key events that key event mode queued, each press with the word the layout gave it. Releases
         * and the presses that gave no word (the shift keys alone) are not routed, as the type-ahead buffer
         * never gave them either; a dead key's extra words come as events of their own and are routed too. */
        dos64_key_event events[8];
        int64_t         count  = dos64_keyboard_keys(events, 8, 0);
        bool            routed = false;

        for(int64_t i = 0; i < count; i++)
        {
            const dos64_key_event *e = &events[i];

            if((e->flags & DOS64_KEY_EVENT_RELEASED) || !e->word) continue;

            uint16_t word = e->word;

            /* The extended keys, as the arrows and Home, come with E0h for a character: the same as the keypad's.
             * Only a key sent with an E0 prefix: on another, E0h is a character of the code page, as Cyrillic's
             * or Greek's. */
            if((word & 0xFF) == 0xE0 && (word >> 8) && (e->key & 0x80) && !(e->flags & DOS64_KEY_EVENT_CHARACTER))
                word &= 0xFF00;

            host_route_key(p, word, (uint8_t)shift_bits(e->shifts));
            routed = true;
        }

        if(routed) return;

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
            /* The button state at the last look, which the counts alone do not give: the replay starts from
             * it and alternates, so a release counted in a look of its own is replayed too (D434). */
            static uint32_t last_buttons = 0;
            bool     down = (last_buttons & DOS64_MOUSE_LEFT) != 0;

            /* The transitions in turn. A replayed press carries the left button down and a replayed release
             * carries it up, whatever the polled state is: a click quicker than a look has already ended when
             * it is replayed, and stamping it with the polled state would hand the programs a press with the
             * button up, which they ignore (D434). */
            while(pc > 0 || rc > 0)
            {
                if(!down && pc > 0)
                {
                    host_route_press(p, presses.x, presses.y, (uint8_t)(status.buttons | DOS64_MOUSE_LEFT),
                                     (uint8_t)shift, dos64_ticks());
                    pc--;
                    down = true;
                }
                else if(down && rc > 0)
                {
                    host_route_release(p, releases.x, releases.y,
                                       (uint8_t)(status.buttons & ~DOS64_MOUSE_LEFT), (uint8_t)shift);
                    rc--;
                    down = false;
                }
                else
                    break;
            }

            last_buttons = status.buttons;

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

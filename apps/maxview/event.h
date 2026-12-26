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
 * @file event.h
 * @brief MAXVIEW's input events, translated from Sapphire's sap_event (D404).
 *
 * Sapphire delivers sap_event's through sap_event_wait(); MAXVIEW's windows and dialogs work with the simpler
 * event type here, which classes mouse button changes as presses, releases, double clicks and moves, as GEM's
 * evnt_multi() with MU_BUTTON does. Modal loops (dragging a slider, the file viewer) call event_next() directly,
 * as GEM applications call evnt_multi() inside form_do() and graf_dragbox().
 */

#ifndef MAXVIEW_EVENT_H
#define MAXVIEW_EVENT_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        EVENT_NONE,
        EVENT_KEY,
        EVENT_PRESS,
        EVENT_DOUBLE,
        EVENT_RELEASE,
        EVENT_MOVE,
    } event_kind;

#define INPUT_SHIFT 0x01
#define INPUT_CTRL  0x02
#define INPUT_ALT   0x04

    typedef struct
    {
        event_kind kind;
        int        x, y;
        unsigned   buttons;
        uint16_t   key;
        unsigned   shift;
        sap_window *window;  ///< The host's window the event is for, when it names one (D253).
    } event;

    /** Resets the translation state: no button down, no press remembered. */
    void event_init(void);

    /** Waits up to @p milliseconds for a Sapphire event on @p h and translates it into @p e; EVENT_NONE when none
     *  came. Mouse button changes become EVENT_PRESS, EVENT_DOUBLE, EVENT_RELEASE or EVENT_MOVE. */
    void event_next(sap_handle *h, event *e, unsigned milliseconds);

    /** Translates an already-waited Sapphire event into @p e, with the same button tracking event_next()
     *  keeps, so the main loop and the modal loops see one consistent stream of presses, double clicks,
     *  releases and moves. Kinds this translation does not carry (menus, redraws, window events) give
     *  EVENT_NONE. */
    void event_translate(const sap_event *se, event *e);

    /** Sets how soon a second press must come to make a double click. */
    void event_double_click(unsigned milliseconds);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_EVENT_H

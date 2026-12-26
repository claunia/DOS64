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
 * @file event.c
 * @brief MAXVIEW's input events, translated from Sapphire's sap_event (D404).
 *
 * Double-click detection uses dos64_ticks(), the millisecond clock, as GEM's evnt_multi() does with its own timer.
 */

#include <stdlib.h>

#include <dos64.h>

#include "event.h"

#define DOUBLE_NEAR 4  ///< Pixels a second press may move from the first and still be a double click.

static int64_t double_click_ms = 400;

static int     last_x = -1, last_y = -1;
static int64_t last_press = -100000;
static int     press_x, press_y;
static bool    button_down;

void event_init(void)
{
    last_x = last_y = -1;
    last_press      = -100000;
    button_down     = false;
}

static unsigned translate_modifiers(uint8_t sap_mods)
{
    unsigned shift = 0;
    if(sap_mods & SAP_MOD_SHIFT) shift |= INPUT_SHIFT;
    if(sap_mods & SAP_MOD_CTRL)  shift |= INPUT_CTRL;
    if(sap_mods & SAP_MOD_ALT)   shift |= INPUT_ALT;
    return shift;
}

void event_translate(const sap_event *se, event *e)
{
    *e = (event){.kind = EVENT_NONE, .x = last_x, .y = last_y, .window = se->window};

    switch(se->kind)
    {
        case SAP_EVENT_KEY:
            e->kind  = EVENT_KEY;
            e->key   = se->key;
            e->shift = translate_modifiers(se->modifiers);
            e->x     = last_x;
            e->y     = last_y;
            break;

        case SAP_EVENT_MOUSE:
            e->x       = se->x;
            e->y       = se->y;
            e->buttons = se->buttons;
            e->shift   = translate_modifiers(se->modifiers);

            /* Detect press, release, double-click and move from the button state change. */
            bool now_down = (se->buttons & SAP_MOUSE_LEFT) != 0;

            if(now_down && !button_down)
            {
                int64_t now = dos64_ticks();

                e->kind = EVENT_PRESS;

                /* Double-click: a second press soon after, near the first. */
                if(last_press > 0 && now - last_press < double_click_ms && abs(se->x - press_x) <= DOUBLE_NEAR &&
                   abs(se->y - press_y) <= DOUBLE_NEAR)
                {
                    e->kind   = EVENT_DOUBLE;
                    last_press = -100000;
                }
                else
                {
                    last_press = now;
                    press_x    = se->x;
                    press_y    = se->y;
                }
            }
            else if(!now_down && button_down)
                e->kind = EVENT_RELEASE;
            else
                e->kind = EVENT_MOVE;

            button_down = now_down;
            last_x      = se->x;
            last_y      = se->y;
            break;

        default:
            e->kind = EVENT_NONE;
            break;
    }
}

void event_next(sap_handle *h, event *e, unsigned milliseconds)
{
    sap_event se;
    sap_event_wait(h, &se, milliseconds);
    event_translate(&se, e);
}

void event_double_click(unsigned milliseconds) { double_click_ms = milliseconds; }

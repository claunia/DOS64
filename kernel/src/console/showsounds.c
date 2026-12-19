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
 * @file showsounds.c
 * @brief ShowSounds, the access aid that shows the sounds (D237).
 *
 * For each sound, ShowSounds shows the note and the kind of sound in the top left corner of the text screen, in an
 * overlay of the kernel's over whatever is there, for as long as the sound lasts and at least a second; or, when the
 * settings say so, flashes the whole screen, its colours swapped for a moment. The aids' own sounds show what they are
 * (a siren up or down, a high or a low beep); a program's beep of half a second or longer shows the note alone. Text
 * modes show them, those of the VDM's programs included, which share the console's cells; graphics modes do not.
 */

#include "console/showsounds.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/work.h"
#include "dev/timer.h"

#define NOTE_LEAST 1000  ///< Milliseconds the symbol shows at least.
#define FLASH_MS   150   ///< Milliseconds the screen stays flashed.
#define NOTE_COLOR 0x70  ///< Black on light grey, to stand out over any screen.

static volatile access_shown wanted;  ///< The symbol to show, or ACCESS_SHOWN_NONE.
static volatile bool         flash;   ///< The screen is to flash.
static volatile uint64_t     until;   ///< When the symbol or the flash goes; 0 when none shows.
static bool                  hooked;

static void apply_work(void *argument)
{
    (void)argument;

    if(until && (wanted != ACCESS_SHOWN_NONE || flash))
    {
        if(flash)
            screen_set_flash(true);
        else
        {
            uint8_t  glyphs[2];
            uint16_t cells[2];

            access_shown_glyphs(wanted, glyphs);
            cells[0] = (uint16_t)(NOTE_COLOR << 8 | glyphs[0]);
            cells[1] = (uint16_t)(NOTE_COLOR << 8 | glyphs[1]);
            screen_set_overlay(SCREEN_OVERLAY_SOUNDS, 0, 0, cells, 2, -1);
        }

        return;
    }

    screen_set_flash(false);
    screen_set_overlay(SCREEN_OVERLAY_SOUNDS, 0, 0, 0, 0, -1);
}

static void tick(uint64_t ticks)
{
    if(until && ticks >= until)
    {
        until  = 0;
        wanted = ACCESS_SHOWN_NONE;
        flash  = false;
        work_defer(apply_work, 0);
    }
}

void showsounds_show(access_shown shown, uint32_t milliseconds)
{
    const access_settings *s = keyboard_access_settings();

    if(shown == ACCESS_SHOWN_NONE || (!s->show_note && !s->show_flash)) return;

    if(!hooked) hooked = timer_on_tick(tick);

    if(!hooked) return;

    // The flash takes the place of the symbol, as AccessDOS had one or the other.
    flash  = s->show_flash;
    wanted = shown;
    until  = timer_ticks() + (flash ? FLASH_MS : milliseconds > NOTE_LEAST ? milliseconds : NOTE_LEAST);
    work_defer(apply_work, 0);
}

void showsounds_beep(uint32_t milliseconds)
{
    if(milliseconds >= SHOWSOUNDS_OTHER_MS) showsounds_show(ACCESS_SHOWN_OTHER, milliseconds);
}
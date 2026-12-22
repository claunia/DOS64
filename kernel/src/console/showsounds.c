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
#include "arch/cpu.h"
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

// A program's beep: shown only once it has sounded SHOWSOUNDS_OTHER_MS, judged by how long it sounds, not by how long
// it was asked for, as a program may ask for a long tone and stop it (RBASIC's music does).
static volatile uint64_t beep_from;      ///< When the beep started.
static volatile uint64_t beep_to;        ///< When it ends, as asked, or when it was stopped.
static volatile bool     beep_pending;   ///< It has not sounded long enough to be shown yet.
static volatile uint64_t beep_shown_at;  ///< When its symbol was shown; 0 when it shows none.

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
        until         = 0;
        wanted        = ACCESS_SHOWN_NONE;
        flash         = false;
        beep_shown_at = 0;
        work_defer(apply_work, 0);
    }

    // A beep that has sounded long enough, and still sounds, is shown until it ends.
    if(beep_pending && ticks >= beep_from + SHOWSOUNDS_OTHER_MS)
    {
        beep_pending = false;

        if(ticks < beep_to)
        {
            showsounds_show(ACCESS_SHOWN_OTHER, (uint32_t)(beep_to - ticks));
            beep_shown_at = ticks;
        }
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
    if(!hooked) hooked = timer_on_tick(tick);

    if(!hooked) return;

    uint64_t flags = cpu_save_flags_and_disable();
    uint64_t now   = timer_ticks();

    beep_from    = now;
    beep_to      = now + milliseconds;
    beep_pending = milliseconds >= SHOWSOUNDS_OTHER_MS;
    cpu_restore_flags(flags);
}

void showsounds_beep_stop(void)
{
    uint64_t flags = cpu_save_flags_and_disable();
    uint64_t now   = timer_ticks();

    beep_pending = false;
    beep_to      = now;

    // The beep's own symbol, not an aid's that took its place, goes once it has shown its least.
    if(beep_shown_at && wanted == ACCESS_SHOWN_OTHER && !flash)
    {
        uint64_t least = beep_shown_at + NOTE_LEAST;

        until = now > least ? now : least;
    }

    cpu_restore_flags(flags);
}
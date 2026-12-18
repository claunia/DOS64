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
 * @file beep.c
 * @brief Beeps: a tone for a while, for DOS64_SYS_AUDIO_BEEP and the console's bell (D167, D168).
 *
 * The PC speaker is PIT channel 2's square wave, gated to it through port 61h. A beep sounds until its time is up,
 * which the timer's tick checks, or until another beep replaces it; the caller does not wait. Whether a speaker is
 * connected cannot be known, so the first sound card plays each beep too, its device held playing until a while after
 * the last beep; starting and releasing it are deferred work, outside interrupts.
 */

#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "audio/audio.h"
#include "audio/beep.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/pit.h"
#include "dev/timer.h"

#define BEEP_MIN_HZ 20
#define BEEP_MAX_HZ 20000
#define BEEP_MAX_MS 10000
#define CARD_HOLD   250  ///< How long the sound card stays held after a beep, for the next one, in milliseconds.

static volatile uint64_t beep_until;  ///< When the beep sounding ends, in timer ticks; 0 when none sounds.
static volatile uint64_t card_until;  ///< When the sound card is let go; 0 when it is not held.
static volatile uint32_t generation;  ///< Counts the beeps: deferred work for an older one does nothing.
static uint32_t          card_hz, card_ms;
static bool              hooked;

static void card_start(void *argument)
{
    if((uint32_t)(uintptr_t)argument == generation) audio_beep(card_hz, card_ms);
}

static void card_release(void *argument)
{
    if((uint32_t)(uintptr_t)argument == generation) audio_beep_release();
}

static void beep_tick(uint64_t ticks)
{
    if(beep_until && ticks >= beep_until)
    {
        beep_until = 0;
        pit_speaker_off();
    }

    if(card_until && ticks >= card_until)
    {
        card_until = 0;
        work_defer(card_release, (void *)(uintptr_t)generation);
    }
}

void beep(uint32_t hz, uint32_t milliseconds)
{
    uint64_t flags = cpu_save_flags_and_disable();

    if(!hooked) hooked = timer_on_tick(beep_tick);

    bool sounds = hz >= BEEP_MIN_HZ && hz <= BEEP_MAX_HZ && milliseconds && hooked;

    if(milliseconds > BEEP_MAX_MS) milliseconds = BEEP_MAX_MS;

    if(!sounds)
    {
        beep_until = 0;
        pit_speaker_off();
    }
    else
    {
        beep_until = timer_ticks() + milliseconds;
        pit_speaker_on(hz);
    }

    // The sound card: a silence holds it as long, and a while after, for the tone after a pause.
    generation++;
    card_hz    = sounds ? hz : 0;
    card_ms    = milliseconds;
    card_until = hooked ? timer_ticks() + card_ms + CARD_HOLD : 0;
    work_defer(card_start, (void *)(uintptr_t)generation);

    cpu_restore_flags(flags);
}

static int64_t sys_beep(syscall_frame *frame)
{
    beep((uint32_t)SYSCALL_ARG0(frame), (uint32_t)SYSCALL_ARG1(frame));
    return 0;
}

void beep_syscalls_init(void) { syscall_register(DOS64_SYS_AUDIO_BEEP, sys_beep); }
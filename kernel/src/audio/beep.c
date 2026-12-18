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
 * @brief Beeps: the PC speaker sounding a tone for a while, for DOS64_SYS_AUDIO_BEEP and the console's bell (D167).
 *
 * The speaker is PIT channel 2's square wave, gated to it through port 61h. A beep sounds until its time is up, which
 * the timer's tick checks, or until another beep replaces it; the caller does not wait.
 */

#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "audio/beep.h"
#include "core/syscall.h"
#include "dev/pit.h"
#include "dev/timer.h"

#define BEEP_MIN_HZ 20
#define BEEP_MAX_HZ 20000
#define BEEP_MAX_MS 10000

static volatile uint64_t beep_until;  ///< When the beep sounding ends, in timer ticks; 0 when none sounds.
static bool              hooked;

static void beep_tick(uint64_t ticks)
{
    if(beep_until && ticks >= beep_until)
    {
        beep_until = 0;
        pit_speaker_off();
    }
}

void beep(uint32_t hz, uint32_t milliseconds)
{
    uint64_t flags = cpu_save_flags_and_disable();

    if(!hooked) hooked = timer_on_tick(beep_tick);

    if(hz < BEEP_MIN_HZ || hz > BEEP_MAX_HZ || !milliseconds || !hooked)
    {
        beep_until = 0;
        pit_speaker_off();
    }
    else
    {
        beep_until = timer_ticks() + (milliseconds < BEEP_MAX_MS ? milliseconds : BEEP_MAX_MS);
        pit_speaker_on(hz);
    }

    cpu_restore_flags(flags);
}

static int64_t sys_beep(syscall_frame *frame)
{
    beep((uint32_t)SYSCALL_ARG0(frame), (uint32_t)SYSCALL_ARG1(frame));
    return 0;
}

void beep_syscalls_init(void) { syscall_register(DOS64_SYS_AUDIO_BEEP, sys_beep); }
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
 * @file sound.c
 * @brief RBASIC's sound on DOS64: sound/sound.h's output on DOS64's beeps, and QBasic's music clock (D328).
 *
 * A tone plays on DOS64's beeps (D167, D168), on the PC speaker and the first sound card, until the next one or a
 * silence replaces it, up to the beep's 10 seconds. The music clock runs at QBasic's rate, 1193182 / 2048 ticks a
 * second, on dos64_microseconds(), from when the output was made; waiting for it shows the console meanwhile.
 */

#include "dos64/host.h"

#include <dos64.h>

/** The longest tone a beep sounds, in milliseconds (D167). */
#define TONE_MS 10000

static void sound_tone(void *ctx, uint16_t divisor)
{
    (void)ctx;

    if(!divisor) divisor = 1;

    dos64_beep((1193182u + divisor / 2) / divisor, TONE_MS);
}

static void sound_silence(void *ctx)
{
    (void)ctx;
    dos64_beep(0, 0);
}

uint32_t rbd_music_ticks(rbd_host *h)
{
    int64_t  elapsed = dos64_microseconds() - h->music_start;
    uint64_t now     = (uint64_t)elapsed * 1193182u / (2048u * 1000000u);
    uint32_t ticks   = (uint32_t)(now - h->music_ticks);

    h->music_ticks = now;
    return ticks;
}

static uint32_t sound_wait(void *ctx)
{
    rbd_host *h = ctx;

    for(;;)
    {
        uint32_t ticks = rbd_music_ticks(h);

        if(ticks) return ticks;

        rbd_refresh(h);
        dos64_sleep(1);
    }
}

void rbd_sound(rbd_host *h, rbsnd_output *out)
{
    h->music_start = dos64_microseconds();
    h->music_ticks = 0;
    *out           = (rbsnd_output){h, sound_tone, sound_silence, sound_wait};
}
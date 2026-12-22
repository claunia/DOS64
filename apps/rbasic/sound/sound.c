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
 * @brief The music queue, SOUND and BEEP, and the timer's divisors of notes, as measured on QBasic 1.1.
 *
 * QBasic's divisors of the 84 notes were read from what it writes to the timer's channel 2 while it plays N1 to N84;
 * a SOUND's divisor is the timer's clock divided by its frequency. QBasic turns durations into ticks of its music
 * clock as if it ran at 600 a second, 32 times 18.75 (it runs at 582.6): a whole note at T120 is 1200 ticks and lasts
 * 2.06 seconds, as heard from QBasic, and SOUND's ticks of TIMER are 600 / 18.2 ticks of the music clock each.
 */

#include "sound/internal.h"

#include "common/errors.h"

#include <math.h>
#include <string.h>

/* The divisors QBasic programs for N1 (C of octave 0) to N84 (B of octave 6). */
static const uint16_t note_divisors[84] = {
    18356, 17292, 16344, 15297, 14550, 13714, 12829, 12175, 11472, 10847, 10198, 9700, 9108, 8584, 8116, 7648, 7231,
    6818,  6449,  6087,  5736,  5423,  5120,  4830,  4554,  4307,  4058,  3836,  3615, 3418, 3224, 3043, 2875, 2711,
    2560,  2415,  2281,  2153,  2032,  1918,  1810,  1706,  1612,  1521,  1435,  1355, 1280, 1207, 1139, 1075, 1015,
    958,   904,   854,   806,   760,   718,   677,   639,   603,   570,   537,   507,  479,  452,  427,  403,  380,
    359,   338,   319,   301,   285,   269,   253,   239,   226,   213,   201,   190,  179,  169,  159,  150,
};

uint16_t rbsnd_note_divisor(int note) { return note >= 1 && note <= 84 ? note_divisors[note - 1] : 0; }

uint16_t rbsnd_hz_divisor(int frequency)
{ return frequency > 0 ? (uint16_t)(RBSND_TONE_CLOCK / (uint32_t)frequency) : 0; }

void rbsnd_init(rbsnd_state *s, const rbsnd_output *out)
{
    memset(s, 0, sizeof(*s));
    s->out    = out;
    s->octave = 4;
    s->length = 4;
    s->tempo  = 120;
    s->style  = 8;
}

/* ---- The queue -------------------------------------------------------------------------------------------- */

/** Starts the next entry: a tone sounds, a silence stops what sounded. */
static void start_next(rbsnd_state *s)
{
    while(s->count > 0)
    {
        s->current = s->queue[s->head];
        s->head    = (s->head + 1) % RBSND_QUEUE;
        s->count--;
        if(s->current.kind != RBSND_GAP)
        {
            int before = rbsnd_waiting(s) + 1;
            if(s->trigger > 0 && before == s->trigger) s->event = true;
        }
        s->playing = true;
        if(s->current.kind == RBSND_TONE)
            s->out->tone(s->out->ctx, s->current.divisor);
        else
            s->out->silence(s->out->ctx);
        return;
    }
    if(s->playing) s->out->silence(s->out->ctx);
    s->playing = false;
}

int rbsnd_waiting(const rbsnd_state *s)
{
    int n = 0;
    for(size_t i = 0; i < s->count; i++)
        if(s->queue[(s->head + i) % RBSND_QUEUE].kind != RBSND_GAP) n++;
    return n;
}

void rbsnd_advance(rbsnd_state *s, uint32_t ticks)
{
    /* At each tick, what plays goes on or ends, and the queue's next entry starts at once; an entry put in an idle
     * queue starts at the next tick, as QBasic's do. */
    while(ticks > 0)
    {
        if(!s->playing)
        {
            if(s->count == 0) return;
            start_next(s);
            ticks--;
            continue;
        }
        if(ticks < s->current.ticks)
        {
            s->current.ticks -= ticks;
            return;
        }
        ticks -= s->current.ticks;
        start_next(s);
    }
}

/** Lets the clock run until the output says it ticked. */
static void wait_tick(rbsnd_state *s) { rbsnd_advance(s, s->out->wait(s->out->ctx)); }

/** Puts entries in the queue, waiting while it is full. */
static void put(rbsnd_state *s, const rbsnd_entry *e, size_t n)
{
    for(size_t i = 0; i < n; i++)
    {
        if(e[i].ticks == 0) continue;
        while(s->count == RBSND_QUEUE) wait_tick(s);
        s->queue[(s->head + s->count) % RBSND_QUEUE] = e[i];
        s->count++;
    }
}

void rbsnd_queue_item(rbsnd_state *s, const rbsnd_entry *e, size_t n)
{
    put(s, e, n);
    s->last_entries = 0;
    for(size_t i = 0; i < n; i++) s->last_entries += e[i].ticks > 0;
}

void rbsnd_finish(rbsnd_state *s, bool queued)
{
    if(s->background || !queued) return;
    /* In the foreground a statement returns once its last note or pause is the next to sound: what came before it has
     * sounded, but for the silence that ends a note. */
    for(;;)
    {
        size_t left = s->count;
        if(left > s->last_entries)
            wait_tick(s);
        else if(left == s->last_entries && left > 0 && s->playing && s->current.kind != RBSND_GAP)
            wait_tick(s);
        else
            return;
    }
}

void rbsnd_stop(rbsnd_state *s)
{
    s->count = 0;
    s->head  = 0;
    if(s->playing) s->out->silence(s->out->ctx);
    s->playing = false;
}

/* ---- SOUND, BEEP, PLAY(n), ON PLAY ------------------------------------------------------------------------- */

uint32_t rbsnd_seconds_ticks(double seconds) { return (uint32_t)floor(seconds * RBSND_DURATION_HZ + 0.5); }

int rbsnd_sound(rbsnd_state *s, int frequency, double duration)
{
    if(duration < 0 || duration >= 65535.5) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(duration == 0)
    {
        rbsnd_stop(s);
        return RB_OK;
    }
    if(frequency < 37) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    rbsnd_entry e = {RBSND_TONE, rbsnd_hz_divisor(frequency), rbsnd_seconds_ticks(duration / 18.2)};
    rbsnd_queue_item(s, &e, 1);
    /* In the foreground SOUND returns once no more than itself waits. */
    if(!s->background)
        while(s->count > 1) wait_tick(s);
    return RB_OK;
}

int rbsnd_beep(rbsnd_state *s)
{
    /* BEEP waits for the music, then sounds by itself. */
    while(s->playing || s->count) wait_tick(s);
    rbsnd_entry e = {RBSND_TONE, rbsnd_hz_divisor(800), rbsnd_seconds_ticks(0.25)};
    put(s, &e, 1);
    while(s->playing || s->count) wait_tick(s);
    return RB_OK;
}

int rbsnd_notes(const rbsnd_state *s, int n, rb_integer *out)
{
    (void)n;
    *out = (rb_integer)rbsnd_waiting(s);
    return RB_OK;
}

int rbsnd_on_play(rbsnd_state *s, int n)
{
    if(n < 1 || n > 32) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    s->trigger = n;
    s->event   = false;
    return RB_OK;
}

bool rbsnd_take_event(rbsnd_state *s)
{
    bool e   = s->event;
    s->event = false;
    return e;
}
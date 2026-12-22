// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file host.c
 * @brief RBASIC's host on DOS64: the console's keyboard, clock, bell and fonts, and Ctrl+Break (D328).
 *
 * The keyboard is polled, as MAXVIEW's is: what DOS64 has typed goes into the host's own queue, so that SLEEP can tell
 * a key typed while it waits from one that was waiting already, and leave both to be read. Waits poll every 10
 * milliseconds and show the console meanwhile.
 */

#include "dos64/host.h"

#include <dos64.h>
#include <stdlib.h>
#include <string.h>

/** The console's bell, as DOS64's console sounds BEL (D167). */
#define BELL_HZ 896
#define BELL_MS 120

static volatile bool break_pressed;
static volatile bool screen_written;

/**
 * Ctrl+Break and Ctrl+C: noted for the interpreter, which stops at its next statement. DOS64 has written ^C on the
 * screen before it calls the handler, where the console's page shows: the page is shown again whole.
 */
static int on_break(void)
{
    break_pressed  = true;
    screen_written = true;
    return 1;
}

bool rbd_screen_written(void)
{
    bool was       = screen_written;
    screen_written = false;
    return was;
}

/** A critical error fails the call, which returns its error to the program, as QBasic's handler did. */
static int on_critical(const dos64_critical_error *error)
{
    (void)error;
    return DOS64_CRITICAL_FAIL;
}

bool rbd_init(rbd_host *h)
{
    memset(h, 0, sizeof(*h));
    h->shown_mode    = -1;
    h->mouse_buttons = -1;
    h->poll_every    = 64;
    h->saved         = malloc(sizeof(dos64_video_state));

    if(!h->saved) return false;

    dos64_video_save_restore(h->saved, 1);
    dos64_video_get_palette(h->dos_palette);
    dos64_video_get_dac(0, 16, (dos64_rgb *)h->dos_dac);
    dos64_video_get_font(8, h->font8);
    dos64_video_get_font(16, h->font16);

    // The 14-line cells of the 350-line modes take the middle 14 lines of the 16-line glyphs, as DOS64's do (D021).
    for(int i = 0; i < 256; i++) memcpy(h->font14 + i * 14, h->font16 + i * 16 + 1, 14);

    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break);
    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)on_critical);
    return true;
}

bool rbd_breaking(void) { return break_pressed; }

bool rbd_break(rbd_host *h)
{
    bool was      = break_pressed;
    break_pressed = false;
    h->break_told = false;
    return was;
}

/** In the IDE, a Ctrl+Break not yet given to the keyboard's reader: RBS_KEY_BREAK, once. */
static bool break_key(rbd_host *h)
{
    if(!h->ide || !break_pressed || h->break_told) return false;

    h->break_told = true;
    return true;
}

/* ---- The keyboard ----------------------------------------------------------------------------------------------- */

/** A key word of DOS64's, scan code and character, as the console takes it. */
static int translate(int64_t word)
{
    int c = (int)(word & 0xFF), scan = (int)(word >> 8 & 0xFF);

    if(c == 0 || (c == 0xE0 && scan != 0)) return RBS_KEY_EXT | scan;

    return c;
}

/** Takes what DOS64 has typed into the host's queue. */
static void take_keys(rbd_host *h)
{
    for(;;)
    {
        int64_t word = dos64_keyboard_read();

        if(word < 0) return;

        // A word of 0 is Ctrl+Break's, which the handler has seen.
        if(word == 0) continue;

        h->scan_code = (uint8_t)(word >> 8);

        if(h->key_count < RBD_KEYS) h->keys[(h->key_head + h->key_count++) % RBD_KEYS] = translate(word);
    }
}

static bool next_key(rbd_host *h, int *key)
{
    take_keys(h);

    if(!h->key_count) return false;

    *key        = h->keys[h->key_head];
    h->key_head = (h->key_head + 1) % RBD_KEYS;
    h->key_count--;
    return true;
}

static bool key_read(void *ctx, int *key)
{
    if(break_key(ctx))
    {
        *key = RBS_KEY_BREAK;
        return true;
    }

    return next_key(ctx, key);
}

int rbd_wait_key(rbd_host *h)
{
    int key;

    rbd_show(h);

    for(;;)
    {
        // Ctrl+Break stops the program while it waits, as it does between statements; in the IDE, the wait is told,
        // and the program stops at its next statement.
        if(break_key(h)) return RBS_KEY_BREAK;

        if(break_pressed && !h->ide) rbd_stop(h);

        if(next_key(h, &key)) break;

        rbd_refresh(h);
        dos64_sleep(10);
    }

    return key;
}

static int key_wait(void *ctx) { return rbd_wait_key(ctx); }

static void key_sleep(void *ctx, long milliseconds)
{
    rbd_host *h     = ctx;
    int64_t   start = dos64_ticks();

    rbd_show(h);
    take_keys(h);

    // Keys already waiting do not end it: one typed from now on does.
    unsigned before = h->key_count;

    for(;;)
    {
        take_keys(h);

        if(break_pressed)
        {
            if(h->ide) return;

            rbd_stop(h);
        }

        if(h->key_count > before || h->key_count == RBD_KEYS) return;

        if(milliseconds >= 0 && dos64_ticks() - start >= milliseconds) return;

        rbd_refresh(h);
        dos64_sleep(10);
    }
}

/* ---- The clock -------------------------------------------------------------------------------------------------- */

static void clock_now(void *ctx, rbs_datetime *now)
{
    (void)ctx;
    dos64_time t = {0};

    dos64_get_time(&t);
    *now = (rbs_datetime){t.year, t.month, t.day, t.hour, t.minute, t.second, t.hundredths};
}

static int clock_set(const rbs_datetime *value, bool date)
{
    dos64_time t = {0};

    dos64_get_time(&t);

    if(date)
    {
        t.year  = (uint16_t)value->year;
        t.month = (uint8_t)value->month;
        t.day   = (uint8_t)value->day;
    }
    else
    {
        t.hour       = (uint8_t)value->hour;
        t.minute     = (uint8_t)value->minute;
        t.second     = (uint8_t)value->second;
        t.hundredths = 0;
    }

    return dos64_set_time(&t) < 0 ? RB_ERR_ILLEGAL_FUNCTION_CALL : RB_OK;
}

static int clock_set_date(void *ctx, const rbs_datetime *date)
{
    (void)ctx;
    return clock_set(date, true);
}

static int clock_set_time(void *ctx, const rbs_datetime *time)
{
    (void)ctx;
    return clock_set(time, false);
}

static void bell(void *ctx)
{
    (void)ctx;
    dos64_beep(BELL_HZ, BELL_MS);
}

void rbd_env(rbd_host *h, rbs_env *env)
{
    memset(env, 0, sizeof(*env));
    env->keyboard = (rbs_keyboard){h, key_read, key_wait, key_sleep};
    env->clock    = (rbs_clock){h, clock_now, clock_set_date, clock_set_time};
    env->beep_ctx = h;
    env->beep     = bell;
    env->font8    = h->font8;
    env->font14   = h->font14;
    env->font16   = h->font16;
}
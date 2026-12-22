// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file hw.c
 * @brief The model of the PC's callbacks on DOS64 (D327, D332): the clock, the keyboard's flags and scan codes,
 *        Ctrl+Break and the mouse.
 *
 * DOS64's mouse speaks INT 33h's virtual coordinates (D066): a graphics mode's pixels, 640 across in the modes 320
 * pixels wide, and eight a character cell in text modes, sixteen across in 40 columns. The model wants the screen's
 * own units, which these callbacks turn them into for the console's mode, as the display shows it in DOS64's mode of
 * the same resolution. DOS64 has no joystick yet, so the model's joystick is none.
 */

#include "dos64/host.h"

#include <dos64.h>

/** How many virtual units make one of the screen's, across and down. */
static void mouse_scale(const rbd_host *h, int *sx, int *sy)
{
    const rbs_console *c = h->console;

    *sx = 1;
    *sy = 1;

    if(!c) return;

    if(c->mode == 0)
    {
        *sx = c->cols == 40 ? 16 : 8;
        *sy = 8;
    }
    else if(c->gfx && c->gfx->mode && c->gfx->mode->width == 320)
        *sx = 2;
}

static int mouse_buttons(void *ctx)
{
    rbd_host *h = ctx;

    if(h->mouse_buttons < 0)
    {
        int64_t n = dos64_mouse_reset();

        h->mouse_buttons = n > 0 ? (int)n : 0;
    }

    return h->mouse_buttons;
}

static void mouse_state(void *ctx, int *x, int *y, unsigned *buttons)
{
    rbd_host          *h = ctx;
    dos64_mouse_status s = {0};
    int                sx, sy;

    if(mouse_buttons(h) == 0 || dos64_mouse_get_status(&s) < 0) s = (dos64_mouse_status){0};

    mouse_scale(h, &sx, &sy);
    *x       = s.x / sx;
    *y       = s.y / sy;
    *buttons = s.buttons & (DOS64_MOUSE_LEFT | DOS64_MOUSE_RIGHT | DOS64_MOUSE_MIDDLE);
}

static void mouse_move(void *ctx, int x, int y)
{
    rbd_host *h = ctx;
    int       sx, sy;

    if(mouse_buttons(h) == 0) return;

    mouse_scale(h, &sx, &sy);
    dos64_mouse_set_position(x * sx, y * sy);
}

static void mouse_show(void *ctx, bool visible)
{
    if(mouse_buttons(ctx) == 0) return;

    if(visible)
        dos64_mouse_show();
    else
        dos64_mouse_hide();
}

static void mouse_motion(void *ctx, int *dx, int *dy)
{
    int32_t x = 0, y = 0;

    if(mouse_buttons(ctx) > 0) dos64_mouse_mickeys(&x, &y);

    *dx = x;
    *dy = y;
}

static uint64_t microseconds(void *ctx)
{
    (void)ctx;
    return (uint64_t)dos64_microseconds();
}

/** The BIOS's flags at 0417h and 0418h: DOS64's shift state has the same bits, and the left Ctrl and Alt above. */
static unsigned shift_flags(void *ctx)
{
    (void)ctx;
    int64_t state = dos64_keyboard_state(-1);

    return state < 0 ? 0 : (unsigned)state & 0x03FFu;
}

static void set_shift_flags(void *ctx, unsigned flags)
{
    (void)ctx;
    dos64_keyboard_state(
        (int)(flags & (DOS64_KEY_SCROLL_LOCK | DOS64_KEY_NUM_LOCK | DOS64_KEY_CAPS_LOCK | DOS64_KEY_INSERT)));
}

static uint8_t scan_code(void *ctx) { return ((rbd_host *)ctx)->scan_code; }

static bool interrupted(void *ctx)
{
    (void)ctx;
    return rbd_breaking();
}

void rbd_hw(rbd_host *h, rbhw_env *env)
{
    *env = (rbhw_env){
        .ctx             = h,
        .microseconds    = microseconds,
        .shift_flags     = shift_flags,
        .set_shift_flags = set_shift_flags,
        .scan_code       = scan_code,
        .interrupted     = interrupted,
        .mouse           = {h, mouse_buttons, mouse_state, mouse_move, mouse_show, mouse_motion},
    };
}

void rbd_attach_hw(rbd_host *h, rbhw *hw) { h->hw = hw; }
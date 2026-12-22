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
 * @file bios.c
 * @brief The services CALL ABSOLUTE's code calls: the video BIOS (INT 10h), the equipment and memory (11h, 12h), the
 *        keyboard (16h), the clock (1Ah), DOS's console and clock (21h) and the mouse driver (33h), and CALL ABSOLUTE
 *        itself (D327).
 *
 * The services work on the console, the graphics part and the callbacks, so that what machine code does shows where
 * the program's own statements show. The mouse driver keeps Microsoft's coordinates, as the driver on the reference
 * machine gave them in each SCREEN mode: 640 across (in steps of 8 in text, of 2 in the 320-pixel modes) and the
 * mode's own lines down (8 a text row).
 */

#include <string.h>

#include "graphics/gfx.h"
#include "hw/internal.h"

#define F_CF 0x0001u
#define F_ZF 0x0040u

bool rbhw_bios_serves(int n)
{
    switch(n)
    {
        case 0x10:
        case 0x11:
        case 0x12:
        case 0x15:
        case 0x16:
        case 0x1A:
        case 0x21:
        case 0x2F:
        case 0x33:
            return true;
        default:
            return false;
    }
}

static uint8_t lo(uint16_t v) { return (uint8_t)v; }

static uint8_t hi(uint16_t v) { return (uint8_t)(v >> 8); }

static void set_lo(uint16_t *r, uint8_t v) { *r = (uint16_t)((*r & 0xFF00u) | v); }

static void set_hi(uint16_t *r, uint8_t v) { *r = (uint16_t)((*r & 0x00FFu) | (unsigned)v << 8); }

static void set_flag(rbhw_cpu *c, uint16_t f, bool on)
{ c->flags = on ? (uint16_t)(c->flags | f) : (uint16_t)(c->flags & ~f); }

static uint8_t bcd(int v) { return (uint8_t)((v / 10) << 4 | (v % 10)); }

/* The mouse driver */

/** The driver's virtual screen in the mode, and its steps. */
static void mouse_extent(const rbhw *hw, int *width, int *height, int *step_x, int *step_y)
{
    const rbs_console *c = hw->con;
    if(c->mode == 0)
    {
        *width  = 640;
        *height = c->rows * 8;
        *step_x = 640 / c->cols;
        *step_y = 8;
        return;
    }
    const rbg_mode *m = c->gfx->mode;
    *width            = 640;
    *height           = m->height;
    *step_x           = 640 / m->width;
    *step_y           = 1;
}

static bool mouse_present(const rbhw *hw);

void rbhw_mouse_reset(rbhw *hw)
{
    rbhw_mouse_driver *d = &hw->mouse;
    int                w, h, sx, sy;
    mouse_extent(hw, &w, &h, &sx, &sy);
    memset(d, 0, sizeof(*d));
    d->visible  = -1;
    d->min_x    = 0;
    d->max_x    = w - sx;
    d->min_y    = 0;
    d->max_y    = h - sy;
    d->last_x   = w / 2;
    d->last_y   = h / 2 / sy * sy;
    d->mode_key = rbhw_mode_key(hw);
}

/** A new screen mode: the driver takes its whole screen and centres the pointer, as it does when the mode is set. */
static void mouse_mode(rbhw *hw)
{
    rbhw_mouse_driver *d = &hw->mouse;
    if(d->mode_key == rbhw_mode_key(hw)) return;
    int w, h, sx, sy;
    mouse_extent(hw, &w, &h, &sx, &sy);
    d->min_x    = 0;
    d->max_x    = w - sx;
    d->min_y    = 0;
    d->max_y    = h - sy;
    d->last_x   = w / 2;
    d->last_y   = h / 2 / sy * sy;
    d->mode_key = rbhw_mode_key(hw);
    if(mouse_present(hw) && hw->env.mouse.move != NULL)
        hw->env.mouse.move(hw->env.mouse.ctx, d->last_x / sx, d->last_y / sy);
}

static bool mouse_present(const rbhw *hw)
{ return hw->env.mouse.buttons != NULL && hw->env.mouse.buttons(hw->env.mouse.ctx) > 0; }

static int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

/** Reads the mouse in the driver's coordinates, and counts the presses and releases since it last looked. */
static void mouse_poll(rbhw *hw, int *x, int *y, unsigned *buttons)
{
    rbhw_mouse_driver *d = &hw->mouse;
    int                w, h, sx, sy;
    mouse_extent(hw, &w, &h, &sx, &sy);
    int      hx = 0, hy = 0;
    unsigned b = 0;
    if(hw->env.mouse.state != NULL) hw->env.mouse.state(hw->env.mouse.ctx, &hx, &hy, &b);
    *x       = clamp(hx * sx, d->min_x, d->max_x) / sx * sx;
    *y       = clamp(hy * sy, d->min_y, d->max_y) / sy * sy;
    *buttons = b & 7;
    for(int i = 0; i < 3; i++)
    {
        unsigned bit = 1u << i;
        if((*buttons & bit) && !(d->buttons & bit))
        {
            d->presses[i]++;
            d->press_x[i] = *x;
            d->press_y[i] = *y;
        }
        if(!(*buttons & bit) && (d->buttons & bit))
        {
            d->releases[i]++;
            d->release_x[i] = *x;
            d->release_y[i] = *y;
        }
    }
    d->buttons = *buttons;
    if(hw->env.mouse.motion != NULL)
    {
        int dx = 0, dy = 0;
        hw->env.mouse.motion(hw->env.mouse.ctx, &dx, &dy);
        d->mickeys_x += dx;
        d->mickeys_y += dy;
    }
    else
    {
        /* 8 mickeys to 8 pixels across, 16 to 8 down, as the driver counts by default. */
        d->mickeys_x += *x - d->last_x;
        d->mickeys_y += (*y - d->last_y) * 2;
    }
    d->last_x = *x;
    d->last_y = *y;
}

void rbhw_mouse_track(rbhw *hw)
{
    if(!mouse_present(hw)) return;
    int      x, y;
    unsigned b;
    mouse_mode(hw);
    mouse_poll(hw, &x, &y, &b);
}

static void mouse_show(rbhw *hw, int change)
{
    rbhw_mouse_driver *d   = &hw->mouse;
    bool               was = d->visible >= 0;
    d->visible += change;
    if(d->visible > 0) d->visible = 0;
    bool now = d->visible >= 0;
    if(was != now && hw->env.mouse.show != NULL) hw->env.mouse.show(hw->env.mouse.ctx, now);
}

static void mouse_move(rbhw *hw, int x, int y)
{
    rbhw_mouse_driver *d = &hw->mouse;
    int                w, h, sx, sy;
    mouse_extent(hw, &w, &h, &sx, &sy);
    x = clamp(x, d->min_x, d->max_x) / sx * sx;
    y = clamp(y, d->min_y, d->max_y) / sy * sy;
    if(hw->env.mouse.move != NULL) hw->env.mouse.move(hw->env.mouse.ctx, x / sx, y / sy);
    d->last_x = x;
    d->last_y = y;
}

static void int33(rbhw *hw)
{
    rbhw_cpu          *c = &hw->cpu;
    rbhw_mouse_driver *d = &hw->mouse;
    int                x, y;
    unsigned           b;
    mouse_mode(hw);
    switch(c->r[RBHW_AX])
    {
        case 0x00:
        case 0x21:
            if(!mouse_present(hw))
            {
                c->r[RBHW_AX] = c->r[RBHW_AX] == 0x21 ? 0x21 : 0;
                c->r[RBHW_BX] = 0;
                return;
            }
            if(d->visible >= 0 && hw->env.mouse.show != NULL) hw->env.mouse.show(hw->env.mouse.ctx, false);
            rbhw_mouse_reset(hw);
            mouse_move(hw, d->last_x, d->last_y);
            c->r[RBHW_AX] = 0xFFFF;
            c->r[RBHW_BX] = (uint16_t)(hw->env.mouse.buttons(hw->env.mouse.ctx) >= 3 ? 3 : 2);
            return;
        case 0x01:
            mouse_show(hw, 1);
            return;
        case 0x02:
            mouse_show(hw, -1);
            return;
        case 0x03:
            mouse_poll(hw, &x, &y, &b);
            c->r[RBHW_BX] = (uint16_t)b;
            c->r[RBHW_CX] = (uint16_t)x;
            c->r[RBHW_DX] = (uint16_t)y;
            return;
        case 0x04:
            mouse_move(hw, (int16_t)c->r[RBHW_CX], (int16_t)c->r[RBHW_DX]);
            return;
        case 0x05:
        case 0x06:
        {
            mouse_poll(hw, &x, &y, &b);
            int  i        = c->r[RBHW_BX] < 3 ? c->r[RBHW_BX] : 0;
            bool press    = c->r[RBHW_AX] == 5;
            c->r[RBHW_AX] = (uint16_t)b;
            c->r[RBHW_BX] = (uint16_t)(press ? d->presses[i] : d->releases[i]);
            c->r[RBHW_CX] = (uint16_t)(press ? d->press_x[i] : d->release_x[i]);
            c->r[RBHW_DX] = (uint16_t)(press ? d->press_y[i] : d->release_y[i]);
            if(press)
                d->presses[i] = 0;
            else
                d->releases[i] = 0;
            return;
        }
        case 0x07:
        case 0x08:
        {
            int low = (int16_t)c->r[RBHW_CX], high = (int16_t)c->r[RBHW_DX];
            if(low > high)
            {
                int t = low;
                low   = high;
                high  = t;
            }
            if(c->r[RBHW_AX] == 7)
            {
                d->min_x = low;
                d->max_x = high;
            }
            else
            {
                d->min_y = low;
                d->max_y = high;
            }
            return;
        }
        case 0x0B:
            mouse_poll(hw, &x, &y, &b);
            c->r[RBHW_CX] = (uint16_t)d->mickeys_x;
            c->r[RBHW_DX] = (uint16_t)d->mickeys_y;
            d->mickeys_x  = 0;
            d->mickeys_y  = 0;
            return;
        case 0x24:
            /* The version and the kind the reference machine's driver gave: 7.05, a PS/2 mouse. */
            c->r[RBHW_BX] = 0x0705;
            c->r[RBHW_CX] = 0x0400;
            return;
        default:
            /* The pointer's shapes, the event handler, the sensitivity: not modelled, and answered with nothing. */
            return;
    }
}

/* The video BIOS */

/** SCREEN's mode for a BIOS mode, or -1. */
static int qbasic_mode(uint8_t bios)
{
    switch(bios & 0x7F)
    {
        case 0x00:
        case 0x01:
        case 0x02:
        case 0x03:
            return 0;
        case 0x04:
        case 0x05:
            return 1;
        case 0x06:
            return 2;
        case 0x0D:
            return 7;
        case 0x0E:
            return 8;
        case 0x0F:
            return 10;
        case 0x10:
            return 9;
        case 0x11:
            return 11;
        case 0x12:
            return 12;
        case 0x13:
            return 13;
        default:
            return -1;
    }
}

/** Scrolls a window of the active text page up (lines > 0) or down, blanking with an attribute. */
static void text_scroll(rbs_console *c, int lines, uint8_t attr, int top, int left, int bottom, int right)
{
    if(bottom >= c->rows) bottom = c->rows - 1;
    if(right >= c->cols) right = c->cols - 1;
    if(top > bottom || left > right) return;
    int      height = bottom - top + 1;
    uint8_t *page   = c->vram + c->page_size * (size_t)c->active_page;
    if(lines == 0 || lines >= height || -lines >= height) lines = lines < 0 ? -height : height;
    for(int i = 0; i < height; i++)
    {
        int row = lines > 0 ? top + i : bottom - i;
        int src = lines > 0 ? row + lines : row + lines;
        for(int col = left; col <= right; col++)
        {
            uint8_t *cell = page + ((size_t)row * (size_t)c->cols + (size_t)col) * 2;
            if(src >= top && src <= bottom)
                memcpy(cell, page + ((size_t)src * (size_t)c->cols + (size_t)col) * 2, 2);
            else
            {
                cell[0] = ' ';
                cell[1] = attr;
            }
        }
    }
}

static uint8_t *text_cell(rbs_console *c, int page, int row, int col)
{
    if(page < 0 || page >= c->pages || row < 0 || row >= c->rows || col < 0 || col >= c->cols) return NULL;
    return c->vram + c->page_size * (size_t)page + ((size_t)row * (size_t)c->cols + (size_t)col) * 2;
}

static void int10(rbhw *hw)
{
    rbhw_cpu    *c   = &hw->cpu;
    rbs_console *con = hw->con;
    uint16_t    *ax = &c->r[RBHW_AX], *bx = &c->r[RBHW_BX], *cx = &c->r[RBHW_CX], *dx = &c->r[RBHW_DX];
    int          page = hi(*bx) < RBS_MAX_PAGES ? hi(*bx) : 0;
    switch(hi(*ax))
    {
        case 0x00:
        {
            int mode = qbasic_mode(lo(*ax));
            if(mode < 0) return;
            rbs_screen(con, mode, -1, -1);
            if(mode == 0) rbs_width(con, (lo(*ax) & 0x7F) < 2 ? 40 : 80, 25);
            return;
        }
        case 0x01:
            rbs_locate(con, false, 0, false, 0, true, (hi(*cx) & 0x20) ? 0 : 1, true, hi(*cx) & 0x1F, true,
                       lo(*cx) & 0x1F);
            return;
        case 0x02:
            if(hi(*dx) < con->rows && lo(*dx) < con->cols)
            {
                con->cursor_row[page] = hi(*dx) + 1;
                con->cursor_col[page] = lo(*dx) + 1;
            }
            return;
        case 0x03:
        {
            int col = con->cursor_col[page] - 1;
            if(col >= con->cols) col = con->cols - 1;
            *dx = (uint16_t)((con->cursor_row[page] - 1) << 8 | col);
            *cx = (uint16_t)((con->cursor_start | (con->cursor_visible ? 0 : 0x20)) << 8 | con->cursor_stop);
            return;
        }
        case 0x05:
            rbs_screen(con, -1, -1, lo(*ax));
            return;
        case 0x06:
        case 0x07:
            if(con->mode != 0) return;
            text_scroll(con, hi(*ax) == 6 ? lo(*ax) : -(int)lo(*ax), hi(*bx), hi(*cx), lo(*cx), hi(*dx), lo(*dx));
            return;
        case 0x08:
        {
            int row = con->cursor_row[page],
                col = con->cursor_col[page] > con->cols ? con->cols : con->cursor_col[page];
            if(con->mode == 0)
            {
                const uint8_t *cell = text_cell(con, page, row - 1, col - 1);
                if(cell != NULL) *ax = (uint16_t)(cell[1] << 8 | cell[0]);
                return;
            }
            int ch = 0, attr = 0;
            rbs_screen_fn(con, row, col, false, 0, &ch);
            rbs_screen_fn(con, row, col, true, 1, &attr);
            *ax = (uint16_t)((attr & 0xFF) << 8 | (ch & 0xFF));
            return;
        }
        case 0x09:
        case 0x0A:
        {
            int row = con->cursor_row[page] - 1, col = con->cursor_col[page] - 1;
            if(con->mode == 0)
            {
                for(unsigned i = 0; i < *cx; i++)
                {
                    uint8_t *cell = text_cell(con, page, row + (col + (int)i) / con->cols, (col + (int)i) % con->cols);
                    if(cell == NULL) break;
                    cell[0] = lo(*ax);
                    if(hi(*ax) == 0x09) cell[1] = lo(*bx);
                }
                return;
            }
            /* In a graphics mode, the console draws the characters, and the cursor goes back where it was. */
            int     r = con->cursor_row[con->active_page], k = con->cursor_col[con->active_page];
            uint8_t ch = lo(*ax);
            for(unsigned i = 0; i < *cx && i < 2000; i++) rbs_write(con, &ch, 1);
            con->cursor_row[con->active_page] = r;
            con->cursor_col[con->active_page] = k;
            return;
        }
        case 0x0C:
        case 0x0D:
        {
            if(con->mode == 0 || con->gfx->mode == NULL) return;
            const rbg_mode *m = con->gfx->mode;
            int             p = hi(*bx) < m->pages ? hi(*bx) : 0;
            if(*cx >= m->width || *dx >= m->height || con->gfx->page[p] == NULL) return;
            uint8_t *px = con->gfx->page[p] + (size_t)*dx * (size_t)m->width + *cx;
            if(hi(*ax) == 0x0D)
                set_lo(ax, *px);
            else
            {
                uint8_t v = (lo(*ax) & 0x80) ? (uint8_t)(*px ^ lo(*ax)) : lo(*ax);
                *px       = (uint8_t)(v % m->attributes);
            }
            return;
        }
        case 0x0E:
        {
            uint8_t ch = lo(*ax);
            rbs_write(con, &ch, 1);
            return;
        }
        case 0x0F:
            set_lo(ax, rbhw_bios_mode(hw));
            set_hi(ax, (uint8_t)con->cols);
            set_hi(bx, (uint8_t)(con->mode == 0 ? con->visual_page : con->gfx->visual_page));
            return;
        case 0x10:
        {
            rbhw_vga_sync(hw);
            uint32_t table = (uint32_t)c->s[RBHW_ES] * 16u + *dx;
            switch(lo(*ax))
            {
                case 0x00:
                    rbhw_ac_set(hw, lo(*bx) & 0x1F, hi(*bx));
                    return;
                case 0x01:
                    rbhw_ac_set(hw, 0x11, hi(*bx));
                    return;
                case 0x02:
                    for(int i = 0; i < 16; i++) rbhw_ac_set(hw, i, rbhw_read(hw, table + (uint32_t)i));
                    rbhw_ac_set(hw, 0x11, rbhw_read(hw, table + 16));
                    return;
                case 0x03:
                    rbhw_ac_set(hw, 0x10, (uint8_t)((hw->ac[0x10] & ~0x08u) | (lo(*bx) & 1 ? 0x08u : 0)));
                    return;
                case 0x07:
                    set_hi(bx, hw->ac[lo(*bx) & 0x1F]);
                    return;
                case 0x08:
                    set_hi(bx, hw->ac[0x11]);
                    return;
                case 0x09:
                    for(int i = 0; i < 16; i++) rbhw_write(hw, table + (uint32_t)i, hw->ac[i]);
                    rbhw_write(hw, table + 16, hw->ac[0x11]);
                    return;
                case 0x10:
                    rbhw_dac_set(hw, *bx & 0xFF, hi(*dx), hi(*cx), lo(*cx));
                    return;
                case 0x12:
                    for(unsigned i = 0; i < *cx && *bx + i < 256; i++)
                        rbhw_dac_set(hw, (int)(*bx + i), rbhw_read(hw, table + i * 3), rbhw_read(hw, table + i * 3 + 1),
                                     rbhw_read(hw, table + i * 3 + 2));
                    return;
                case 0x15:
                {
                    const uint8_t *d = hw->dac[*bx & 0xFF];
                    set_hi(dx, d[0]);
                    set_hi(cx, d[1]);
                    set_lo(cx, d[2]);
                    return;
                }
                case 0x17:
                    for(unsigned i = 0; i < *cx && *bx + i < 256; i++)
                        for(unsigned k = 0; k < 3; k++) rbhw_write(hw, table + i * 3 + k, hw->dac[*bx + i][k]);
                    return;
                default:
                    return;
            }
        }
        case 0x12:
            if(lo(*bx) == 0x10)
            {
                *bx = 0x0003; /* A colour adapter with 256 KB. */
                *cx = 0;
            }
            return;
        case 0x1A:
            if(lo(*ax) == 0)
            {
                set_lo(ax, 0x1A);
                *bx = 0x0008; /* A VGA with a colour display. */
            }
            return;
        default:
            return;
    }
}

/* The keyboard */

/** A key of the console's keyboard as the BIOS gives it: the scan code in AH, the character in AL. */
static uint16_t bios_key(int key)
{
    if(key & RBS_KEY_EXT) return (uint16_t)((key & 0xFF) << 8);
    return (uint16_t)(key & 0xFF);
}

static int wait_key(rbhw *hw)
{
    const rbs_keyboard *k = &hw->con->env.keyboard;
    return k->wait != NULL ? k->wait(k->ctx) : 0x0D;
}

static bool peek_key(rbhw *hw, int *key) { return hw->env.key_peek != NULL && hw->env.key_peek(hw->env.ctx, key); }

static void int16(rbhw *hw)
{
    rbhw_cpu *c = &hw->cpu;
    int       key;
    switch(hi(c->r[RBHW_AX]))
    {
        case 0x00:
        case 0x10:
            c->r[RBHW_AX] = bios_key(wait_key(hw));
            return;
        case 0x01:
        case 0x11:
            if(peek_key(hw, &key))
            {
                c->r[RBHW_AX] = bios_key(key);
                set_flag(c, F_ZF, false);
            }
            else
                set_flag(c, F_ZF, true);
            return;
        case 0x02:
        case 0x12:
            set_lo(&c->r[RBHW_AX], hw->env.shift_flags != NULL ? (uint8_t)hw->env.shift_flags(hw->env.ctx) : 0);
            return;
        default:
            return;
    }
}

/* The clock and DOS */

static void now(rbhw *hw, rbs_datetime *t)
{
    const rbs_clock *k = &hw->con->env.clock;
    memset(t, 0, sizeof(*t));
    t->year  = 1980;
    t->month = 1;
    t->day   = 1;
    if(k->now != NULL) k->now(k->ctx, t);
}

/** The day of the week, 0 for Sunday. */
static int weekday(int y, int m, int d)
{
    static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if(m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + offsets[m - 1] + d) % 7;
}

static void int1a(rbhw *hw)
{
    rbhw_cpu    *c = &hw->cpu;
    rbs_datetime t;
    switch(hi(c->r[RBHW_AX]))
    {
        case 0x00:
        {
            uint32_t ticks = rbhw_bios_ticks(hw);
            c->r[RBHW_CX]  = (uint16_t)(ticks >> 16);
            c->r[RBHW_DX]  = (uint16_t)ticks;
            set_lo(&c->r[RBHW_AX], 0);
            return;
        }
        case 0x02:
            now(hw, &t);
            c->r[RBHW_CX] = (uint16_t)(bcd(t.hour) << 8 | bcd(t.minute));
            c->r[RBHW_DX] = (uint16_t)(bcd(t.second) << 8);
            set_flag(c, F_CF, false);
            return;
        case 0x04:
            now(hw, &t);
            c->r[RBHW_CX] = (uint16_t)(bcd(t.year / 100) << 8 | bcd(t.year % 100));
            c->r[RBHW_DX] = (uint16_t)(bcd(t.month) << 8 | bcd(t.day));
            set_flag(c, F_CF, false);
            return;
        default:
            return;
    }
}

static int int21(rbhw *hw)
{
    rbhw_cpu    *c   = &hw->cpu;
    rbs_console *con = hw->con;
    rbs_datetime t;
    int          key;
    uint8_t      ch;
    switch(hi(c->r[RBHW_AX]))
    {
        case 0x01:
        case 0x07:
        case 0x08:
            key = wait_key(hw);
            ch  = (key & RBS_KEY_EXT) ? 0 : (uint8_t)key;
            if(hi(c->r[RBHW_AX]) == 0x01 && ch != 0) rbs_write(con, &ch, 1);
            set_lo(&c->r[RBHW_AX], ch);
            return RB_OK;
        case 0x02:
            ch = lo(c->r[RBHW_DX]);
            rbs_write(con, &ch, 1);
            set_lo(&c->r[RBHW_AX], ch);
            return RB_OK;
        case 0x06:
            if(lo(c->r[RBHW_DX]) != 0xFF)
            {
                ch = lo(c->r[RBHW_DX]);
                rbs_write(con, &ch, 1);
                return RB_OK;
            }
            if(!peek_key(hw, &key))
            {
                set_lo(&c->r[RBHW_AX], 0);
                set_flag(c, F_ZF, true);
                return RB_OK;
            }
            key = wait_key(hw);
            set_lo(&c->r[RBHW_AX], (key & RBS_KEY_EXT) ? 0 : (uint8_t)key);
            set_flag(c, F_ZF, false);
            return RB_OK;
        case 0x09:
            for(uint16_t off = c->r[RBHW_DX];; off++)
            {
                ch = rbhw_read(hw, (uint32_t)c->s[RBHW_DS] * 16u + off);
                if(ch == '$') break;
                rbs_write(con, &ch, 1);
                if(off == 0xFFFF) break;
            }
            set_lo(&c->r[RBHW_AX], '$');
            return RB_OK;
        case 0x0B:
            set_lo(&c->r[RBHW_AX], peek_key(hw, &key) ? 0xFF : 0x00);
            return RB_OK;
        case 0x25:
        {
            uint16_t n = lo(c->r[RBHW_AX]);
            rbhw_write(hw, n * 4u, lo(c->r[RBHW_DX]));
            rbhw_write(hw, n * 4u + 1, hi(c->r[RBHW_DX]));
            rbhw_write(hw, n * 4u + 2, lo(c->s[RBHW_DS]));
            rbhw_write(hw, n * 4u + 3, hi(c->s[RBHW_DS]));
            return RB_OK;
        }
        case 0x2A:
            now(hw, &t);
            c->r[RBHW_CX] = (uint16_t)t.year;
            c->r[RBHW_DX] = (uint16_t)(t.month << 8 | t.day);
            set_lo(&c->r[RBHW_AX], (uint8_t)weekday(t.year, t.month, t.day));
            return RB_OK;
        case 0x2C:
            now(hw, &t);
            c->r[RBHW_CX] = (uint16_t)(t.hour << 8 | t.minute);
            c->r[RBHW_DX] = (uint16_t)(t.second << 8 | t.hundredth);
            return RB_OK;
        case 0x30:
            c->r[RBHW_AX] = 0x1606; /* 6.22, as QBasic's DOS. */
            c->r[RBHW_BX] = 0;
            c->r[RBHW_CX] = 0;
            return RB_OK;
        case 0x35:
        {
            uint16_t n    = lo(c->r[RBHW_AX]);
            c->r[RBHW_BX] = (uint16_t)(rbhw_read(hw, n * 4u) | rbhw_read(hw, n * 4u + 1) << 8);
            c->s[RBHW_ES] = (uint16_t)(rbhw_read(hw, n * 4u + 2) | rbhw_read(hw, n * 4u + 3) << 8);
            return RB_OK;
        }
        case 0x00:
        case 0x31:
        case 0x4C:
            /* Ending the program from machine code would leave the interpreter under it: refused. */
            return RB_ERR_ADVANCED_FEATURE;
        default:
            c->r[RBHW_AX] = 1; /* Invalid function. */
            set_flag(c, F_CF, true);
            return RB_OK;
    }
}

int rbhw_bios_interrupt(rbhw *hw, int n)
{
    rbhw_cpu *c = &hw->cpu;
    switch(n)
    {
        case 0x10:
            int10(hw);
            return RB_OK;
        case 0x11:
            c->r[RBHW_AX] = rbhw_equipment(hw);
            return RB_OK;
        case 0x12:
            c->r[RBHW_AX] = 639;
            return RB_OK;
        case 0x15:
            set_hi(&c->r[RBHW_AX], 0x86); /* Not supported. */
            set_flag(c, F_CF, true);
            return RB_OK;
        case 0x16:
            int16(hw);
            return RB_OK;
        case 0x1A:
            int1a(hw);
            return RB_OK;
        case 0x21:
            return int21(hw);
        case 0x33:
            int33(hw);
            return RB_OK;
        default:
            return RB_OK; /* 2Fh: nothing installed answers. */
    }
}

/* CALL ABSOLUTE */

static bool word_range(long v) { return v >= -32768 && v <= 65535; }

int rbhw_call_absolute(rbhw *hw, long offset, size_t argc, const rbhw_arg *args)
{
    if(!word_range(offset)) return RB_ERR_OVERFLOW;
    if(argc > (RBHW_STACK_TOP - 0x100) / 2) return RB_ERR_OUT_OF_MEMORY;
    rbhw_cpu *c = &hw->cpu;
    memset(c, 0, sizeof(*c));
    c->s[RBHW_DS] = RBHW_DGROUP;
    c->s[RBHW_SS] = RBHW_DGROUP;
    c->s[RBHW_ES] = RBHW_DGROUP;
    c->s[RBHW_CS] = hw->segment;
    c->ip         = (uint16_t)offset;
    c->r[RBHW_SP] = RBHW_STACK_TOP;
    c->flags      = 0x0202;
    int err       = RB_OK;
    for(size_t i = 0; i < argc && !err; i++)
    {
        /* A near address: an argument outside DGROUP (an array's element) is reached through a temporary there. */
        rbhw_map *m;
        err = rbhw_map_block(hw, args[i].block, false, &m);
        if(err) break;
        uint32_t near = m->linear + (uint32_t)args[i].offset - RBHW_DGROUP * 16u;
        if(m->far || near > 0xFFFFu)
        {
            rbhw_block t = {(uint8_t *)args[i].block->host + args[i].offset, args[i].size, args[i].block->kind, false};
            if(t.kind == RBHW_STRINGS) t.host = (rbrt_str *)args[i].block->host + args[i].offset / 4;
            err = rbhw_map_block(hw, &t, true, &m);
            if(err) break;
            near = m->linear - RBHW_DGROUP * 16u;
            if(m->far) err = RB_ERR_OUT_OF_MEMORY;
        }
        c->r[RBHW_SP] -= 2;
        rbhw_write(hw, RBHW_DGROUP * 16u + c->r[RBHW_SP], (uint8_t)near);
        rbhw_write(hw, RBHW_DGROUP * 16u + c->r[RBHW_SP] + 1, (uint8_t)(near >> 8));
    }
    if(!err)
    {
        /* The far return QBasic's call leaves: to a place in the ROM where the model stops. */
        const uint16_t ret_cs = 0xF000, ret_ip = 0xFFF0;
        c->r[RBHW_SP] -= 4;
        rbhw_write(hw, RBHW_DGROUP * 16u + c->r[RBHW_SP], (uint8_t)ret_ip);
        rbhw_write(hw, RBHW_DGROUP * 16u + c->r[RBHW_SP] + 1, (uint8_t)(ret_ip >> 8));
        rbhw_write(hw, RBHW_DGROUP * 16u + c->r[RBHW_SP] + 2, (uint8_t)ret_cs);
        rbhw_write(hw, RBHW_DGROUP * 16u + c->r[RBHW_SP] + 3, (uint8_t)(ret_cs >> 8));
        err = rbhw_cpu_run(hw, ret_cs, ret_ip);
    }
    rbhw_release_temporary(hw);
    return err;
}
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
 * @file drawlang.c
 * @brief DRAW's language (D322).
 *
 * As measured on QBasic 1.1: a move's length is its count times S, divided by 4 and truncated; unrotated, it is in
 * pixels either way; rotated by A or TA (which set the same angle), it is turned in a space where a pixel's height
 * counts as the mode's aspect makes it, and the position keeps its fraction from move to move. DRAW works in
 * pixels whatever WINDOW says, and leaves the graphics cursor's WINDOW coordinates as they were; M's absolute
 * coordinates are the screen's even in a VIEW, whose corner its other moves start from.
 */

#include <math.h>

#include "graphics/internal.h"

#define DRAW_DEPTH 16  ///< How deep X may nest.

typedef struct
{
    rbg_screen         *s;
    const rbg_draw_env *env;
} draw_state;

/** Skips spaces and one semicolon between commands; a second semicolon is an error, as QBasic finds it. */
static bool skip_blanks(const char *c, size_t n, size_t *i)
{
    bool semicolon = false;
    while(*i < n && (c[*i] == ' ' || c[*i] == ';' || c[*i] == '\t'))
    {
        if(c[*i] == ';')
        {
            if(semicolon) return false;
            semicolon = true;
        }
        (*i)++;
    }
    return true;
}

/** A number: digits with a sign, or "=" and VARPTR$'s reference. Absent, it is the default, or an error. */
static int number(draw_state *st, const char *c, size_t n, size_t *i, bool required, long fallback, long *value)
{
    while(*i < n && c[*i] == ' ') (*i)++;
    if(*i < n && c[*i] == '=')
    {
        double v;
        if(*i + 4 > n || st->env == NULL || st->env->number == NULL) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
        int err = st->env->number(st->env->ctx, (const unsigned char *)c + *i + 1, &v);
        if(err) return err;
        *i += 4;
        if(*i < n && c[*i] == ';') (*i)++;
        int r;
        if(!rbg_cint(v, &r)) return RBG_ERR_OVERFLOW;
        *value = r;
        return RBG_OK;
    }
    bool   negative = false;
    size_t at       = *i;
    if(at < n && (c[at] == '+' || c[at] == '-'))
    {
        negative = c[at] == '-';
        at++;
        while(at < n && c[at] == ' ') at++;
    }
    if(at >= n || c[at] < '0' || c[at] > '9')
    {
        if(required || at != *i) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
        *value = fallback;
        return RBG_OK;
    }
    long v = 0;
    while(at < n && c[at] >= '0' && c[at] <= '9')
    {
        v = v * 10 + (c[at] - '0');
        if(v > 32767) return RBG_ERR_OVERFLOW;
        at++;
    }
    *i     = at;
    *value = negative ? -v : v;
    return RBG_OK;
}

/** Moves the pen by (dx, dy) units of S: scaled, turned, then drawn unless blind, and kept unless back. */
static void move(draw_state *st, long dx, long dy, bool blind, bool back)
{
    rbg_screen *s = st->s;
    double      x = (double)(dx * s->draw_scale / 4), y = (double)(dy * s->draw_scale / 4);
    if(s->draw_angle % 360 != 0)
    {
        double asp = s->mode->aspect / 256.0, a = s->draw_angle * M_PI / 180, ys = y / asp;
        double rx = x * cos(a) + ys * sin(a), ry = -x * sin(a) + ys * cos(a);
        x = rx;
        y = ry * asp;
    }
    double tx = s->cursor_x + x, ty = s->cursor_y + y;
    int    x1, y1, x2, y2;
    rbg_cint(s->cursor_x, &x1);
    rbg_cint(s->cursor_y, &y1);
    if(!rbg_cint(tx, &x2) || !rbg_cint(ty, &y2)) return;
    if(!blind) rbg_draw_line(s, x1, y1, x2, y2, s->draw_color, NULL);
    if(!back)
    {
        s->cursor_x = tx;
        s->cursor_y = ty;
    }
}

static int run(draw_state *st, const char *c, size_t n, int depth)
{
    rbg_screen *s     = st->s;
    bool        blind = false, back = false;
    size_t      i = 0;
    int         err;
    for(;;)
    {
        if(!skip_blanks(c, n, &i)) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
        if(i >= n) return RBG_OK;
        char cmd = c[i++];
        if(cmd >= 'a' && cmd <= 'z') cmd = (char)(cmd - 'a' + 'A');
        long v, w;
        switch(cmd)
        {
            case 'B':
                blind = true;
                continue;
            case 'N':
                back = true;
                continue;
            case 'U':
            case 'D':
            case 'L':
            case 'R':
            case 'E':
            case 'F':
            case 'G':
            case 'H':
            {
                static const char dirs[] = "UDLREFGH";
                static const int  ddx[] = {0, 0, -1, 1, 1, 1, -1, -1}, ddy[] = {-1, 1, 0, 0, -1, 1, 1, -1};
                int               d = 0;
                while(dirs[d] != cmd) d++;
                if((err = number(st, c, n, &i, false, 1, &v))) return err;
                move(st, ddx[d] * v, ddy[d] * v, blind, back);
                break;
            }
            case 'M':
            {
                while(i < n && c[i] == ' ') i++;
                bool relative = i < n && (c[i] == '+' || c[i] == '-');
                if((err = number(st, c, n, &i, true, 0, &v))) return err;
                while(i < n && c[i] == ' ') i++;
                if(i >= n || c[i] != ',') return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                i++;
                if((err = number(st, c, n, &i, true, 0, &w))) return err;
                if(relative)
                    move(st, v, w, blind, back);
                else
                {
                    /* M's absolute coordinates are the screen's, even in a VIEW. */
                    int x1, y1, ox, oy, sx, sy;
                    rbg_frame(s, &ox, &oy, &sx, &sy);
                    v -= ox;
                    w -= oy;
                    rbg_cint(s->cursor_x, &x1);
                    rbg_cint(s->cursor_y, &y1);
                    if(!blind) rbg_draw_line(s, x1, y1, (int)v, (int)w, s->draw_color, NULL);
                    if(!back)
                    {
                        s->cursor_x = (double)v;
                        s->cursor_y = (double)w;
                    }
                }
                break;
            }
            case 'C':
                if((err = number(st, c, n, &i, true, 0, &v))) return err;
                s->draw_color = rbg_color_value(s, v);
                break;
            case 'S':
                if((err = number(st, c, n, &i, true, 0, &v))) return err;
                if(v < 1 || v > 255) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                s->draw_scale = (int)v;
                break;
            case 'A':
                if((err = number(st, c, n, &i, true, 0, &v))) return err;
                if(v < 0 || v > 3) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                s->draw_angle = (int)v * 90;
                break;
            case 'T':
                while(i < n && c[i] == ' ') i++;
                if(i >= n || (c[i] != 'A' && c[i] != 'a')) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                i++;
                if((err = number(st, c, n, &i, true, 0, &v))) return err;
                if(v < -360 || v > 360) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                s->draw_angle = (int)v;
                break;
            case 'P':
            {
                if((err = number(st, c, n, &i, true, 0, &v))) return err;
                while(i < n && c[i] == ' ') i++;
                if(i >= n || c[i] != ',') return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                i++;
                if((err = number(st, c, n, &i, true, 0, &w))) return err;
                int x, y;
                rbg_cint(s->cursor_x, &x);
                rbg_cint(s->cursor_y, &y);
                err = rbg_flood(s, x, y, rbg_color_value(s, v), NULL, 0, rbg_color_value(s, w), NULL, 0);
                if(err) return err;
                break;
            }
            case 'X':
            {
                const char *sub;
                size_t      len;
                if(i + 3 > n || st->env == NULL || st->env->string == NULL || depth >= DRAW_DEPTH)
                    return RBG_ERR_ILLEGAL_FUNCTION_CALL;
                if((err = st->env->string(st->env->ctx, (const unsigned char *)c + i, &sub, &len))) return err;
                i += 3;
                if((err = run(st, sub, len, depth + 1))) return err;
                break;
            }
            default:
                return RBG_ERR_ILLEGAL_FUNCTION_CALL;
        }
        blind = back = false;
    }
}

int rbg_draw(rbg_screen *s, const char *commands, size_t length, const rbg_draw_env *env)
{
    if(s->mode == NULL) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
    draw_state st = {s, env};
    return run(&st, commands, length, 0);
}
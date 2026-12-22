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
 * @file play.c
 * @brief PLAY's music language, read as QBasic 1.1 reads it.
 *
 * Each command was tried on QBasic under ON ERROR: blanks and semicolons may separate commands, and blanks may come
 * between a command and its number, which may have a plus sign; a sharp (# or +) is allowed on C, D, F, G and A and a
 * flat (-) on D, E, G, A and B; dots follow notes, pauses and N, each adding half of what the one before added;
 * > and < stop at octaves 6 and 0; anything else is Illegal function call, and X with a number's VARPTR$ Type mismatch.
 */

#include "sound/internal.h"

#include "common/errors.h"

#include <ctype.h>
#include <math.h>

#define DEPTH_MAX 16  ///< How deep X may nest

typedef struct
{
    const uint8_t *s;
    size_t         len, pos;
} cursor;

static int peek(const cursor *c) { return c->pos < c->len ? c->s[c->pos] : -1; }

static void blanks(cursor *c)
{
    while(peek(c) == ' ') c->pos++;
}

/** VARPTR$'s three bytes, resolved. */
static int varptr(cursor *c, const rbsnd_vars *vars, rbsnd_value *v)
{
    if(c->len - c->pos < 3 || vars == NULL || vars->resolve == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int err = vars->resolve(vars->ctx, c->s + c->pos, v);
    c->pos += 3;
    return err;
}

/**
 * A command's number: digits after blanks and a plus sign, or = and a numeric variable's VARPTR$. @p required says
 * whether it may be left out, when @p out is -1.
 */
static int number(cursor *c, const rbsnd_vars *vars, bool required, long *out)
{
    blanks(c);
    *out = -1;
    if(peek(c) == '=')
    {
        c->pos++;
        rbsnd_value v;
        int         err = varptr(c, vars, &v);
        if(err) return err;
        if(v.is_string) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        double r = nearbyint(v.number);
        if(r < 0 || r > 32767) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        *out = (long)r;
        return RB_OK;
    }
    size_t start = c->pos;
    if(peek(c) == '+') c->pos++;
    if(!isdigit(peek(c)))
    {
        c->pos = start;
        return required ? RB_ERR_ILLEGAL_FUNCTION_CALL : RB_OK;
    }
    long v = 0;
    while(isdigit(peek(c)))
    {
        if(v < 100000) v = v * 10 + (peek(c) - '0');
        c->pos++;
    }
    *out = v;
    return RB_OK;
}

static int dots(cursor *c)
{
    int n = 0;
    while(peek(c) == '.')
    {
        c->pos++;
        n++;
    }
    return n;
}

/** Puts a note (1 to 84) or a pause (0) of a length (1 to 64) with its dots in the queue. */
static void note(rbsnd_state *s, int n, int length, int ndots, bool *queued)
{
    uint32_t    base = 144000u / ((uint32_t)s->tempo * (uint32_t)length);
    double      f    = 2.0 - ldexp(1.0, -ndots);
    uint32_t    q    = (uint32_t)floor(base * f);
    rbsnd_entry e[2];
    size_t      count = 1;
    if(n == 0)
        e[0] = (rbsnd_entry){RBSND_PAUSE, 0, q};
    else
    {
        uint32_t tone = s->style ? q * (uint32_t)(s->style - 1) / s->style : q;
        if(s->style == 4) tone = q * 3 / 4;
        e[0] = (rbsnd_entry){RBSND_TONE, rbsnd_note_divisor(n), tone};
        e[1] = (rbsnd_entry){RBSND_GAP, 0, q - tone};
        count += q > tone;
    }
    rbsnd_queue_item(s, e, count);
    *queued = true;
}

static int parse(rbsnd_state *s, cursor *c, const rbsnd_vars *vars, int depth, bool *queued)
{
    static const int8_t steps[7] = {9, 11, 0, 2, 4, 5, 7}; /* A to G, from C */
    for(;;)
    {
        while(peek(c) == ' ' || peek(c) == ';') c->pos++;
        int ch = peek(c);
        if(ch < 0) return RB_OK;
        c->pos++;
        ch = toupper(ch);
        long v;
        int  err;
        switch(ch)
        {
            case 'A':
            case 'B':
            case 'C':
            case 'D':
            case 'E':
            case 'F':
            case 'G':
            {
                int step = steps[ch - 'A'];
                int acc  = peek(c);
                if(acc == '#' || acc == '+')
                {
                    if(ch == 'E' || ch == 'B') return RB_ERR_ILLEGAL_FUNCTION_CALL;
                    c->pos++;
                    step++;
                }
                else if(acc == '-')
                {
                    if(ch == 'C' || ch == 'F') return RB_ERR_ILLEGAL_FUNCTION_CALL;
                    c->pos++;
                    step--;
                }
                if((err = number(c, vars, false, &v)) != RB_OK) return err;
                if(v > 64) return RB_ERR_ILLEGAL_FUNCTION_CALL;
                int d = dots(c);
                note(s, s->octave * 12 + step + 1, v > 0 ? (int)v : s->length, d, queued);
                break;
            }
            case 'N':
                if((err = number(c, vars, true, &v)) != RB_OK) return err;
                if(v > 84) return RB_ERR_ILLEGAL_FUNCTION_CALL;
                note(s, (int)v, s->length, dots(c), queued);
                break;
            case 'P':
                if((err = number(c, vars, true, &v)) != RB_OK) return err;
                if(v > 64) return RB_ERR_ILLEGAL_FUNCTION_CALL;
                note(s, 0, v > 0 ? (int)v : s->length, dots(c), queued);
                break;
            case 'O':
                if((err = number(c, vars, true, &v)) != RB_OK) return err;
                if(v > 6) return RB_ERR_ILLEGAL_FUNCTION_CALL;
                s->octave = (uint8_t)v;
                break;
            case 'L':
                if((err = number(c, vars, true, &v)) != RB_OK) return err;
                if(v < 1 || v > 64) return RB_ERR_ILLEGAL_FUNCTION_CALL;
                s->length = (uint8_t)v;
                break;
            case 'T':
                if((err = number(c, vars, true, &v)) != RB_OK) return err;
                if(v < 32 || v > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
                s->tempo = (uint8_t)v;
                break;
            case '>':
                if(s->octave < 6) s->octave++;
                break;
            case '<':
                if(s->octave > 0) s->octave--;
                break;
            case 'M':
                switch(toupper(peek(c)))
                {
                    case 'N':
                        s->style = 8;
                        break;
                    case 'L':
                        s->style = 0;
                        break;
                    case 'S':
                        s->style = 4;
                        break;
                    case 'F':
                        s->background = false;
                        break;
                    case 'B':
                        s->background = true;
                        break;
                    default:
                        return RB_ERR_ILLEGAL_FUNCTION_CALL;
                }
                c->pos++;
                break;
            case 'X':
            {
                rbsnd_value x;
                if((err = varptr(c, vars, &x)) != RB_OK) return err;
                if(!x.is_string) return RB_ERR_TYPE_MISMATCH;
                if(depth >= DEPTH_MAX) return RB_ERR_OUT_OF_MEMORY;
                cursor sub = {x.s, x.len, 0};
                if((err = parse(s, &sub, vars, depth + 1, queued)) != RB_OK) return err;
                break;
            }
            default:
                return RB_ERR_ILLEGAL_FUNCTION_CALL;
        }
    }
}

int rbsnd_play(rbsnd_state *s, const uint8_t *text, size_t len, const rbsnd_vars *vars)
{
    cursor c      = {text, len, 0};
    bool   queued = false;
    int    err    = parse(s, &c, vars, 0, &queued);
    rbsnd_finish(s, queued);
    return err;
}
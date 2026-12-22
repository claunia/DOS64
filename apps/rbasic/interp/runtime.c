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
 * @file runtime.c
 * @brief The interpreter's runtime functions: PRINT and INPUT on the console, and the string and number functions.
 *
 * PRINT behaves as QBasic 1.1's was measured to: a number is STR$'s text and a space; an item that does not fit on
 * what is left of the line, its space counted, starts the next one, even one wider than a line; a comma goes to the
 * next zone of 14 columns, or to the next line when no whole zone is left (zones start at 1, 15, 29, 43 and 57 on 80
 * columns); TAB(n) goes to column n, n less the width while it is wider, on the next line when the cursor is past it;
 * SPC(n) writes n spaces. INPUT asks again with "Redo from start" when what is typed does not fit its variables.
 */

#include "interp/internal.h"

#include "common/errors.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- The console ------------------------------------------------------------------------------------------------ */

static int width(rbi_machine *m) { return m->con.width ? m->con.width(m->con.ctx) : 80; }

static int column(rbi_machine *m) { return m->con.column ? m->con.column(m->con.ctx) : m->column; }

static void out(rbi_machine *m, const uint8_t *text, size_t len)
{
    if(!len) return;
    m->con.write(m->con.ctx, text, len);
    int w = width(m);
    for(size_t i = 0; i < len; i++)
        if(++m->column > w) m->column = 1;
}

static void spaces(rbi_machine *m, int n)
{
    static const uint8_t blanks[] = "                ";
    while(n > 0)
    {
        int k = n > 16 ? 16 : n;
        out(m, blanks, (size_t)k);
        n -= k;
    }
}

static void newline(rbi_machine *m)
{
    m->con.newline(m->con.ctx);
    m->column = 1;
}

/** PRINT's item: on the next line first when it does not fit on this one, as QBasic does. */
static void item(rbi_machine *m, const uint8_t *text, size_t len)
{
    int w = width(m), col = column(m);
    if(col > 1 && (size_t)(col - 1) + len > (size_t)w) newline(m);
    out(m, text, len);
}

static void sink_write(void *ctx, const uint8_t *data, size_t len) { out(ctx, data, len); }

/* ---- Arguments -------------------------------------------------------------------------------------------------- */

static const rbir_insn *arg(rbi_machine *m, uint32_t pc, uint32_t i) { return &m->frame->proc->code[pc + 1 + i]; }

static rbrt_num num_arg(rbi_machine *m, uint32_t pc, uint32_t i)
{
    const rbir_insn *a = arg(m, pc, i);
    return rbi_num(m, a->a, (rbir_type)a->t);
}

static int int_arg(rbi_machine *m, uint32_t pc, uint32_t i)
{
    rbrt_num n = num_arg(m, pc, i);
    return n.type == RB_INTEGER ? n.i : n.type == RB_LONG ? n.l : (int)rbrt_value(n);
}

static rbrt_str *str_arg(rbi_machine *m, uint32_t pc, uint32_t i) { return rbi_addr(m, arg(m, pc, i)->a); }

/* ---- INPUT ------------------------------------------------------------------------------------------------------ */

/** Assigns typed text to an INPUT's variable; RBRT_REDO when it is not one of its type. */
static int assign_text(rbi_machine *m, const rbir_insn *a, const uint8_t *text, size_t len)
{
    switch((rbir_type)a->t)
    {
        case RBIR_STR:
            return rbrt_str_set(&m->heap, rbi_addr(m, a->a), text, len);
        case RBIR_FIX:
        {
            rbrt_str v = rbrt_str_view(text, len);
            rbrt_fixed_assign(rbi_obj(m, a->a), (size_t)a->c, &v);
            return RB_OK;
        }
        default:
        {
            rbir_type t  = (rbir_type)a->t;
            rb_type   bt = t == RBIR_I16 ? RB_INTEGER : t == RBIR_I32 ? RB_LONG : t == RBIR_DBL ? RB_DOUBLE : RB_SINGLE;
            rbrt_num  n;
            int       err = rbrt_input_number(text, len, bt, &n);
            if(err) return err;
            return rbi_set_num(m, a->a, t, n);
        }
    }
}

/** Splits an INPUT line into its fields; false when they are not as many as the variables. */
static bool split_fields(const uint8_t *s, size_t len, uint32_t want, const rbir_insn *const *vars, size_t *from,
                         size_t *to)
{
    size_t   i = 0;
    uint32_t n = 0;
    for(;;)
    {
        if(n >= want) return false;
        bool str = vars[n]->t == RBIR_STR || vars[n]->t == RBIR_FIX;
        while(i < len && s[i] == ' ') i++;
        if(str && i < len && s[i] == '"')
        {
            from[n] = ++i;
            while(i < len && s[i] != '"') i++;
            to[n] = i;
            if(i < len) i++;
            while(i < len && s[i] == ' ') i++;
            if(i < len && s[i] != ',') return false;
        }
        else
        {
            from[n] = i;
            while(i < len && s[i] != ',') i++;
            size_t e = i;
            while(e > from[n] && s[e - 1] == ' ') e--;
            to[n] = e;
        }
        n++;
        if(i >= len) break;
        i++;  // the comma
    }
    return n == want;
}

static int input(rbi_machine *m, const rbir_insn *in, uint32_t pc, bool line)
{
    if(!m->con.read_line) return RB_ERR_INPUT_PAST_END;
    rbrt_str        *prompt = str_arg(m, pc, 0);
    int              flags  = int_arg(m, pc, 1);
    uint32_t         nvars  = (uint32_t)in->c - 2;
    const rbir_insn *vars[64];
    size_t           from[64], to[64];
    if(nvars > 64) return RB_ERR_INTERNAL;
    for(uint32_t i = 0; i < nvars; i++) vars[i] = arg(m, pc, 2 + i);
    uint8_t buf[256];
    for(;;)
    {
        // The prompt is copied first: a collection while reading cannot move it from under us
        uint8_t p[256];
        size_t  plen = prompt->len < sizeof p ? prompt->len : sizeof p;
        memcpy(p, prompt->data ? prompt->data : (const uint8_t *)"", plen);
        out(m, p, plen);
        if(!line && !(flags & RBIR_INPUT_NOQUESTION)) out(m, (const uint8_t *)"? ", 2);
        size_t len = 0;
        if(!m->con.read_line(m->con.ctx, buf, sizeof buf, &len, (flags & RBIR_INPUT_SEMI) != 0))
            return RB_ERR_INPUT_PAST_END;
        if(flags & RBIR_INPUT_SEMI)
            m->column += (int)len;
        else
            m->column = 1;
        if(line) return assign_text(m, vars[0], buf, len);
        if(split_fields(buf, len, nvars, vars, from, to))
        {
            // Every field must fit before any variable changes
            int bad = RB_OK;
            for(uint32_t i = 0; i < nvars && !bad; i++)
            {
                if(vars[i]->t == RBIR_STR || vars[i]->t == RBIR_FIX) continue;
                rbrt_num n;
                bad = rbrt_input_number(buf + from[i], to[i] - from[i], RB_DOUBLE, &n);
                if(!bad)
                {
                    rbir_type t  = (rbir_type)vars[i]->t;
                    rb_type   bt = t == RBIR_I16   ? RB_INTEGER
                                   : t == RBIR_I32 ? RB_LONG
                                   : t == RBIR_DBL ? RB_DOUBLE
                                                   : RB_SINGLE;
                    bad          = rbrt_input_number(buf + from[i], to[i] - from[i], bt, &n);
                }
            }
            if(bad == RB_ERR_OVERFLOW)
            {
                out(m, (const uint8_t *)"Overflow", 8);
                newline(m);
            }
            if(!bad)
            {
                for(uint32_t i = 0; i < nvars; i++)
                {
                    int err = assign_text(m, vars[i], buf + from[i], to[i] - from[i]);
                    if(err) return err;
                }
                return RB_OK;
            }
        }
        // QBasic leaves a blank line before it
        newline(m);
        out(m, (const uint8_t *)"Redo from start", 15);
        newline(m);
    }
}

/* ---- The functions ---------------------------------------------------------------------------------------------- */

static double clock_timer(void)
{
    time_t     t = time(NULL);
    struct tm *l = localtime(&t);
    return l ? l->tm_hour * 3600.0 + l->tm_min * 60.0 + l->tm_sec : 0;
}

int rbi_runtime(rbi_machine *m, const rbir_insn *in, uint32_t pc)
{
    void *dst = in->a != RBIR_NO_OP ? rbi_addr(m, in->a) : NULL;
    switch((rbir_rt)in->b)
    {
        case RBIR_RT_UNSUPPORTED:
            return RB_ERR_ADVANCED_FEATURE;
        case RBIR_RT_PRINT_NUM:
        {
            char   text[RBRT_NUMBER_TEXT_MAX + 1];
            size_t len;
            int    err = rbrt_number_text(num_arg(m, pc, 0), text, &len);
            if(err) return err;
            text[len++] = ' ';
            item(m, (const uint8_t *)text, len);
            return RB_OK;
        }
        case RBIR_RT_PRINT_STR:
        {
            rbrt_str *s = str_arg(m, pc, 0);
            item(m, s->data, s->len);
            return RB_OK;
        }
        case RBIR_RT_PRINT_COMMA:
        {
            int w = width(m), col = column(m);
            int next = ((col - 1) / 14 + 1) * 14 + 1;
            if(next + 13 > w)
                newline(m);
            else
                spaces(m, next - col);
            return RB_OK;
        }
        case RBIR_RT_PRINT_TAB:
        {
            int w = width(m), n = int_arg(m, pc, 0), col = column(m);
            while(n > w) n -= w;
            if(n < 1) n = 1;
            if(col > n)
            {
                newline(m);
                col = 1;
            }
            spaces(m, n - col);
            return RB_OK;
        }
        case RBIR_RT_PRINT_SPC:
        {
            int w = width(m), n = int_arg(m, pc, 0);
            if(n < 0) n = 0;
            if(n > w) n %= w;
            spaces(m, n);
            return RB_OK;
        }
        case RBIR_RT_PRINT_END:
            newline(m);
            return RB_OK;
        case RBIR_RT_USING_BEGIN:
        {
            rbrt_str *f    = str_arg(m, pc, 0);
            uint8_t  *copy = malloc(f->len ? f->len : 1);
            if(!copy) return RB_ERR_OUT_OF_MEMORY;
            if(f->len) memcpy(copy, f->data, f->len);
            free((void *)m->using.format);
            m->using.format = NULL;
            int err         = rbrt_using_begin(&m->using, copy, f->len);
            if(err) free(copy);
            return err;
        }
        case RBIR_RT_USING_NUM:
        case RBIR_RT_USING_STR:
        {
            rbrt_sink sink = {sink_write, m};
            if(in->b == RBIR_RT_USING_NUM) return rbrt_using_number(&m->using, num_arg(m, pc, 0), &sink);
            rbrt_str *s = str_arg(m, pc, 0);
            // The string is copied: writing it cannot allocate, but its descriptor may be a temporary
            return rbrt_using_string(&m->using, s->data, s->len, &sink);
        }
        case RBIR_RT_USING_END:
        {
            rbrt_sink sink = {sink_write, m};
            rbrt_using_end(&m->using, &sink);
            free((void *)m->using.format);
            m->using.format = NULL;
            if(int_arg(m, pc, 0)) newline(m);
            return RB_OK;
        }
        case RBIR_RT_INPUT:
            return input(m, in, pc, false);
        case RBIR_RT_LINE_INPUT:
            return input(m, in, pc, true);
        case RBIR_RT_LEFT:
            return rbrt_left(&m->heap, dst, str_arg(m, pc, 0), int_arg(m, pc, 1));
        case RBIR_RT_RIGHT:
            return rbrt_right(&m->heap, dst, str_arg(m, pc, 0), int_arg(m, pc, 1));
        case RBIR_RT_MID:
            return rbrt_mid(&m->heap, dst, str_arg(m, pc, 0), int_arg(m, pc, 1), int_arg(m, pc, 2));
        case RBIR_RT_INSTR:
            return rbrt_instr(str_arg(m, pc, 1), str_arg(m, pc, 2), int_arg(m, pc, 0), dst);
        case RBIR_RT_LCASE:
            return rbrt_lcase(&m->heap, dst, str_arg(m, pc, 0));
        case RBIR_RT_UCASE:
            return rbrt_ucase(&m->heap, dst, str_arg(m, pc, 0));
        case RBIR_RT_LTRIM:
            return rbrt_ltrim(&m->heap, dst, str_arg(m, pc, 0));
        case RBIR_RT_RTRIM:
            return rbrt_rtrim(&m->heap, dst, str_arg(m, pc, 0));
        case RBIR_RT_SPACE:
            return rbrt_space(&m->heap, dst, int_arg(m, pc, 0));
        case RBIR_RT_STRING_CODE:
            return rbrt_string_code(&m->heap, dst, int_arg(m, pc, 0), int_arg(m, pc, 1));
        case RBIR_RT_STRING_CHAR:
            return rbrt_string_char(&m->heap, dst, int_arg(m, pc, 0), str_arg(m, pc, 1));
        case RBIR_RT_CHR:
            return rbrt_chr(&m->heap, dst, int_arg(m, pc, 0));
        case RBIR_RT_ASC:
            return rbrt_asc(str_arg(m, pc, 0), dst);
        case RBIR_RT_LEN:
            *(int16_t *)dst = (int16_t)str_arg(m, pc, 0)->len;
            return RB_OK;
        case RBIR_RT_STR:
            return rbrt_str_number(&m->heap, dst, num_arg(m, pc, 0));
        case RBIR_RT_VAL:
            return rbrt_val_string(str_arg(m, pc, 0), dst);
        case RBIR_RT_HEX:
            return rbrt_hex_string(&m->heap, dst, num_arg(m, pc, 0));
        case RBIR_RT_OCT:
            return rbrt_oct_string(&m->heap, dst, num_arg(m, pc, 0));
        case RBIR_RT_MKI:
            return rbrt_mki(&m->heap, dst, (rb_integer)int_arg(m, pc, 0));
        case RBIR_RT_MKL:
            return rbrt_mkl(&m->heap, dst, num_arg(m, pc, 0).l);
        case RBIR_RT_MKS:
        case RBIR_RT_MKSMBF:
        {
            rb_single f;
            int       err = rbrt_to_single(rbrt_value(num_arg(m, pc, 0)), &f);
            if(err) return err;
            return in->b == RBIR_RT_MKS ? rbrt_mks(&m->heap, dst, f) : rbrt_mksmbf(&m->heap, dst, f);
        }
        case RBIR_RT_MKD:
            return rbrt_mkd(&m->heap, dst, num_arg(m, pc, 0).d);
        case RBIR_RT_MKDMBF:
            return rbrt_mkdmbf(&m->heap, dst, num_arg(m, pc, 0).d);
        case RBIR_RT_CVI:
            return rbrt_cvi(str_arg(m, pc, 0), dst);
        case RBIR_RT_CVL:
            return rbrt_cvl(str_arg(m, pc, 0), dst);
        case RBIR_RT_CVS:
        case RBIR_RT_CVSMBF:
        {
            rb_single f;
            int       err = in->b == RBIR_RT_CVS ? rbrt_cvs(str_arg(m, pc, 0), &f) : rbrt_cvsmbf(str_arg(m, pc, 0), &f);
            if(!err) *(double *)dst = f;
            return err;
        }
        case RBIR_RT_CVD:
            return rbrt_cvd(str_arg(m, pc, 0), dst);
        case RBIR_RT_CVDMBF:
            return rbrt_cvdmbf(str_arg(m, pc, 0), dst);
        case RBIR_RT_MID_ASSIGN:
        case RBIR_RT_LSET:
        case RBIR_RT_RSET:
        {
            const rbir_insn *t = arg(m, pc, 0);
            rbrt_str         target;
            if(t->t == RBIR_FIX)
                target = rbrt_str_view(rbi_obj(m, t->a), (size_t)t->c);
            else
                target = *(rbrt_str *)rbi_addr(m, t->a);
            if(in->b == RBIR_RT_MID_ASSIGN)
                return rbrt_mid_assign(&target, int_arg(m, pc, 1), int_arg(m, pc, 2), str_arg(m, pc, 3));
            if(in->b == RBIR_RT_LSET)
                rbrt_lset(&target, str_arg(m, pc, 1));
            else
                rbrt_rset(&target, str_arg(m, pc, 1));
            return RB_OK;
        }
        case RBIR_RT_RND:
            *(double *)dst = rbrt_rnd(&m->rnd);
            return RB_OK;
        case RBIR_RT_RND_ARG:
            *(double *)dst = rbrt_rnd_arg(&m->rnd, (rb_single)rbrt_value(num_arg(m, pc, 0)));
            return RB_OK;
        case RBIR_RT_RANDOMIZE:
            rbrt_randomize(&m->rnd, rbrt_value(num_arg(m, pc, 0)));
            return RB_OK;
        case RBIR_RT_TIMER:
        {
            double    t = m->con.timer ? m->con.timer(m->con.ctx) : clock_timer();
            rb_single f;
            rbrt_to_single(t, &f);
            *(double *)dst = f;
            return RB_OK;
        }
        case RBIR_RT_POS:
            *(int16_t *)dst = (int16_t)column(m);
            return RB_OK;
        case RBIR_RT_INKEY:
        {
            uint8_t key[2];
            int     n = m->con.read_key ? m->con.read_key(m->con.ctx, key) : 0;
            return rbrt_str_set(&m->heap, dst, key, (size_t)n);
        }
        case RBIR_RT_FRE:
        case RBIR_RT_FRE_STR:
            *(int32_t *)dst = (int32_t)rbrt_heap_collect(&m->heap);
            return RB_OK;
        default:
            return RB_ERR_INTERNAL;
    }
}
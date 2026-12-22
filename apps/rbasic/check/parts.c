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
 * @file parts.c
 * @brief The checker's statements and functions of the runtime's other parts: the console, files, graphics, sound,
 *        errors and events, lowered to RBIR_RT_LIST_PARTS and the error and event instructions (D326).
 *
 * Arguments are converted where QBasic converts them: rows, columns, colours, pages, file numbers and counts to
 * INTEGER (Overflow beyond it, as QBasic gives), records, positions and seconds to LONG, coordinates and sizes to
 * DOUBLE, names and texts to strings. An optional argument left out is told by a mask, or by a value no program can
 * give (RBIO_NONE for a record). The labels of ON ERROR, RESUME and ON event are the main module's, from wherever the
 * statement is, as in QBasic, whose handlers are all in the module's code.
 */

#include "check/internal.h"

#include "io/files.h"

#include <string.h>

/* ---- Operands --------------------------------------------------------------------------------------------------- */

static bool is_text(uint8_t bt) { return bt == RB_STRING || bt == RB_FIXED_STRING; }

static const rbf_node *kid(const rbf_node *s, uint32_t i) { return i < s->nkids ? s->kids[i] : NULL; }

/** An expression converted to a numeric type; Type mismatch for a string. */
static int32_t num_op(rbc_ctx *c, const rbf_node *n, rbir_type t)
{
    rbc_val v = rbc_expr(c, n);
    if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    return rbc_as(c, v, t, 0);
}

static int32_t str_op(rbc_ctx *c, const rbf_node *n)
{
    rbc_val v = rbc_expr(c, n);
    if(!is_text(v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    return rbc_as(c, v, RBIR_STR, 0);
}

static int32_t konst(rbc_ctx *c, double value, rbir_type t)
{
    rbc_kval k;
    memset(&k, 0, sizeof k);
    k.type = t == RBIR_I16 ? RB_INTEGER : t == RBIR_I32 ? RB_LONG : RB_DOUBLE;
    k.num  = t == RBIR_I16   ? rbrt_integer((rb_integer)value)
             : t == RBIR_I32 ? rbrt_long((rb_long)value)
                             : rbrt_double(value);
    return rbc_kval_operand(c, k, t);
}

static int32_t kstr(rbc_ctx *c)
{
    rbc_kval k;
    memset(&k, 0, sizeof k);
    k.type = RB_STRING;
    k.s    = "";
    return rbc_kval_operand(c, k, RBIR_STR);
}

/** An optional numeric argument: its operand, or 0 when it is left out. */
static int32_t opt_op(rbc_ctx *c, const rbf_node *n, rbir_type t) { return n ? num_op(c, n, t) : konst(c, 0, t); }

/** A list of arguments for RT, built as they are lowered. */
typedef struct
{
    rbc_arg  a[12];
    uint32_t n;
} args;

static void add(args *l, int32_t op, rbir_type t)
{
    l->a[l->n].op  = op;
    l->a[l->n].t   = (uint8_t)t;
    l->a[l->n].ref = 0;
    l->n++;
}

static void add_ref(args *l, rbc_val v)
{
    l->a[l->n].op  = v.op;
    l->a[l->n].t   = v.st;
    l->a[l->n].ref = 1;
    l->n++;
}

static void call(rbc_ctx *c, rbir_rt fn, const args *l) { rbc_rt(c, fn, RBIR_VOID, l->a, l->n); }

/** Puts a width (a FIX's) or a size (a REC's) in the c of the ARG @p back instructions from the last. */
static void set_width(rbc_ctx *c, uint32_t back, uint32_t width)
{
    rbir_proc *p               = c->cur->ir;
    p->code[p->ncode - back].c = (int32_t)width;
}

/** A mask of the arguments given, then each, an INTEGER (0 when left out). */
static void masked(rbc_ctx *c, const rbf_node *s, uint32_t first, uint32_t count, args *l)
{
    int mask = 0;
    for(uint32_t i = 0; i < count; i++)
        if(kid(s, first + i)) mask |= 1 << i;
    add(l, konst(c, mask, RBIR_I16), RBIR_I16);
    for(uint32_t i = 0; i < count; i++) add(l, opt_op(c, kid(s, first + i), RBIR_I16), RBIR_I16);
}

/* ---- PRINT #, LPRINT, WRITE ------------------------------------------------------------------------------------- */

/**
 * PRINT #n and LPRINT: their items as PRINT's, to a file or the printer. @p file is the file's operand, or
 * RBIR_NO_OP for LPRINT.
 */
static void print_to(rbc_ctx *c, const rbf_node *s, int32_t file)
{
    bool lp       = file == RBIR_NO_OP;
    bool using    = s->kids[1] != NULL;
    rbir_rt f_num = lp ? RBIR_RT_LPRINT_NUM : RBIR_RT_PRINTF_NUM, f_str = lp ? RBIR_RT_LPRINT_STR : RBIR_RT_PRINTF_STR;
    if(using)
    {
        args l = {0};
        add(&l, lp ? konst(c, -1, RBIR_I16) : file, RBIR_I16);
        call(c, RBIR_RT_USING_TO, &l);
        l.n = 0;
        add(&l, str_op(c, s->kids[1]), RBIR_STR);
        call(c, RBIR_RT_USING_BEGIN, &l);
    }
    bool newline = true;
    for(uint32_t i = 2; i < s->nkids; i++)
    {
        const rbf_node *e = s->kids[i];
        args            l = {0};
        if(!lp && !using) add(&l, file, RBIR_I16);
        newline = true;
        if(e->kind == RBF_N_SEP)
        {
            newline = false;
            if(e->op == RBF_P_COMMA && !using) call(c, lp ? RBIR_RT_LPRINT_COMMA : RBIR_RT_PRINTF_COMMA, &l);
            continue;
        }
        if(e->kind == RBF_N_BUILTIN && (e->kw == RBF_KW_TAB || e->kw == RBF_KW_SPC) && !using)
        {
            add(&l, num_op(c, e->kids[0], RBIR_I16), RBIR_I16);
            bool tab = e->kw == RBF_KW_TAB;
            call(c,
                 lp ? (tab ? RBIR_RT_LPRINT_TAB : RBIR_RT_LPRINT_SPC) : (tab ? RBIR_RT_PRINTF_TAB : RBIR_RT_PRINTF_SPC),
                 &l);
            continue;
        }
        rbc_val v = rbc_expr(c, e);
        if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, e);
        if(is_text(v.bt))
        {
            add(&l, rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
            call(c, using ? RBIR_RT_USING_STR : f_str, &l);
        }
        else
        {
            v = rbc_load(c, v);
            add(&l, v.op, (rbir_type)v.st);
            call(c, using ? RBIR_RT_USING_NUM : f_num, &l);
        }
    }
    args l = {0};
    if(using)
    {
        add(&l, konst(c, newline, RBIR_I16), RBIR_I16);
        call(c, RBIR_RT_USING_END, &l);
        return;
    }
    if(!newline) return;
    if(!lp) add(&l, file, RBIR_I16);
    call(c, lp ? RBIR_RT_LPRINT_END : RBIR_RT_PRINTF_END, &l);
}

static void write_stmt(rbc_ctx *c, const rbf_node *s)
{
    int32_t file = s->kids[0] ? num_op(c, s->kids[0], RBIR_I16) : konst(c, 0, RBIR_I16);
    args    l    = {0};
    add(&l, file, RBIR_I16);
    if(s->nkids == 1)
    {
        call(c, RBIR_RT_WRITE_END, &l);
        return;
    }
    for(uint32_t i = 1; i < s->nkids; i++)
    {
        l.n       = 1;
        rbc_val v = rbc_expr(c, s->kids[i]);
        if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[i]);
        bool text = is_text(v.bt);
        if(text)
            add(&l, rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
        else
        {
            v = rbc_load(c, v);
            add(&l, v.op, (rbir_type)v.st);
        }
        add(&l, konst(c, i + 1 == s->nkids, RBIR_I16), RBIR_I16);
        call(c, text ? RBIR_RT_WRITE_STR : RBIR_RT_WRITE_NUM, &l);
    }
}

/** A variable read from a file or given by reference: a string or a number, not a record. */
static rbc_val variable(rbc_ctx *c, const rbf_node *n, bool records)
{
    rbc_val v = rbc_lvalue(c, n, true);
    if(v.bt == RB_USER && !records) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    return v;
}

/** Emits an RT whose last argument is a variable by reference, its width or size in the ARG's c. */
static void call_ref(rbc_ctx *c, rbir_rt fn, args *l, rbc_val v)
{
    add_ref(l, v);
    rbc_rt(c, fn, RBIR_VOID, l->a, l->n);
    if(v.st == RBIR_FIX) set_width(c, 1, v.width);
    if(v.st == RBIR_REC) set_width(c, 1, rbc_utype_size(c, v.utype));
}

static void input_file(rbc_ctx *c, const rbf_node *s, bool line)
{
    int32_t file = num_op(c, s->kids[0], RBIR_I16);
    for(uint32_t i = 2; i < s->nkids; i++)
    {
        rbc_val v = variable(c, s->kids[i], false);
        if(line && !is_text(v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[i]);
        args l = {0};
        add(&l, file, RBIR_I16);
        call_ref(c, line ? RBIR_RT_LINE_INPUT_FILE : RBIR_RT_INPUT_FILE, &l, v);
    }
}

/* ---- Files ------------------------------------------------------------------------------------------------------ */

static void open_stmt(rbc_ctx *c, const rbf_node *s)
{
    int  mode  = s->kw == RBF_KW_INPUT    ? 1
                 : s->kw == RBF_KW_OUTPUT ? 2
                 : s->kw == RBF_KW_APPEND ? 3
                 : s->kw == RBF_KW_BINARY ? 5
                                          : 4;
    int  flags = s->num.i;
    int  lock  = (flags >> 4) & 3;
    int  share = (flags & RBF_OPEN_SHARED) ? RBIO_SHARE_DENY_NONE
                 : lock == 1               ? RBIO_SHARE_DENY_READ
                 : lock == 2               ? RBIO_SHARE_DENY_WRITE
                 : lock == 3               ? RBIO_SHARE_DENY_ALL
                                           : RBIO_SHARE_COMPAT;
    args l     = {0};
    add(&l, str_op(c, s->kids[0]), RBIR_STR);
    add(&l, konst(c, mode, RBIR_I16), RBIR_I16);
    add(&l, konst(c, flags & (RBIO_ACCESS_READ | RBIO_ACCESS_WRITE), RBIR_I16), RBIR_I16);
    add(&l, konst(c, share, RBIR_I16), RBIR_I16);
    add(&l, num_op(c, s->kids[1], RBIR_I16), RBIR_I16);
    add(&l, s->kids[2] ? num_op(c, s->kids[2], RBIR_I32) : konst(c, INT32_MIN, RBIR_I32), RBIR_I32);
    call(c, RBIR_RT_OPEN, &l);
}

/** GET and PUT of a file: the record buffer, or a variable. */
static void get_put(rbc_ctx *c, const rbf_node *s, bool get)
{
    args l = {0};
    add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
    add(&l, s->kids[1] ? num_op(c, s->kids[1], RBIR_I32) : konst(c, INT32_MIN, RBIR_I32), RBIR_I32);
    if(!s->kids[2])
    {
        call(c, get ? RBIR_RT_GET_REC : RBIR_RT_PUT_REC, &l);
        return;
    }
    call_ref(c, get ? RBIR_RT_GET_VAR : RBIR_RT_PUT_VAR, &l, variable(c, s->kids[2], true));
}

static void field(rbc_ctx *c, const rbf_node *s)
{
    int32_t file = num_op(c, s->kids[0], RBIR_I16);
    for(uint32_t i = 1; i < s->nkids; i++)
    {
        const rbf_node *d = s->kids[i];
        args            l = {0};
        add(&l, file, RBIR_I16);
        add(&l, num_op(c, d->kids[0], RBIR_I16), RBIR_I16);
        add(&l, konst(c, i == 1, RBIR_I16), RBIR_I16);
        rbc_val v = rbc_lvalue(c, d->kids[1], true);
        if(v.st != RBIR_STR) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, d->kids[1]);
        call_ref(c, RBIR_RT_FIELD, &l, v);
    }
}

/** A statement of string arguments: KILL, NAME, MKDIR, CHDIR, RMDIR, ENVIRON, PLAY, DRAW, DATE$ =, TIME$ =. */
static void strings(rbc_ctx *c, const rbf_node *s, rbir_rt fn)
{
    args l = {0};
    for(uint32_t i = 0; i < s->nkids; i++) add(&l, str_op(c, s->kids[i]), RBIR_STR);
    call(c, fn, &l);
}

/** FILES and SHELL: a string that may be left out. */
static void optional_string(rbc_ctx *c, const rbf_node *s, rbir_rt fn)
{
    args l = {0};
    add(&l, konst(c, kid(s, 0) != NULL, RBIR_I16), RBIR_I16);
    add(&l, kid(s, 0) ? str_op(c, s->kids[0]) : kstr(c), RBIR_STR);
    call(c, fn, &l);
}

/* ---- Graphics --------------------------------------------------------------------------------------------------- */

static void point(rbc_ctx *c, const rbf_node *coord, args *l, int *flags, int step)
{
    if(coord && (coord->flags & RBF_F_STEP)) *flags |= step;
    add(l, coord ? num_op(c, coord->kids[0], RBIR_DBL) : konst(c, 0, RBIR_DBL), RBIR_DBL);
    add(l, coord ? num_op(c, coord->kids[1], RBIR_DBL) : konst(c, 0, RBIR_DBL), RBIR_DBL);
}

/** Lowers a graphics statement's arguments after its flags, which are put first once they are known. */
static void graphics(rbc_ctx *c, rbir_rt fn, args *l, int flags)
{
    l->a[0].op = konst(c, flags, RBIR_I16);
    call(c, fn, l);
}

/** The array GET, PUT and PALETTE USING name: the array, and its element where the image starts. */
static void image(rbc_ctx *c, const rbf_node *n, args *l)
{
    if(n->kind != RBF_N_VAR) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    bool     whole = !(n->flags & RBF_F_PARENS) || n->nkids == 0;
    rbc_sym *a     = rbc_array_sym(c, n, n->name, n->type, whole ? 0 : n->nkids, false);
    if(!a) rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, n);
    if(a->btype == RB_USER || is_text(a->btype)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    add(l, a->op, RBIR_ARR);
    l->a[l->n - 1].ref = 1;
    if(whole)
    {
        // The whole array: from its first element
        add(l, a->op, RBIR_ARR);
        l->a[l->n - 1].ref = 1;
        return;
    }
    add_ref(l, rbc_lvalue(c, n, false));
}

static void graphics_stmt(rbc_ctx *c, const rbf_node *s)
{
    args l = {0};
    int  f = 0;
    add(&l, 0, RBIR_I16);  // the flags, filled in last
    switch(s->kind)
    {
        case RBF_N_S_PSET:
        case RBF_N_S_PRESET:
            point(c, s->kids[0], &l, &f, RBIR_G_STEP);
            if(kid(s, 1)) f |= RBIR_G_COLOR;
            add(&l, opt_op(c, kid(s, 1), RBIR_I16), RBIR_I16);
            graphics(c, RBIR_RT_PSET, &l, f | (s->kind == RBF_N_S_PRESET ? RBIR_G_RESET : 0));
            return;
        case RBF_N_S_LINE:
            if(s->kids[0]) f |= RBIR_G_FROM;
            point(c, s->kids[0], &l, &f, RBIR_G_STEP);
            point(c, s->kids[1], &l, &f, RBIR_G_STEP2);
            if(s->kids[2]) f |= RBIR_G_COLOR;
            if(s->kids[3]) f |= RBIR_G_ASPECT;
            if(s->flags & RBF_F_BOX) f |= RBIR_G_START;
            if(s->flags & RBF_F_FILL) f |= RBIR_G_END;
            add(&l, opt_op(c, s->kids[2], RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, s->kids[3], RBIR_I16), RBIR_I16);
            graphics(c, RBIR_RT_LINE, &l, f);
            return;
        case RBF_N_S_CIRCLE:
            point(c, s->kids[0], &l, &f, RBIR_G_STEP);
            add(&l, num_op(c, s->kids[1], RBIR_DBL), RBIR_DBL);
            if(kid(s, 2)) f |= RBIR_G_COLOR;
            if(kid(s, 3)) f |= RBIR_G_START;
            if(kid(s, 4)) f |= RBIR_G_END;
            if(kid(s, 5)) f |= RBIR_G_ASPECT;
            add(&l, opt_op(c, kid(s, 2), RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 3), RBIR_DBL), RBIR_DBL);
            add(&l, opt_op(c, kid(s, 4), RBIR_DBL), RBIR_DBL);
            add(&l, opt_op(c, kid(s, 5), RBIR_DBL), RBIR_DBL);
            graphics(c, RBIR_RT_CIRCLE, &l, f);
            return;
        case RBF_N_S_PAINT:
        {
            point(c, s->kids[0], &l, &f, RBIR_G_STEP);
            const rbf_node *p = kid(s, 1);
            rbc_val         v;
            memset(&v, 0, sizeof v);
            if(p) v = rbc_expr(c, p);
            if(p && is_text(v.bt))
            {
                f |= RBIR_G_TILE;
                add(&l, konst(c, 0, RBIR_I16), RBIR_I16);
                add(&l, rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
            }
            else
            {
                if(p && !rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, p);
                if(p) f |= RBIR_G_COLOR;
                add(&l, p ? rbc_as(c, v, RBIR_I16, 0) : konst(c, 0, RBIR_I16), RBIR_I16);
                add(&l, kstr(c), RBIR_STR);
            }
            if(kid(s, 2)) f |= RBIR_G_START;
            add(&l, opt_op(c, kid(s, 2), RBIR_I16), RBIR_I16);
            if(kid(s, 3)) f |= RBIR_G_END;
            add(&l, kid(s, 3) ? str_op(c, s->kids[3]) : kstr(c), RBIR_STR);
            graphics(c, RBIR_RT_PAINT, &l, f);
            return;
        }
        case RBF_N_S_VIEW:
        case RBF_N_S_WINDOW:
            if(s->flags & RBF_F_SCREEN) f |= RBIR_G_RESET;
            if(s->nkids) f |= RBIR_G_FROM;
            point(c, kid(s, 0), &l, &f, 0);
            point(c, kid(s, 1), &l, &f, 0);
            if(s->kind == RBF_N_S_WINDOW)
            {
                graphics(c, RBIR_RT_WINDOW, &l, f);
                return;
            }
            if(kid(s, 2)) f |= RBIR_G_COLOR;
            if(kid(s, 3)) f |= RBIR_G_END;
            add(&l, opt_op(c, kid(s, 2), RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 3), RBIR_I16), RBIR_I16);
            graphics(c, RBIR_RT_VIEW, &l, f);
            return;
        case RBF_N_S_GGET:
            point(c, s->kids[0], &l, &f, RBIR_G_STEP);
            point(c, s->kids[1], &l, &f, RBIR_G_STEP2);
            image(c, s->kids[2], &l);
            graphics(c, RBIR_RT_GGET, &l, f);
            return;
        case RBF_N_S_GPUT:
        {
            point(c, s->kids[0], &l, &f, RBIR_G_STEP);
            int action = s->kw == RBF_KW_PSET     ? 1
                         : s->kw == RBF_KW_PRESET ? 2
                         : s->kw == RBF_KW_AND    ? 3
                         : s->kw == RBF_KW_OR     ? 4
                                                  : 0;
            add(&l, konst(c, action, RBIR_I16), RBIR_I16);
            image(c, s->kids[1], &l);
            graphics(c, RBIR_RT_GPUT, &l, f);
            return;
        }
        default:
            return;
    }
}

/* ---- Errors and events ------------------------------------------------------------------------------------------ */

static bool label_zero(const rbf_node *label) { return (label->flags & RBF_F_NUMBER) && label->num.i == 0; }

static uint8_t event_of(uint16_t kw)
{
    switch(kw)
    {
        case RBF_KW_TIMER:
            return RBIR_EV_TIMER;
        case RBF_KW_KEY:
            return RBIR_EV_KEY;
        case RBF_KW_PLAY:
            return RBIR_EV_PLAY;
        case RBF_KW_COM:
            return RBIR_EV_COM;
        case RBF_KW_STRIG:
            return RBIR_EV_STRIG;
        default:
            return RBIR_EV_PEN;
    }
}

static void events(rbc_ctx *c, const rbf_node *s)
{
    uint8_t   ev = event_of(s->kw);
    rbir_type t  = ev == RBIR_EV_TIMER ? RBIR_I32 : RBIR_I16;
    int32_t   n  = s->kids[0] ? num_op(c, s->kids[0], t) : RBIR_NO_OP;
    if(s->kind == RBF_N_S_EVENT)
    {
        int action = s->num.i == RBF_KW_ON ? RBIR_EVENT_ON : s->num.i == RBF_KW_STOP ? RBIR_EVENT_STOP : RBIR_EVENT_OFF;
        rbc_emit(c, RBIR_EVENT, t, RBIR_VOID, ev, 0, n, action);
        return;
    }
    const rbf_node *label = s->kids[1];
    uint32_t        i     = rbc_emit(c, RBIR_ONEVENT, t, RBIR_VOID, ev, RBIR_NO_OP, n, 0);
    if(!label_zero(label)) rbc_module_label(c, label, i, s);
}

/* ---- Statements ------------------------------------------------------------------------------------------------- */

bool rbc_lower_part(rbc_ctx *c, const rbf_node *s)
{
    args l = {0};
    switch(s->kind)
    {
        /* The hardware */
        case RBF_N_S_POKE:
        case RBF_N_S_OUT:
            add(&l, num_op(c, s->kids[0], RBIR_I32), RBIR_I32);
            add(&l, num_op(c, s->kids[1], RBIR_I32), RBIR_I32);
            call(c, s->kind == RBF_N_S_POKE ? RBIR_RT_POKE : RBIR_RT_OUT, &l);
            return true;
        case RBF_N_S_WAIT:
            add(&l, num_op(c, s->kids[0], RBIR_I32), RBIR_I32);
            add(&l, num_op(c, s->kids[1], RBIR_I32), RBIR_I32);
            add(&l, opt_op(c, kid(s, 2), RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_WAIT, &l);
            return true;
        case RBF_N_S_DEF_SEG:
            add(&l, konst(c, s->nkids != 0, RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 0), RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_DEF_SEG, &l);
            return true;
        case RBF_N_S_BLOAD:
            add(&l, str_op(c, s->kids[0]), RBIR_STR);
            add(&l, konst(c, kid(s, 1) != NULL, RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 1), RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_BLOAD, &l);
            return true;
        case RBF_N_S_BSAVE:
            add(&l, str_op(c, s->kids[0]), RBIR_STR);
            add(&l, num_op(c, s->kids[1], RBIR_I32), RBIR_I32);
            add(&l, num_op(c, s->kids[2], RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_BSAVE, &l);
            return true;

        case RBF_N_S_PRINT:
            print_to(c, s, num_op(c, s->kids[0], RBIR_I16));
            return true;
        case RBF_N_S_LPRINT:
            print_to(c, s, RBIR_NO_OP);
            return true;
        case RBF_N_S_WRITE:
            write_stmt(c, s);
            return true;
        case RBF_N_S_INPUT:
            input_file(c, s, false);
            return true;
        case RBF_N_S_LINE_INPUT:
            input_file(c, s, true);
            return true;
        case RBF_N_S_OPEN:
            open_stmt(c, s);
            return true;
        case RBF_N_S_OPEN_OLD:
            add(&l, str_op(c, s->kids[0]), RBIR_STR);
            add(&l, num_op(c, s->kids[1], RBIR_I16), RBIR_I16);
            add(&l, str_op(c, s->kids[2]), RBIR_STR);
            add(&l, s->kids[3] ? num_op(c, s->kids[3], RBIR_I32) : konst(c, INT32_MIN, RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_OPEN_OLD, &l);
            return true;
        case RBF_N_S_CLOSE:
            if(!s->nkids) call(c, RBIR_RT_CLOSE_ALL, &l);
            for(uint32_t i = 0; i < s->nkids; i++)
            {
                l.n = 0;
                add(&l, num_op(c, s->kids[i], RBIR_I16), RBIR_I16);
                call(c, RBIR_RT_CLOSE, &l);
            }
            return true;
        case RBF_N_S_RESET:
            call(c, RBIR_RT_CLOSE_ALL, &l);
            return true;
        case RBF_N_S_GET:
        case RBF_N_S_PUT:
            get_put(c, s, s->kind == RBF_N_S_GET);
            return true;
        case RBF_N_S_FIELD:
            field(c, s);
            return true;
        case RBF_N_S_SEEK:
            add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
            add(&l, num_op(c, s->kids[1], RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_SEEK, &l);
            return true;
        case RBF_N_S_LOCK:
        case RBF_N_S_UNLOCK:
            add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
            for(int i = 1; i <= 2; i++)
                add(&l, s->kids[i] ? num_op(c, s->kids[i], RBIR_I32) : konst(c, INT32_MIN, RBIR_I32), RBIR_I32);
            call(c, s->kind == RBF_N_S_LOCK ? RBIR_RT_LOCK : RBIR_RT_UNLOCK, &l);
            return true;
        case RBF_N_S_KILL:
            strings(c, s, RBIR_RT_KILL);
            return true;
        case RBF_N_S_NAME:
            strings(c, s, RBIR_RT_NAME);
            return true;
        case RBF_N_S_MKDIR:
            strings(c, s, RBIR_RT_MKDIR);
            return true;
        case RBF_N_S_CHDIR:
            strings(c, s, RBIR_RT_CHDIR);
            return true;
        case RBF_N_S_RMDIR:
            strings(c, s, RBIR_RT_RMDIR);
            return true;
        case RBF_N_S_ENVIRON:
            strings(c, s, RBIR_RT_ENVIRON);
            return true;
        case RBF_N_S_FILES:
            optional_string(c, s, RBIR_RT_FILES);
            return true;
        case RBF_N_S_SHELL:
            optional_string(c, s, RBIR_RT_SHELL);
            return true;

        /* The console */
        case RBF_N_S_SCREEN:
            masked(c, s, 0, 4, &l);
            call(c, RBIR_RT_SCREEN, &l);
            return true;
        case RBF_N_S_COLOR:
            masked(c, s, 0, 3, &l);
            call(c, RBIR_RT_COLOR, &l);
            return true;
        case RBF_N_S_LOCATE:
            masked(c, s, 0, 5, &l);
            call(c, RBIR_RT_LOCATE, &l);
            return true;
        case RBF_N_S_CLS:
            add(&l, kid(s, 0) ? num_op(c, s->kids[0], RBIR_I16) : konst(c, -1, RBIR_I16), RBIR_I16);
            call(c, RBIR_RT_CLS, &l);
            return true;
        case RBF_N_S_WIDTH:
            switch(s->op)
            {
                case 1:
                    add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
                    add(&l, num_op(c, s->kids[1], RBIR_I16), RBIR_I16);
                    call(c, RBIR_RT_WIDTH_FILE, &l);
                    break;
                case 2:
                    add(&l, str_op(c, s->kids[0]), RBIR_STR);
                    add(&l, num_op(c, s->kids[1], RBIR_I16), RBIR_I16);
                    call(c, RBIR_RT_WIDTH_DEVICE, &l);
                    break;
                case 3:
                    add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
                    call(c, RBIR_RT_WIDTH_LPRINT, &l);
                    break;
                default:
                    masked(c, s, 0, 2, &l);
                    call(c, RBIR_RT_WIDTH, &l);
                    break;
            }
            return true;
        case RBF_N_S_VIEW_PRINT:
            add(&l, konst(c, s->nkids != 0, RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 0), RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 1), RBIR_I16), RBIR_I16);
            call(c, RBIR_RT_VIEW_PRINT, &l);
            return true;
        case RBF_N_S_PCOPY:
            add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
            add(&l, num_op(c, s->kids[1], RBIR_I16), RBIR_I16);
            call(c, RBIR_RT_PCOPY, &l);
            return true;
        case RBF_N_S_KEY:
            if(s->kw == RBF_KW_LIST)
                call(c, RBIR_RT_KEY_LIST, &l);
            else if(s->kw == RBF_KW_ON || s->kw == RBF_KW_OFF)
            {
                add(&l, konst(c, s->kw == RBF_KW_ON, RBIR_I16), RBIR_I16);
                call(c, RBIR_RT_KEY_LINE, &l);
            }
            else
            {
                add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
                add(&l, str_op(c, s->kids[1]), RBIR_STR);
                call(c, RBIR_RT_KEY_SET, &l);
            }
            return true;
        case RBF_N_S_DATE:
            strings(c, s, RBIR_RT_DATE_SET);
            return true;
        case RBF_N_S_TIME:
            strings(c, s, RBIR_RT_TIME_SET);
            return true;
        case RBF_N_S_SLEEP:
            add(&l, konst(c, kid(s, 0) != NULL, RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 0), RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_SLEEP, &l);
            return true;

        /* Sound */
        case RBF_N_S_BEEP:
            call(c, RBIR_RT_BEEP, &l);
            return true;
        case RBF_N_S_SOUND:
            add(&l, num_op(c, s->kids[0], RBIR_DBL), RBIR_DBL);
            add(&l, num_op(c, s->kids[1], RBIR_DBL), RBIR_DBL);
            call(c, RBIR_RT_SOUND, &l);
            return true;
        case RBF_N_S_PLAY:
            strings(c, s, RBIR_RT_PLAY);
            return true;
        case RBF_N_S_DRAW:
            strings(c, s, RBIR_RT_DRAW);
            return true;

        /* Graphics */
        case RBF_N_S_PSET:
        case RBF_N_S_PRESET:
        case RBF_N_S_LINE:
        case RBF_N_S_CIRCLE:
        case RBF_N_S_PAINT:
        case RBF_N_S_VIEW:
        case RBF_N_S_WINDOW:
        case RBF_N_S_GGET:
        case RBF_N_S_GPUT:
            graphics_stmt(c, s);
            return true;
        case RBF_N_S_PALETTE:
            if(s->flags & RBF_F_USING)
            {
                image(c, s->kids[0], &l);
                call(c, RBIR_RT_PALETTE_USING, &l);
            }
            else if(!s->nkids)
                call(c, RBIR_RT_PALETTE_RESET, &l);
            else
            {
                add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
                add(&l, num_op(c, s->kids[1], RBIR_I32), RBIR_I32);
                call(c, RBIR_RT_PALETTE, &l);
            }
            return true;

        /* Errors and events */
        case RBF_N_S_ON_ERROR:
        {
            uint32_t i = rbc_emit(c, RBIR_ONERROR, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, 0, 0);
            if(!label_zero(s->kids[0])) rbc_module_label(c, s->kids[0], i, s);
            return true;
        }
        case RBF_N_S_RESUME:
        {
            // QBasic's handlers are in the main module's code: RESUME is nowhere else
            if(c->cur->kind != RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ILLEGAL_IN_PROCEDURE, s);
            const rbf_node *label = kid(s, 0);
            uint8_t         x     = s->kw == RBF_KW_NEXT          ? RBIR_RESUME_NEXT
                                    : label && !label_zero(label) ? RBIR_RESUME_LABEL
                                                                  : RBIR_RESUME_RETRY;
            uint32_t        i     = rbc_emit(c, RBIR_RESUME, RBIR_VOID, RBIR_VOID, x, RBIR_NO_OP, 0, 0);
            if(x == RBIR_RESUME_LABEL) rbc_module_label(c, label, i, s);
            return true;
        }
        case RBF_N_S_CLEAR:
            // The string space's size and the first argument of older BASICs are checked, then left alone
            for(uint32_t i = 0; i < 2; i++)
                if(kid(s, i)) num_op(c, s->kids[i], RBIR_DBL);
            add(&l, konst(c, kid(s, 2) != NULL, RBIR_I16), RBIR_I16);
            add(&l, opt_op(c, kid(s, 2), RBIR_I32), RBIR_I32);
            call(c, RBIR_RT_CLEAR, &l);
            return true;
        case RBF_N_S_RUN:
            if(kid(s, 0) && s->kids[0]->kind != RBF_N_LABEL)
            {
                add(&l, str_op(c, s->kids[0]), RBIR_STR);
                call(c, RBIR_RT_RUN_FILE, &l);
                return true;
            }
            rbc_emit(c, RBIR_RT, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, RBIR_RT_RUN, 1);
            {
                // The instruction to start at: the main module's first, or the line's, which is resolved later
                uint32_t at = rbc_emit(c, RBIR_ARG, RBIR_VOID, RBIR_VOID, 0, 0, 0, 0);
                if(kid(s, 0)) rbc_module_label(c, s->kids[0], at, s);
            }
            return true;
        case RBF_N_S_CHAIN:
            add(&l, str_op(c, s->kids[0]), RBIR_STR);
            call(c, RBIR_RT_CHAIN, &l);
            return true;
        case RBF_N_S_IOCTL:
            add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
            add(&l, str_op(c, s->kids[1]), RBIR_STR);
            call(c, RBIR_RT_IOCTL, &l);
            return true;
        case RBF_N_S_ERROR:
            add(&l, num_op(c, s->kids[0], RBIR_I16), RBIR_I16);
            call(c, RBIR_RT_ERROR, &l);
            return true;
        case RBF_N_S_ON_EVENT:
        case RBF_N_S_EVENT:
            // QBasic 1.1 stops every user event statement with Advanced feature unavailable when it runs (D339)
            if(s->kw == RBF_KW_UEVENT) return false;
            events(c, s);
            return true;
        default:
            return false;
    }
}

/* ---- Functions -------------------------------------------------------------------------------------------------- */

static rbc_val value(rbc_ctx *c, rbir_rt fn, rb_type bt, const args *l, const rbf_node *n)
{
    rbir_type st = rbc_value_type(bt);
    return rbc_mkval(rbc_rt(c, fn, st, l->a, l->n), st, bt, n);
}

/**
 * VARPTR's and VARSEG's argument: the variable or array that holds it, then the variable or element, each by reference
 * with its width or size, so that the machine gives the model the whole block (D327).
 */
static rbc_val where(rbc_ctx *c, rbir_rt fn, const rbf_node *n)
{
    args    l = {0};
    rbc_val v = rbc_lvalue(c, n->kids[0], false);
    rbc_val h = c->holder;
    add_ref(&l, h);
    add_ref(&l, v);
    rbc_val r = value(c, fn, RB_INTEGER, &l, n);
    if(h.st == RBIR_FIX) set_width(c, 2, h.width);
    if(h.st == RBIR_REC) set_width(c, 2, rbc_utype_size(c, h.utype));
    if(v.st == RBIR_FIX) set_width(c, 1, v.width);
    if(v.st == RBIR_REC) set_width(c, 1, rbc_utype_size(c, v.utype));
    return r;
}

bool rbc_part_function(rbc_ctx *c, const rbf_node *n, rbc_val *out)
{
    args l = {0};
    switch(n->kw)
    {
        /* The hardware */
        case RBF_KW_PEEK:
        case RBF_KW_INP:
            add(&l, num_op(c, n->kids[0], RBIR_I32), RBIR_I32);
            *out = value(c, n->kw == RBF_KW_PEEK ? RBIR_RT_PEEK : RBIR_RT_INP, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_STICK:
        case RBF_KW_STRIG:
        case RBF_KW_PEN:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            *out = value(c,
                         n->kw == RBF_KW_STICK   ? RBIR_RT_STICK
                         : n->kw == RBF_KW_STRIG ? RBIR_RT_STRIG
                                                 : RBIR_RT_PEN,
                         RB_INTEGER, &l, n);
            return true;
        case RBF_KW_VARPTR:
        case RBF_KW_VARSEG:
            *out = where(c, n->kw == RBF_KW_VARPTR ? RBIR_RT_VARPTR : RBIR_RT_VARSEG, n);
            return true;
        case RBF_KW_SADD:
        {
            rbc_val v = rbc_lvalue(c, n->kids[0], false);
            if(v.st != RBIR_STR) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[0]);
            add_ref(&l, v);
            *out = value(c, RBIR_RT_SADD, RB_INTEGER, &l, n);
            return true;
        }
        case RBF_KW_ERR:
            *out = value(c, RBIR_RT_ERR, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_ERL:
            *out = value(c, RBIR_RT_ERL, RB_LONG, &l, n);
            return true;
        case RBF_KW_CSRLIN:
            *out = value(c, RBIR_RT_CSRLIN, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_SCREEN:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            add(&l, num_op(c, n->kids[1], RBIR_I16), RBIR_I16);
            if(kid(n, 2)) add(&l, num_op(c, n->kids[2], RBIR_I16), RBIR_I16);
            *out = value(c, kid(n, 2) ? RBIR_RT_SCREEN_ATTR : RBIR_RT_SCREEN_FN, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_DATE_S:
            *out = value(c, RBIR_RT_DATE, RB_STRING, &l, n);
            return true;
        case RBF_KW_TIME_S:
            *out = value(c, RBIR_RT_TIME, RB_STRING, &l, n);
            return true;
        case RBF_KW_INPUT_S:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            if(kid(n, 1)) add(&l, num_op(c, n->kids[1], RBIR_I16), RBIR_I16);
            *out = value(c, kid(n, 1) ? RBIR_RT_INPUT_CHARS_FILE : RBIR_RT_INPUT_CHARS, RB_STRING, &l, n);
            return true;
        case RBF_KW_PLAY:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            *out = value(c, RBIR_RT_PLAY_FN, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_POINT:
            if(kid(n, 1))
            {
                add(&l, num_op(c, n->kids[0], RBIR_DBL), RBIR_DBL);
                add(&l, num_op(c, n->kids[1], RBIR_DBL), RBIR_DBL);
                *out = value(c, RBIR_RT_POINT, RB_INTEGER, &l, n);
                return true;
            }
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            *out = value(c, RBIR_RT_POINT_CURSOR, RB_SINGLE, &l, n);
            return true;
        case RBF_KW_PMAP:
            add(&l, num_op(c, n->kids[0], RBIR_DBL), RBIR_DBL);
            add(&l, num_op(c, n->kids[1], RBIR_I16), RBIR_I16);
            *out = value(c, RBIR_RT_PMAP, RB_SINGLE, &l, n);
            return true;
        case RBF_KW_VARPTR_S:
        {
            rbc_val v = variable(c, n->kids[0], false);
            add_ref(&l, v);
            int32_t d = rbc_rt(c, RBIR_RT_VARPTR_STR, RBIR_STR, l.a, l.n);
            if(v.st == RBIR_FIX) set_width(c, 1, v.width);
            *out = rbc_mkval(d, RBIR_STR, RB_STRING, n);
            return true;
        }
        case RBF_KW_LPOS:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            *out = value(c, RBIR_RT_LPOS, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_FREEFILE:
            *out = value(c, RBIR_RT_FREEFILE, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_EOF:
        case RBF_KW_LOF:
        case RBF_KW_LOC:
        case RBF_KW_SEEK:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            *out = value(c,
                         n->kw == RBF_KW_EOF   ? RBIR_RT_EOF
                         : n->kw == RBF_KW_LOF ? RBIR_RT_LOF
                         : n->kw == RBF_KW_LOC ? RBIR_RT_LOC
                                               : RBIR_RT_SEEK_FN,
                         n->kw == RBF_KW_EOF ? RB_INTEGER : RB_LONG, &l, n);
            return true;
        case RBF_KW_ENVIRON_S:
        {
            rbc_val v = rbc_expr(c, n->kids[0]);
            if(is_text(v.bt))
            {
                add(&l, rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
                *out = value(c, RBIR_RT_ENVIRON_NAME, RB_STRING, &l, n);
                return true;
            }
            if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[0]);
            add(&l, rbc_as(c, v, RBIR_I16, 0), RBIR_I16);
            *out = value(c, RBIR_RT_ENVIRON_INDEX, RB_STRING, &l, n);
            return true;
        }
        case RBF_KW_COMMAND_S:
            *out = value(c, RBIR_RT_COMMAND, RB_STRING, &l, n);
            return true;
        case RBF_KW_IOCTL_S:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            *out = value(c, RBIR_RT_IOCTL_FN, RB_STRING, &l, n);
            return true;
        case RBF_KW_FILEATTR:
            add(&l, num_op(c, n->kids[0], RBIR_I16), RBIR_I16);
            add(&l, num_op(c, n->kids[1], RBIR_I16), RBIR_I16);
            *out = value(c, RBIR_RT_FILEATTR, RB_LONG, &l, n);
            return true;
        case RBF_KW_SETMEM:
            add(&l, num_op(c, n->kids[0], RBIR_I32), RBIR_I32);
            *out = value(c, RBIR_RT_SETMEM, RB_LONG, &l, n);
            return true;
        case RBF_KW_ERDEV:
            *out = value(c, RBIR_RT_ERDEV, RB_INTEGER, &l, n);
            return true;
        case RBF_KW_ERDEV_S:
            *out = value(c, RBIR_RT_ERDEV_STR, RB_STRING, &l, n);
            return true;
        default:
            return false;
    }
}
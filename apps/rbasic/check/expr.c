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
 * @file expr.c
 * @brief The checker's expressions: names resolved, types given, constants folded, and their IR (D323).
 *
 * A name is resolved where it is used, as QBasic resolves it before running: a CONST, a FUNCTION's call, an array's
 * element (dimensioned, or used first with subscripts, which dimensions it from OPTION BASE to 10), a record's
 * element, or a variable of the type its suffix or the DEFtype of its first letter gives. A variable declared AS a
 * type takes no other suffix ("Duplicate definition"). Values are computed in their QBasic type: a SINGLE in a
 * double (RBIR_SNG), rounded where it is stored in a SINGLE's memory (RBIR_F32).
 */

#include "check/internal.h"

#include "common/errors.h"
#include "runtime/string.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ---- Values ----------------------------------------------------------------------------------------------------- */

static rbc_val mkval(int32_t op, rbir_type st, rb_type bt, const rbf_node *n)
{
    rbc_val v;
    memset(&v, 0, sizeof v);
    v.op    = op;
    v.st    = (uint8_t)st;
    v.bt    = (uint8_t)bt;
    v.node  = n;
    v.utype = UINT32_MAX;
    return v;
}

static rbc_val kvalue(rbc_kval k, const rbf_node *n)
{
    rbc_val v = mkval(RBIR_NO_OP, rbc_value_type(k.type), k.type, n);
    v.isconst = 1;
    v.k       = k;
    return v;
}

static rbc_kval knum(rbrt_num num)
{
    rbc_kval k;
    memset(&k, 0, sizeof k);
    k.type = num.type;
    k.num  = num;
    return k;
}

static bool is_string(rb_type bt) { return bt == RB_STRING || bt == RB_FIXED_STRING; }

/** Puts a constant in an operand of a value type (I16, I32, SNG, DBL or STR). */
int32_t rbc_kval_operand(rbc_ctx *c, rbc_kval k, rbir_type st)
{
    uint32_t idx;
    if(k.type == RB_STRING)
        idx = rbir_add_string(c->ir, k.s, k.len);
    else
        idx = rbir_add_number(c->ir, st, rbrt_value(k.num));
    if(idx == UINT32_MAX) rbc_oom(c);
    int32_t t = rbc_temp(c, st);
    rbc_emit(c, RBIR_LDK, st, RBIR_VOID, 0, t, (int32_t)idx, 0);
    return t;
}

int32_t rbc_as(rbc_ctx *c, rbc_val v, rbir_type st, uint32_t width)
{
    if(v.isconst)
    {
        if(st == RBIR_STR || v.k.type == RB_STRING) return rbc_kval_operand(c, v.k, RBIR_STR);
        rbrt_num out;
        rb_type  bt = st == RBIR_I16 ? RB_INTEGER : st == RBIR_I32 ? RB_LONG : st == RBIR_DBL ? RB_DOUBLE : RB_SINGLE;
        if((st == RBIR_I16 || st == RBIR_I32 || st == RBIR_SNG || st == RBIR_DBL) &&
           rbrt_convert(v.k.num, bt, &out) == RB_OK)
        {
            rbc_kval k = knum(out);
            return rbc_kval_operand(c, k, st);
        }
        // A conversion that fails, or one to memory, is done when the program runs, where QBasic raises its error
        v.op      = rbc_kval_operand(c, v.k, rbc_value_type(v.k.type));
        v.st      = (uint8_t)rbc_value_type(v.k.type);
        v.isconst = 0;
    }
    if(v.st == st && (st != RBIR_FIX || v.width == width)) return v.op;
    int32_t t = rbc_temp(c, st);
    int32_t w = 0;
    if(st == RBIR_FIX || v.st == RBIR_FIX) w = (int32_t)((st == RBIR_FIX ? width : 0) | (v.width << 16));
    rbc_emit(c, RBIR_MOV, st, (rbir_type)v.st, 0, t, v.op, w);
    return t;
}

rbc_val rbc_convert(rbc_ctx *c, rbc_val v, rb_type bt)
{
    if(is_string(bt) != is_string((rb_type)v.bt) || v.bt == RB_USER || bt == RB_USER)
        rbc_fail(c, RBC_MSG_TYPE_MISMATCH, v.node);
    rbir_type st = rbc_value_type(bt);
    if(v.isconst && v.k.type != RB_STRING)
    {
        rbrt_num out;
        if(rbrt_convert(v.k.num, bt, &out) == RB_OK) return kvalue(knum(out), v.node);
    }
    if(v.isconst) return v;
    rbc_val r = mkval(rbc_as(c, v, st, 0), st, bt == RB_FIXED_STRING ? RB_STRING : bt, v.node);
    return r;
}

/** A value's operand in its own value type: a SINGLE variable's float is widened, a fixed string made a string. */
static rbc_val load(rbc_ctx *c, rbc_val v)
{
    if(v.isconst)
    {
        rbir_type st = rbc_value_type(v.k.type);
        rbc_val   r  = mkval(rbc_kval_operand(c, v.k, st), st, v.k.type, v.node);
        return r;
    }
    if(v.st == RBIR_F32) return mkval(rbc_as(c, v, RBIR_SNG, 0), RBIR_SNG, RB_SINGLE, v.node);
    if(v.st == RBIR_FIX) return mkval(rbc_as(c, v, RBIR_STR, 0), RBIR_STR, RB_STRING, v.node);
    return v;
}

static int32_t rt(rbc_ctx *c, rbir_rt fn, rbir_type result, const rbc_arg *args, uint32_t n)
{
    int32_t dst = result == RBIR_VOID ? RBIR_NO_OP : rbc_temp(c, result);
    rbc_emit(c, RBIR_RT, result, RBIR_VOID, 0, dst, (int32_t)fn, (int32_t)n);
    for(uint32_t i = 0; i < n; i++)
        rbc_emit(c, RBIR_ARG, (rbir_type)args[i].t, RBIR_VOID, args[i].ref, args[i].op, 0, 0);
    return dst;
}

int32_t rbc_rt(rbc_ctx *c, rbir_rt fn, rbir_type result, const rbc_arg *args, uint32_t n)
{ return rt(c, fn, result, args, n); }

rbc_val rbc_mkval(int32_t op, rbir_type st, rb_type bt, const rbf_node *n) { return mkval(op, st, bt, n); }

rbc_val rbc_load(rbc_ctx *c, rbc_val v) { return load(c, v); }

/* ---- Constants -------------------------------------------------------------------------------------------------- */

static rbc_msg runtime_msg(int err)
{
    switch(err)
    {
        case RB_ERR_OVERFLOW:
            return RBC_MSG_OVERFLOW;
        case RB_ERR_DIVISION_BY_ZERO:
            return RBC_MSG_DIVISION_BY_ZERO;
        default:
            return RBC_MSG_ILLEGAL_FUNCTION_CALL;
    }
}

static rbrt_op binop(uint8_t op)
{
    switch(op)
    {
        case RBF_OP_POW:
            return RBRT_POW;
        case RBF_OP_MUL:
            return RBRT_MUL;
        case RBF_OP_DIV:
            return RBRT_DIV;
        case RBF_OP_IDIV:
            return RBRT_IDIV;
        case RBF_OP_MOD:
            return RBRT_MOD;
        case RBF_OP_ADD:
            return RBRT_ADD;
        case RBF_OP_SUB:
            return RBRT_SUB;
        case RBF_OP_EQ:
            return RBRT_EQ;
        case RBF_OP_NE:
            return RBRT_NE;
        case RBF_OP_LT:
            return RBRT_LT;
        case RBF_OP_GT:
            return RBRT_GT;
        case RBF_OP_LE:
            return RBRT_LE;
        case RBF_OP_GE:
            return RBRT_GE;
        case RBF_OP_AND:
            return RBRT_AND;
        case RBF_OP_OR:
            return RBRT_OR;
        case RBF_OP_XOR:
            return RBRT_XOR;
        case RBF_OP_EQV:
            return RBRT_EQV;
        default:
            return RBRT_IMP;
    }
}

/** The number constant a NUM node holds. */
static rbc_kval num_node(const rbf_node *n)
{
    switch(n->type)
    {
        case RB_INTEGER:
            return knum(rbrt_integer((rb_integer)n->num.i));
        case RB_LONG:
            return knum(rbrt_long(n->num.i));
        case RB_DOUBLE:
            return knum(rbrt_double(n->num.d));
        default:
            return knum(rbrt_single(n->num.d));
    }
}

static rbc_sym *find_const(rbc_ctx *c, uint32_t name)
{
    rbc_sym *s = rbc_find(&c->cur->loc, name, RBC_CONST);
    if(!s && c->cur->parent) s = rbc_find(&c->cur->parent->loc, name, RBC_CONST);
    if(!s) s = rbc_find(&c->glob, name, RBC_CONST);
    return s;
}

rbc_kval rbc_const_expr(rbc_ctx *c, const rbf_node *n)
{
    switch(n->kind)
    {
        case RBF_N_NUM:
            return num_node(n);
        case RBF_N_STR:
        {
            rbc_kval k;
            memset(&k, 0, sizeof k);
            k.type = RB_STRING;
            k.s    = n->text;
            k.len  = n->textlen;
            return k;
        }
        case RBF_N_PAREN:
        case RBF_N_PLUS:
            return rbc_const_expr(c, n->kids[0]);
        case RBF_N_NEG:
        case RBF_N_NOT:
        {
            rbc_kval a = rbc_const_expr(c, n->kids[0]);
            if(a.type == RB_STRING) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[0]);
            rbrt_num r;
            int      err = n->kind == RBF_N_NEG ? rbrt_negate(a.num, &r) : rbrt_not(a.num, &r);
            if(err) rbc_fail(c, runtime_msg(err), n);
            return knum(r);
        }
        case RBF_N_BINARY:
        {
            rbc_kval a  = rbc_const_expr(c, n->kids[0]);
            rbc_kval b  = rbc_const_expr(c, n->kids[1]);
            rbrt_op  op = binop(n->op);
            if((a.type == RB_STRING) != (b.type == RB_STRING)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[1]);
            if(a.type == RB_STRING)
            {
                if(op == RBRT_ADD)
                {
                    // Concatenations of constants live as long as the program's names: the pool keeps them
                    char *s = malloc(a.len + b.len + 1);
                    if(!s) rbc_oom(c);
                    memcpy(s, a.s, a.len);
                    memcpy(s + a.len, b.s, b.len);
                    uint32_t idx = rbir_add_string(c->ir, s, a.len + b.len);
                    free(s);
                    if(idx == UINT32_MAX) rbc_oom(c);
                    a.s = c->ir->pool + c->ir->consts[idx].off;
                    a.len += b.len;
                    return a;
                }
                if(op < RBRT_EQ) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[1]);
                rbrt_str x = rbrt_str_view(a.s, a.len), y = rbrt_str_view(b.s, b.len);
                int      cmp = rbrt_str_compare(&x, &y);
                bool     t   = op == RBRT_EQ   ? cmp == 0
                               : op == RBRT_NE ? cmp != 0
                               : op == RBRT_LT ? cmp < 0
                               : op == RBRT_LE ? cmp <= 0
                               : op == RBRT_GT ? cmp > 0
                                               : cmp >= 0;
                return knum(rbrt_integer(t ? -1 : 0));
            }
            rbrt_num r;
            int      err = rbrt_binary(op, a.num, b.num, &r);
            if(err) rbc_fail(c, runtime_msg(err), n);
            return knum(r);
        }
        case RBF_N_VAR:
            if(!(n->flags & (RBF_F_PARENS | RBF_F_DOTTED)))
            {
                rbc_sym *s = find_const(c, n->name);
                if(s && (n->type == RB_TYPE_NONE || n->type == s->btype)) return s->k;
            }
            rbc_fail(c, RBC_MSG_INVALID_CONSTANT, n);
        default:
            rbc_fail(c, RBC_MSG_INVALID_CONSTANT, n);
    }
}

/* ---- Names ------------------------------------------------------------------------------------------------------ */

/** Does a symbol answer to a name with this suffix? A name declared AS a type takes no other suffix. */
static bool matches(rbc_ctx *c, const rbc_sym *s, uint8_t suffix, rb_type bt, const rbf_node *n)
{
    if(s->as)
    {
        if(suffix == RB_TYPE_NONE) return true;
        rb_type have = s->btype == RB_FIXED_STRING ? RB_STRING : (rb_type)s->btype;
        if(have == suffix) return true;
        rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
    }
    return s->btype == bt;
}

static rbc_sym *lookup(rbc_ctx *c, rbc_scope *sc, uint32_t name, uint8_t kind, uint8_t suffix, rb_type bt,
                       bool shared_only, const rbf_node *n)
{
    for(uint32_t i = 0; i < sc->n; i++)
    {
        rbc_sym *s = &sc->v[i];
        if(s->name != name || s->kind != kind) continue;
        if(shared_only && !s->shared) continue;
        if(matches(c, s, suffix, bt, n)) return s;
    }
    return NULL;
}

/** Finds a variable or an array in the scopes the current procedure sees. */
static rbc_sym *find_sym(rbc_ctx *c, uint32_t name, uint8_t kind, uint8_t suffix, rb_type bt, const rbf_node *n)
{
    rbc_proc *p = c->cur;
    rbc_sym  *s = lookup(c, &p->loc, name, kind, suffix, bt, false, n);
    if(s) return s;
    if(p->kind == RBIR_PROC_DEFFN || p->kind == RBIR_PROC_MAIN)
        return lookup(c, &c->glob, name, kind, suffix, bt, false, n);
    return lookup(c, &c->glob, name, kind, suffix, bt, true, n);
}

/** The scope a new variable of the current procedure goes in, and whether its slot is global. */
rbc_scope *rbc_new_scope(rbc_ctx *c, bool *global)
{
    rbc_proc *p = c->cur;
    if(p->kind == RBIR_PROC_MAIN || p->kind == RBIR_PROC_DEFFN)
    {
        *global = true;
        return &c->glob;
    }
    *global = p->is_static;
    return &p->loc;
}

void rbc_check_proc_name(rbc_ctx *c, uint32_t name, const rbf_node *n)
{
    rbc_sig *sig = rbc_find_sig(c, name, -1);
    if(sig && sig->kind != RBIR_PROC_DEFFN) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
}

rbc_sym *rbc_var_sym(rbc_ctx *c, const rbf_node *n, uint32_t name, uint8_t suffix, bool create)
{
    rb_type  bt = suffix != RB_TYPE_NONE ? (rb_type)suffix : rbc_default_type(c, name);
    rbc_sym *s  = find_sym(c, name, RBC_VAR, suffix, bt, n);
    if(s || !create) return s;
    rbc_check_proc_name(c, name, n);
    bool       global;
    rbc_scope *sc = rbc_new_scope(c, &global);
    rbc_sym    ns;
    memset(&ns, 0, sizeof ns);
    ns.name  = name;
    ns.kind  = RBC_VAR;
    ns.btype = (uint8_t)bt;
    ns.utype = UINT32_MAX;
    ns.op    = rbc_new_var_slot(c, bt, 0, UINT32_MAX, name, global);
    return rbc_add(c, sc, &ns);
}

/** Makes an array's slot: its elements' type and size, and its bounds when it is $STATIC. */
static int32_t array_slot(rbc_ctx *c, rb_type bt, uint32_t width, uint32_t utype, uint32_t name, bool global,
                          const int32_t *bounds, uint32_t ndims)
{
    rbir_slot s;
    memset(&s, 0, sizeof s);
    s.type   = RBIR_ARR;
    s.etype  = (uint8_t)rbc_storage_type(bt);
    s.size   = s.etype == RBIR_FIX ? width : s.etype == RBIR_REC ? rbc_utype_size(c, utype) : rbir_type_size(s.etype);
    s.name   = name;
    s.btype  = (uint8_t)bt;
    s.utype  = utype;
    s.bounds = 0;
    if(bounds)
    {
        s.flags  = RBIR_SF_STATIC;
        s.ndims  = (uint8_t)ndims;
        s.bounds = rbir_add_bounds(c->ir, bounds, ndims * 2);
        if(s.bounds == UINT32_MAX) rbc_oom(c);
    }
    uint32_t i = rbir_add_slot(c->ir, global ? NULL : c->cur->ir, &s);
    if(i == UINT32_MAX) rbc_oom(c);
    c->any_array = true;
    return global ? (int32_t)(i | RBIR_GLOBAL) : (int32_t)i;
}

void rbc_set_static_bounds(rbc_ctx *c, rbc_sym *s, const int32_t *bounds, uint32_t ndims)
{
    rbir_slot *slot =
        (s->op & RBIR_GLOBAL) ? &c->ir->globals[s->op & RBIR_SLOT_MASK] : &c->cur->ir->slots[s->op & RBIR_SLOT_MASK];
    slot->flags |= RBIR_SF_STATIC;
    slot->ndims  = (uint8_t)ndims;
    slot->bounds = rbir_add_bounds(c->ir, bounds, ndims * 2);
    if(slot->bounds == UINT32_MAX) rbc_oom(c);
}

rbc_sym *rbc_new_array(rbc_ctx *c, uint32_t name, rb_type bt, uint32_t width, uint32_t utype, bool as,
                       const int32_t *bounds, uint32_t ndims, const rbf_node *n)
{
    rbc_check_proc_name(c, name, n);
    // A constant's name is not an array's, whatever its case or suffix: QBasic says so at the DIM
    if(find_const(c, name)) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
    bool       global;
    rbc_scope *sc = rbc_new_scope(c, &global);
    rbc_sym    ns;
    memset(&ns, 0, sizeof ns);
    ns.name    = name;
    ns.kind    = RBC_ARRAY;
    ns.btype   = (uint8_t)bt;
    ns.as      = as;
    ns.width   = width;
    ns.utype   = utype;
    ns.ndims   = (uint8_t)ndims;
    ns.dynamic = bounds == NULL;
    ns.dimmed  = bounds != NULL;
    ns.op      = array_slot(c, bt, width, utype, name, global, bounds, ndims);
    return rbc_add(c, sc, &ns);
}

rbc_sym *rbc_array_sym(rbc_ctx *c, const rbf_node *n, uint32_t name, uint8_t suffix, uint32_t ndims, bool create)
{
    rb_type  bt = suffix != RB_TYPE_NONE ? (rb_type)suffix : rbc_default_type(c, name);
    rbc_sym *s  = find_sym(c, name, RBC_ARRAY, suffix, bt, n);
    if(s)
    {
        if(ndims && s->ndims && s->ndims != ndims) rbc_fail(c, RBC_MSG_WRONG_DIMENSIONS, n);
        if(ndims && !s->ndims) s->ndims = (uint8_t)ndims;
        return s;
    }
    if(!create) return NULL;
    // A procedure's arrays must be dimensioned; the main module's are made by their first use
    if(c->cur->kind != RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, n);
    // An array used before any DIM: OPTION BASE to 10 in each dimension
    int32_t bounds[2 * RBIR_MAX_DIMS];
    for(uint32_t i = 0; i < ndims; i++)
    {
        bounds[2 * i]     = c->option_base;
        bounds[2 * i + 1] = 10;
    }
    rbc_sym *a = rbc_new_array(c, name, bt, 0, UINT32_MAX, false, bounds, ndims, n);
    return a;
}

/* ---- References ------------------------------------------------------------------------------------------------- */

/** The operand of a scalar's storage reached through an address in a PTR temporary. */
static rbc_val through(int32_t ptr, rbir_type st, rb_type bt, uint32_t width, uint32_t utype, const rbf_node *n)
{
    bool    direct = st == RBIR_FIX || st == RBIR_REC;
    rbc_val v      = mkval(direct ? ptr : ptr | RBIR_INDIRECT, st, bt, n);
    v.width        = width;
    v.utype        = utype;
    v.lvalue       = 1;
    return v;
}

static rbc_val sym_value(const rbc_sym *s, const rbf_node *n)
{
    rbc_val v = mkval(s->op, rbc_storage_type((rb_type)s->btype), (rb_type)s->btype, n);
    v.width   = s->width;
    v.utype   = s->utype;
    v.lvalue  = 1;
    return v;
}

/** An array's element: subscripts into a run of INTEGER temporaries, ELEM, and the element's storage. */
static rbc_val element(rbc_ctx *c, const rbc_sym *s, const rbf_node *n)
{
    uint32_t nd    = n->nkids;
    int32_t  first = rbc_temp_block(c, nd);
    for(uint32_t i = 0; i < nd; i++)
    {
        rbc_val sub = rbc_expr(c, n->kids[i]);
        if(!rbc_is_numeric((rb_type)sub.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[i]);
        int32_t dst = first + (int32_t)i;
        if(sub.isconst)
        {
            rbrt_num out;
            if(rbrt_convert(sub.k.num, RB_INTEGER, &out) == RB_OK)
            {
                uint32_t idx = rbir_add_number(c->ir, RBIR_I16, out.i);
                if(idx == UINT32_MAX) rbc_oom(c);
                rbc_emit(c, RBIR_LDK, RBIR_I16, RBIR_VOID, 0, dst, (int32_t)idx, 0);
                continue;
            }
            sub = load(c, sub);
        }
        rbc_emit(c, RBIR_MOV, RBIR_I16, (rbir_type)sub.st, 0, dst, sub.op, 0);
    }
    int32_t ptr = rbc_temp(c, RBIR_PTR);
    rbc_emit(c, RBIR_ELEM, RBIR_PTR, RBIR_VOID, (uint8_t)nd, ptr, s->op, first);
    return through(ptr, rbc_storage_type((rb_type)s->btype), (rb_type)s->btype, s->width, s->utype, n);
}

/** Splits a dotted name at its periods and finds each part's name; false if a part is no name. */
static uint32_t split_dots(rbc_ctx *c, uint32_t name, uint32_t *parts, uint32_t max)
{
    const char *s = rbc_name(c, name);
    uint32_t    n = 0;
    while(*s && n < max)
    {
        const char *e = strchr(s, '.');
        size_t      l = e ? (size_t)(e - s) : strlen(s);
        parts[n++]    = rbf_names_find(c->prog->names, s, l);
        if(!e) break;
        s = e + 1;
    }
    return n;
}

/** Follows a record's elements, from a REC operand, by the names in parts. */
static rbc_val members(rbc_ctx *c, rbc_val rec, const uint32_t *parts, uint32_t n, uint8_t suffix, const rbf_node *at)
{
    for(uint32_t i = 0; i < n; i++)
    {
        if(rec.st != RBIR_REC) rbc_fail(c, RBC_MSG_ELEMENT_NOT_DEFINED, at);
        const rbir_utype   *u  = &c->ir->utypes[rec.utype];
        const rbir_element *el = NULL;
        for(uint32_t k = 0; k < u->nelements; k++)
            if(u->elements[k].name == parts[i]) el = &u->elements[k];
        if(!el) rbc_fail(c, RBC_MSG_ELEMENT_NOT_DEFINED, at);
        int32_t ptr = rbc_temp(c, RBIR_PTR);
        rbc_emit(c, RBIR_FLD, RBIR_PTR, RBIR_VOID, 0, ptr, rec.op, (int32_t)el->offset);
        rec = through(ptr, (rbir_type)el->type, (rb_type)el->btype, el->type == RBIR_FIX ? el->size : 0, el->utype, at);
    }
    if(suffix != RB_TYPE_NONE)
    {
        rb_type have = rec.bt == RB_FIXED_STRING ? RB_STRING : (rb_type)rec.bt;
        if(have != suffix) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, at);
    }
    return rec;
}

/** A dotted name: a record's elements when its first part is a record variable, else a variable with periods. */
static bool dotted(rbc_ctx *c, const rbf_node *n, rbc_val *out)
{
    uint32_t parts[64];
    uint32_t np = split_dots(c, n->name, parts, 64);
    if(np < 2 || parts[0] == RBF_NO_NAME) return false;
    rbc_sym  *s = NULL;
    rbc_proc *p = c->cur;
    for(rbc_scope *sc = &p->loc;; sc = &c->glob)
    {
        for(uint32_t i = 0; i < sc->n && !s; i++)
            if(sc->v[i].name == parts[0] && sc->v[i].kind == RBC_VAR && sc->v[i].btype == RB_USER &&
               (sc == &p->loc || p->kind == RBIR_PROC_MAIN || p->kind == RBIR_PROC_DEFFN || sc->v[i].shared))
                s = &sc->v[i];
        if(s || sc == &c->glob) break;
    }
    if(!s) return false;
    for(uint32_t i = 1; i < np; i++)
        if(parts[i] == RBF_NO_NAME) rbc_fail(c, RBC_MSG_ELEMENT_NOT_DEFINED, n);
    *out      = members(c, sym_value(s, n), parts + 1, np - 1, n->type, n);
    c->holder = sym_value(s, n);
    return true;
}

/** Is the current procedure FUNCTION @p name, or DEF FN @p name, whose name is its result? */
static bool is_own_result(rbc_ctx *c, uint32_t name)
{
    rbc_proc *p = c->cur;
    return (p->kind == RBIR_PROC_FUNCTION || p->kind == RBIR_PROC_DEFFN) && p->sig && p->sig->name == name;
}

static rbc_val result_slot(rbc_ctx *c, const rbf_node *n)
{
    rbc_proc *p = c->cur;
    rbc_val   v = mkval((int32_t)p->ir->result, rbc_storage_type((rb_type)p->sig->btype), (rb_type)p->sig->btype, n);
    v.lvalue    = 1;
    return v;
}

rbc_val rbc_lvalue(rbc_ctx *c, const rbf_node *n, bool assign)
{
    switch(n->kind)
    {
        case RBF_N_VAR:
        {
            if(n->flags & RBF_F_PARENS)
            {
                if(n->nkids == 0) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
                rbc_sig *f = rbc_find_sig(c, n->name, RBIR_PROC_FUNCTION);
                if(f) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
                rbc_sym *s = rbc_array_sym(c, n, n->name, n->type, n->nkids, true);
                rbc_val  e = element(c, s, n);
                c->holder  = mkval(s->op, RBIR_ARR, (rb_type)s->btype, n);
                return e;
            }
            rbc_val v;
            if((n->flags & RBF_F_DOTTED) && dotted(c, n, &v)) return v;
            if(find_const(c, n->name)) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
            if(assign && is_own_result(c, n->name)) return c->holder = result_slot(c, n);
            rbc_sym *s       = rbc_var_sym(c, n, n->name, n->type, true);
            return c->holder = sym_value(s, n);
        }
        case RBF_N_MEMBER:
        {
            rbc_val  base   = rbc_lvalue(c, n->kids[0], assign);
            rbc_val  holder = c->holder;
            uint32_t parts[64];
            uint32_t np = split_dots(c, n->name, parts, 64);
            for(uint32_t i = 0; i < np; i++)
                if(parts[i] == RBF_NO_NAME) rbc_fail(c, RBC_MSG_ELEMENT_NOT_DEFINED, n);
            rbc_val v = members(c, base, parts, np, n->type, n);
            c->holder = holder;
            return v;
        }
        case RBF_N_FN:
            if(assign && is_own_result(c, n->name)) return c->holder = result_slot(c, n);
            rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
        default:
            rbc_fail(c, RBC_MSG_VARIABLE_REQUIRED, n);
    }
}

/* ---- Calls ------------------------------------------------------------------------------------------------------ */

/** Is a node a reference that can be passed: a variable, an element, a record's element, without parentheses? */
static bool is_reference(rbc_ctx *c, const rbf_node *n)
{
    if(n->kind == RBF_N_MEMBER) return true;
    if(n->kind != RBF_N_VAR) return false;
    if(n->flags & RBF_F_PARENS) return n->nkids > 0 && !rbc_find_sig(c, n->name, RBIR_PROC_FUNCTION);
    if(find_const(c, n->name)) return false;
    return !rbc_find_sig(c, n->name, RBIR_PROC_FUNCTION);
}

/** An argument for a parameter: a reference, or an expression copied into a temporary of the parameter's type. */
static rbc_arg argument(rbc_ctx *c, const rbc_param *pm, const rbf_node *a, bool byval, const rbf_node *at)
{
    rbc_arg r = {0, 0, 1};
    if(pm->array)
    {
        if(a->kind != RBF_N_VAR || !(a->flags & RBF_F_PARENS) || a->nkids != 0) rbc_fail(c, RBC_MSG_PARAMETER_TYPE, a);
        rbc_sym *s = rbc_array_sym(c, a, a->name, a->type, 0, false);
        if(!s) rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, a);
        if(s->btype != pm->btype || (pm->btype == RB_USER && s->utype != pm->utype))
            rbc_fail(c, RBC_MSG_PARAMETER_TYPE, a);
        r.op = s->op;
        r.t  = RBIR_ARR;
        return r;
    }
    if(!byval && is_reference(c, a))
    {
        rbc_val v = rbc_lvalue(c, a, false);
        if(v.bt == pm->btype && (pm->btype != RB_USER || v.utype == pm->utype))
        {
            r.op = v.op;
            r.t  = v.st;
            return r;
        }
        if(v.bt == RB_USER || pm->btype == RB_USER ||
           (rbc_is_numeric((rb_type)v.bt) && rbc_is_numeric((rb_type)pm->btype)))
            rbc_fail(c, RBC_MSG_PARAMETER_TYPE, a);
        if(v.bt == RB_FIXED_STRING && pm->btype == RB_STRING)
        {
            r.op = rbc_as(c, v, RBIR_STR, 0);
            r.t  = RBIR_STR;
            return r;
        }
        rbc_fail(c, RBC_MSG_TYPE_MISMATCH, at);
    }
    rbc_val v = rbc_expr(c, a);
    if(pm->btype == RB_USER || v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, at);
    if(is_string((rb_type)pm->btype) != is_string((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, at);
    rbir_type st = rbc_storage_type((rb_type)pm->btype);
    int32_t   t  = rbc_temp(c, st);
    rbc_store(c, mkval(t, st, (rb_type)pm->btype, a), v, at);
    r.op = t;
    r.t  = st;
    return r;
}

/** Emits a call of @p sig with the arguments n's kids from @p first; its result goes to @p dst of type @p dt. */
static void call(rbc_ctx *c, rbc_sig *sig, const rbf_node *n, uint32_t first, int32_t dst, rbir_type dt,
                 const rbf_node *at)
{
    uint32_t nargs = n->nkids > first ? n->nkids - first : 0;
    if(nargs != sig->nparams) rbc_fail(c, RBC_MSG_ARGUMENT_COUNT, at);
    rbc_arg  local[16];
    rbc_arg *args = nargs <= 16 ? local : malloc(nargs * sizeof *args);
    if(!args) rbc_oom(c);
    for(uint32_t i = 0; i < nargs; i++)
    {
        const rbf_node *a     = n->kids[first + i];
        bool            byval = sig->kind == RBIR_PROC_DEFFN || a->kind == RBF_N_PAREN;
        if(a->kind == RBF_N_PAREN && !sig->params[i].array) a = a->kids[0], byval = true;
        args[i] = argument(c, &sig->params[i], a, byval, at);
    }
    rbc_emit(c, RBIR_CALL, dt, RBIR_VOID, 0, (int32_t)sig->ir, (int32_t)nargs, dst);
    for(uint32_t i = 0; i < nargs; i++) rbc_emit(c, RBIR_ARG, (rbir_type)args[i].t, RBIR_VOID, 1, args[i].op, 0, 0);
    if(args != local) free(args);
}

void rbc_call_args(rbc_ctx *c, rbc_sig *sig, const rbf_node *n, uint32_t first, const rbf_node *at)
{ call(c, sig, n, first, RBIR_NO_OP, RBIR_VOID, at); }

/** The width of a FIX or the size of a REC that an ARG names, in its c. */
static uint32_t ref_size(rbc_ctx *c, rbc_val v)
{
    if(v.st == RBIR_FIX) return v.width;
    if(v.st == RBIR_REC) return rbc_utype_size(c, v.utype);
    return 0;
}

void rbc_call_absolute(rbc_ctx *c, const rbf_node *n)
{
    if(n->nkids == 0) rbc_fail(c, RBC_MSG_ARGUMENT_COUNT, n);
    uint32_t nargs = n->nkids - 1;
    rbc_val  local[16];
    rbc_val *refs = nargs <= 8 ? local : malloc(2 * nargs * sizeof *refs);
    if(!refs) rbc_oom(c);
    for(uint32_t i = 0; i < nargs; i++)
    {
        const rbf_node *a = n->kids[i];
        if(is_reference(c, a))
        {
            refs[2 * i + 1] = rbc_lvalue(c, a, false);
            refs[2 * i]     = c->holder;
            continue;
        }
        // An expression, or a variable in parentheses: a temporary of its own type, as QBasic passes it
        if(a->kind == RBF_N_PAREN) a = a->kids[0];
        rbc_val v = rbc_expr(c, a);
        if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, a);
        rb_type   bt = v.bt == RB_FIXED_STRING ? RB_STRING : (rb_type)v.bt;
        rbir_type st = rbc_storage_type(bt);
        int32_t   t  = rbc_temp(c, st);
        rbc_store(c, mkval(t, st, bt, a), v, a);
        refs[2 * i] = refs[2 * i + 1] = mkval(t, st, bt, a);
    }
    rbc_val off = rbc_expr(c, n->kids[nargs]);
    if(!rbc_is_numeric((rb_type)off.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[nargs]);
    int32_t offset = rbc_as(c, off, RBIR_I32, 0);
    rbc_emit(c, RBIR_RT, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, RBIR_RT_CALL_ABSOLUTE, (int32_t)(1 + 2 * nargs));
    rbc_emit(c, RBIR_ARG, RBIR_I32, RBIR_VOID, 0, offset, 0, 0);
    for(uint32_t i = 0; i < 2 * nargs; i++)
        rbc_emit(c, RBIR_ARG, (rbir_type)refs[i].st, RBIR_VOID, 1, refs[i].op, 0, (int32_t)ref_size(c, refs[i]));
    if(refs != local) free(refs);
}

static rbc_val call_function(rbc_ctx *c, rbc_sig *sig, const rbf_node *n)
{
    rbir_type dt  = rbc_value_type((rb_type)sig->btype);
    int32_t   dst = rbc_temp(c, dt);
    call(c, sig, n, 0, dst, dt, n);
    return mkval(dst, dt, (rb_type)sig->btype, n);
}

/* ---- Built-in functions ----------------------------------------------------------------------------------------- */

static rbc_arg arg_of(int32_t op, rbir_type t)
{
    rbc_arg a = {op, (uint8_t)t, 0};
    return a;
}

/** An argument converted to INTEGER, as QBasic converts counts and codes (Overflow beyond 32767). */
static rbc_arg int_arg(rbc_ctx *c, const rbf_node *n)
{
    rbc_val v = rbc_expr(c, n);
    if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    return arg_of(rbc_as(c, v, RBIR_I16, 0), RBIR_I16);
}

static rbc_arg str_arg(rbc_ctx *c, const rbf_node *n)
{
    rbc_val v = rbc_expr(c, n);
    if(!is_string((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    return arg_of(rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
}

/** A numeric argument in its own value type. */
static rbc_val num_arg(rbc_ctx *c, const rbf_node *n)
{
    rbc_val v = rbc_expr(c, n);
    if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    return load(c, v);
}

static rbc_val rt_value(rbc_ctx *c, rbir_rt fn, rb_type bt, const rbc_arg *args, uint32_t n, const rbf_node *at)
{
    rbir_type st = rbc_value_type(bt);
    return mkval(rt(c, fn, st, args, n), st, bt, at);
}

/** The type a built-in function RBASIC cannot run yet gives, so that the program is checked all the same. */
static rb_type unsupported_type(rbf_keyword kw)
{
    const char *t = rbf_keyword_text(kw);
    if(t[strlen(t) - 1] == '$') return RB_STRING;
    switch(kw)
    {
        case RBF_KW_LOF:
        case RBF_KW_LOC:
        case RBF_KW_SEEK:
        case RBF_KW_SETMEM:
        case RBF_KW_FILEATTR:
        case RBF_KW_ERL:
            return RB_LONG;
        case RBF_KW_PMAP:
            return RB_SINGLE;
        default:
            return RB_INTEGER;
    }
}

static rbc_val unsupported(rbc_ctx *c, const rbf_node *n)
{
    uint32_t idx = rbir_add_number(c->ir, RBIR_I16, n->kw);
    if(idx == UINT32_MAX) rbc_oom(c);
    int32_t k = rbc_temp(c, RBIR_I16);
    rbc_emit(c, RBIR_LDK, RBIR_I16, RBIR_VOID, 0, k, (int32_t)idx, 0);
    rbc_arg a  = arg_of(k, RBIR_I16);
    rb_type bt = unsupported_type((rbf_keyword)n->kw);
    return rt_value(c, RBIR_RT_UNSUPPORTED, bt, &a, 1, n);
}

rbc_sym *rbc_named_array(rbc_ctx *c, const rbf_node *a)
{
    if(a->kind != RBF_N_VAR || (a->flags & RBF_F_PARENS && a->nkids)) rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, a);
    rbc_sym *s = rbc_array_sym(c, a, a->name, a->type, 0, false);
    if(!s) rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, a);
    return s;
}

static rbc_val math(rbc_ctx *c, rbrt_fn fn, const rbf_node *n)
{
    rbc_val   v  = num_arg(c, n->kids[0]);
    rb_type   rt = rbrt_fn_type(fn, (rb_type)v.bt);
    rbir_type st = rbc_value_type(rt);
    int32_t   d  = rbc_temp(c, st);
    rbc_emit(c, RBIR_MATH, (rbir_type)v.st, st, (uint8_t)fn, d, v.op, 0);
    return mkval(d, st, rt, n);
}

static rbc_val builtin(rbc_ctx *c, const rbf_node *n)
{
    rbc_arg a[4];
    switch(n->kw)
    {
        case RBF_KW_ABS:
            return math(c, RBRT_ABS, n);
        case RBF_KW_SGN:
            return math(c, RBRT_SGN, n);
        case RBF_KW_INT:
            return math(c, RBRT_INT, n);
        case RBF_KW_FIX:
            return math(c, RBRT_FIX, n);
        case RBF_KW_SQR:
            return math(c, RBRT_SQR, n);
        case RBF_KW_EXP:
            return math(c, RBRT_EXP, n);
        case RBF_KW_LOG:
            return math(c, RBRT_LOG, n);
        case RBF_KW_SIN:
            return math(c, RBRT_SIN, n);
        case RBF_KW_COS:
            return math(c, RBRT_COS, n);
        case RBF_KW_TAN:
            return math(c, RBRT_TAN, n);
        case RBF_KW_ATN:
            return math(c, RBRT_ATN, n);
        case RBF_KW_CINT:
        case RBF_KW_CLNG:
        case RBF_KW_CSNG:
        case RBF_KW_CDBL:
        {
            rb_type bt = n->kw == RBF_KW_CINT   ? RB_INTEGER
                         : n->kw == RBF_KW_CLNG ? RB_LONG
                         : n->kw == RBF_KW_CSNG ? RB_SINGLE
                                                : RB_DOUBLE;
            rbc_val v  = rbc_expr(c, n->kids[0]);
            if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[0]);
            v            = load(c, v);
            rbir_type st = rbc_value_type(bt);
            int32_t   d  = rbc_temp(c, st);
            rbc_emit(c, RBIR_MOV, st, (rbir_type)v.st, 0, d, v.op, 0);
            return mkval(d, st, bt, n);
        }
        case RBF_KW_LEN:
        {
            const rbf_node *k = n->kids[0];
            if(is_reference(c, k))
            {
                rbc_val v = rbc_lvalue(c, k, false);
                if(v.st != RBIR_STR)
                {
                    uint32_t size = v.st == RBIR_FIX   ? v.width
                                    : v.st == RBIR_REC ? rbc_utype_size(c, v.utype)
                                                       : rbir_type_size((rbir_type)v.st);
                    return kvalue(knum(rbrt_integer((rb_integer)size)), n);
                }
                a[0] = arg_of(v.op, RBIR_STR);
                return rt_value(c, RBIR_RT_LEN, RB_INTEGER, a, 1, n);
            }
            a[0] = str_arg(c, k);
            return rt_value(c, RBIR_RT_LEN, RB_INTEGER, a, 1, n);
        }
        case RBF_KW_LEFT_S:
        case RBF_KW_RIGHT_S:
            a[0] = str_arg(c, n->kids[0]);
            a[1] = int_arg(c, n->kids[1]);
            return rt_value(c, n->kw == RBF_KW_LEFT_S ? RBIR_RT_LEFT : RBIR_RT_RIGHT, RB_STRING, a, 2, n);
        case RBF_KW_MID_S:
            a[0] = str_arg(c, n->kids[0]);
            a[1] = int_arg(c, n->kids[1]);
            if(n->nkids > 2 && n->kids[2])
                a[2] = arg_of(rbc_as(c, num_arg(c, n->kids[2]), RBIR_I32, 0), RBIR_I32);
            else
            {
                rbc_kval k = knum(rbrt_long(RBRT_NO_LENGTH));
                a[2]       = arg_of(rbc_kval_operand(c, k, RBIR_I32), RBIR_I32);
            }
            return rt_value(c, RBIR_RT_MID, RB_STRING, a, 3, n);
        case RBF_KW_INSTR:
            if(n->nkids == 3)
            {
                a[0] = int_arg(c, n->kids[0]);
                a[1] = str_arg(c, n->kids[1]);
                a[2] = str_arg(c, n->kids[2]);
            }
            else
            {
                a[0] = arg_of(rbc_kval_operand(c, knum(rbrt_integer(1)), RBIR_I16), RBIR_I16);
                a[1] = str_arg(c, n->kids[0]);
                a[2] = str_arg(c, n->kids[1]);
            }
            return rt_value(c, RBIR_RT_INSTR, RB_INTEGER, a, 3, n);
        case RBF_KW_LCASE_S:
        case RBF_KW_UCASE_S:
        case RBF_KW_LTRIM_S:
        case RBF_KW_RTRIM_S:
        {
            rbir_rt fn = n->kw == RBF_KW_LCASE_S   ? RBIR_RT_LCASE
                         : n->kw == RBF_KW_UCASE_S ? RBIR_RT_UCASE
                         : n->kw == RBF_KW_LTRIM_S ? RBIR_RT_LTRIM
                                                   : RBIR_RT_RTRIM;
            a[0]       = str_arg(c, n->kids[0]);
            return rt_value(c, fn, RB_STRING, a, 1, n);
        }
        case RBF_KW_SPACE_S:
            a[0] = int_arg(c, n->kids[0]);
            return rt_value(c, RBIR_RT_SPACE, RB_STRING, a, 1, n);
        case RBF_KW_CHR_S:
            a[0] = int_arg(c, n->kids[0]);
            return rt_value(c, RBIR_RT_CHR, RB_STRING, a, 1, n);
        case RBF_KW_STRING_S:
        {
            a[0]      = int_arg(c, n->kids[0]);
            rbc_val v = rbc_expr(c, n->kids[1]);
            if(is_string((rb_type)v.bt))
            {
                a[1] = arg_of(rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
                return rt_value(c, RBIR_RT_STRING_CHAR, RB_STRING, a, 2, n);
            }
            if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[1]);
            a[1] = arg_of(rbc_as(c, v, RBIR_I16, 0), RBIR_I16);
            return rt_value(c, RBIR_RT_STRING_CODE, RB_STRING, a, 2, n);
        }
        case RBF_KW_ASC:
        case RBF_KW_CVI:
        case RBF_KW_CVL:
        case RBF_KW_CVS:
        case RBF_KW_CVD:
        case RBF_KW_CVSMBF:
        case RBF_KW_CVDMBF:
        case RBF_KW_VAL:
        {
            rbir_rt fn;
            rb_type bt;
            switch(n->kw)
            {
                case RBF_KW_ASC:
                    fn = RBIR_RT_ASC, bt = RB_INTEGER;
                    break;
                case RBF_KW_CVI:
                    fn = RBIR_RT_CVI, bt = RB_INTEGER;
                    break;
                case RBF_KW_CVL:
                    fn = RBIR_RT_CVL, bt = RB_LONG;
                    break;
                case RBF_KW_CVS:
                    fn = RBIR_RT_CVS, bt = RB_SINGLE;
                    break;
                case RBF_KW_CVD:
                    fn = RBIR_RT_CVD, bt = RB_DOUBLE;
                    break;
                case RBF_KW_CVSMBF:
                    fn = RBIR_RT_CVSMBF, bt = RB_SINGLE;
                    break;
                case RBF_KW_CVDMBF:
                    fn = RBIR_RT_CVDMBF, bt = RB_DOUBLE;
                    break;
                default:
                    fn = RBIR_RT_VAL, bt = RB_DOUBLE;
                    break;
            }
            a[0] = str_arg(c, n->kids[0]);
            return rt_value(c, fn, bt, a, 1, n);
        }
        case RBF_KW_STR_S:
        case RBF_KW_HEX_S:
        case RBF_KW_OCT_S:
        case RBF_KW_MKS_S:
        case RBF_KW_MKSMBF_S:
        {
            rbc_val v  = num_arg(c, n->kids[0]);
            a[0]       = arg_of(v.op, (rbir_type)v.st);
            rbir_rt fn = n->kw == RBF_KW_STR_S   ? RBIR_RT_STR
                         : n->kw == RBF_KW_HEX_S ? RBIR_RT_HEX
                         : n->kw == RBF_KW_OCT_S ? RBIR_RT_OCT
                         : n->kw == RBF_KW_MKS_S ? RBIR_RT_MKS
                                                 : RBIR_RT_MKSMBF;
            if(fn == RBIR_RT_MKS || fn == RBIR_RT_MKSMBF) a[0] = arg_of(rbc_as(c, v, RBIR_SNG, 0), RBIR_SNG);
            return rt_value(c, fn, RB_STRING, a, 1, n);
        }
        case RBF_KW_MKI_S:
            a[0] = int_arg(c, n->kids[0]);
            return rt_value(c, RBIR_RT_MKI, RB_STRING, a, 1, n);
        case RBF_KW_MKL_S:
        case RBF_KW_MKD_S:
        case RBF_KW_MKDMBF_S:
        {
            rbc_val   v  = num_arg(c, n->kids[0]);
            rbir_type st = n->kw == RBF_KW_MKL_S ? RBIR_I32 : RBIR_DBL;
            a[0]         = arg_of(rbc_as(c, v, st, 0), st);
            rbir_rt fn   = n->kw == RBF_KW_MKL_S ? RBIR_RT_MKL : n->kw == RBF_KW_MKD_S ? RBIR_RT_MKD : RBIR_RT_MKDMBF;
            return rt_value(c, fn, RB_STRING, a, 1, n);
        }
        case RBF_KW_RND:
            if(n->nkids == 0) return rt_value(c, RBIR_RT_RND, RB_SINGLE, a, 0, n);
            {
                rbc_val v = num_arg(c, n->kids[0]);
                a[0]      = arg_of(rbc_as(c, v, RBIR_SNG, 0), RBIR_SNG);
                return rt_value(c, RBIR_RT_RND_ARG, RB_SINGLE, a, 1, n);
            }
        case RBF_KW_TIMER:
            return rt_value(c, RBIR_RT_TIMER, RB_SINGLE, a, 0, n);
        case RBF_KW_INKEY_S:
            return rt_value(c, RBIR_RT_INKEY, RB_STRING, a, 0, n);
        case RBF_KW_POS:
            a[0] = int_arg(c, n->kids[0]);
            return rt_value(c, RBIR_RT_POS, RB_INTEGER, a, 1, n);
        case RBF_KW_FRE:
        {
            rbc_val v = rbc_expr(c, n->kids[0]);
            if(is_string((rb_type)v.bt))
            {
                a[0] = arg_of(rbc_as(c, v, RBIR_STR, 0), RBIR_STR);
                return rt_value(c, RBIR_RT_FRE_STR, RB_LONG, a, 1, n);
            }
            v    = load(c, v);
            a[0] = arg_of(v.op, (rbir_type)v.st);
            return rt_value(c, RBIR_RT_FRE, RB_LONG, a, 1, n);
        }
        case RBF_KW_LBOUND:
        case RBF_KW_UBOUND:
        {
            rbc_sym *s = rbc_named_array(c, n->kids[0]);
            int32_t  dim;
            if(n->nkids > 1 && n->kids[1])
                dim = int_arg(c, n->kids[1]).op;
            else
                dim = rbc_kval_operand(c, knum(rbrt_integer(1)), RBIR_I16);
            int32_t d = rbc_temp(c, RBIR_I16);
            rbc_emit(c, RBIR_BOUND, RBIR_I16, RBIR_VOID, n->kw == RBF_KW_UBOUND, d, s->op, dim);
            return mkval(d, RBIR_I16, RB_INTEGER, n);
        }
        case RBF_KW_TAB:
        case RBF_KW_SPC:
            rbc_fail(c, RBC_MSG_ILLEGAL_FUNCTION_CALL, n);
        default:
        {
            rbc_val v;
            if(rbc_part_function(c, n, &v)) return v;
            // The hardware's functions (PEEK, INP, STICK, ...): checked, not run yet
            for(uint32_t i = 0; i < n->nkids; i++)
                if(n->kids[i]) rbc_expr(c, n->kids[i]);
            return unsupported(c, n);
        }
    }
}

/* ---- Expressions ------------------------------------------------------------------------------------------------ */

static rbc_val binary(rbc_ctx *c, const rbf_node *n)
{
    rbc_val a  = rbc_expr(c, n->kids[0]);
    rbc_val b  = rbc_expr(c, n->kids[1]);
    rbrt_op op = binop(n->op);
    if(a.bt == RB_USER || b.bt == RB_USER)
        rbc_fail(c, RBC_MSG_TYPE_MISMATCH, a.bt == RB_USER ? n->kids[0] : n->kids[1]);
    if(is_string((rb_type)a.bt) != is_string((rb_type)b.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[1]);
    if(is_string((rb_type)a.bt))
    {
        if(op != RBRT_ADD && op < RBRT_EQ) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[1]);
        int32_t x = rbc_as(c, a, RBIR_STR, 0);
        int32_t y = rbc_as(c, b, RBIR_STR, 0);
        if(op == RBRT_ADD)
        {
            int32_t d = rbc_temp(c, RBIR_STR);
            rbc_emit(c, RBIR_BIN, RBIR_STR, RBIR_STR, RBRT_ADD, d, x, y);
            return mkval(d, RBIR_STR, RB_STRING, n);
        }
        int32_t d = rbc_temp(c, RBIR_I16);
        rbc_emit(c, RBIR_BIN, RBIR_STR, RBIR_I16, (uint8_t)op, d, x, y);
        return mkval(d, RBIR_I16, RB_INTEGER, n);
    }
    rb_type   ot = rbrt_operand_type(op, (rb_type)a.bt, (rb_type)b.bt);
    rb_type   rt = rbrt_result_type(op, (rb_type)a.bt, (rb_type)b.bt);
    rbir_type os = rbc_value_type(ot), rs = rbc_value_type(rt);
    int32_t   x = rbc_as(c, a, os, 0);
    int32_t   y = rbc_as(c, b, os, 0);
    int32_t   d = rbc_temp(c, rs);
    rbc_emit(c, RBIR_BIN, os, rs, (uint8_t)op, d, x, y);
    return mkval(d, rs, rt, n);
}

rbc_val rbc_expr(rbc_ctx *c, const rbf_node *n)
{
    switch(n->kind)
    {
        case RBF_N_NUM:
            return kvalue(num_node(n), n);
        case RBF_N_STR:
            return kvalue(rbc_const_expr(c, n), n);
        case RBF_N_PAREN:
        case RBF_N_PLUS:
            return rbc_expr(c, n->kids[0]);
        case RBF_N_NEG:
        {
            rbc_val v = rbc_expr(c, n->kids[0]);
            if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[0]);
            if(v.isconst)
            {
                rbrt_num r;
                if(rbrt_negate(v.k.num, &r) == RB_OK) return kvalue(knum(r), n);
            }
            v         = load(c, v);
            int32_t d = rbc_temp(c, (rbir_type)v.st);
            rbc_emit(c, RBIR_NEG, (rbir_type)v.st, (rbir_type)v.st, 0, d, v.op, 0);
            return mkval(d, (rbir_type)v.st, (rb_type)v.bt, n);
        }
        case RBF_N_NOT:
        {
            rbc_val v = rbc_expr(c, n->kids[0]);
            if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n->kids[0]);
            v            = load(c, v);
            rb_type   rt = v.bt == RB_INTEGER ? RB_INTEGER : RB_LONG;
            rbir_type rs = rbc_value_type(rt);
            int32_t   d  = rbc_temp(c, rs);
            rbc_emit(c, RBIR_NOT, (rbir_type)v.st, rs, 0, d, v.op, 0);
            return mkval(d, rs, rt, n);
        }
        case RBF_N_BINARY:
            return binary(c, n);
        case RBF_N_BUILTIN:
            return builtin(c, n);
        case RBF_N_FN:
        {
            rbc_sig *sig = rbc_find_sig(c, n->name, RBIR_PROC_DEFFN);
            if(!sig || (n->type != RB_TYPE_NONE && n->type != sig->btype)) rbc_fail(c, RBC_MSG_FUNCTION_NOT_DEFINED, n);
            return call_function(c, sig, n);
        }
        case RBF_N_MEMBER:
            return rbc_lvalue(c, n, false);
        case RBF_N_VAR:
        {
            if(n->flags & RBF_F_PARENS)
            {
                rbc_sig *f = rbc_find_sig(c, n->name, RBIR_PROC_FUNCTION);
                if(f) return call_function(c, f, n);
                if(n->nkids == 0) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
                return rbc_lvalue(c, n, false);
            }
            rbc_val v;
            if((n->flags & RBF_F_DOTTED) && dotted(c, n, &v)) return v;
            rbc_sym *k = find_const(c, n->name);
            if(k)
            {
                if(n->type != RB_TYPE_NONE && n->type != (k->k.type == RB_STRING ? RB_STRING : k->btype))
                    rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, n);
                return kvalue(k->k, n);
            }
            rbc_sig *f = rbc_find_sig(c, n->name, RBIR_PROC_FUNCTION);
            if(f) return call_function(c, f, n);
            rbc_sym *s = rbc_var_sym(c, n, n->name, n->type, true);
            return sym_value(s, n);
        }
        default:
            rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    }
}

/* ---- Stores ----------------------------------------------------------------------------------------------------- */

void rbc_store(rbc_ctx *c, rbc_val dst, rbc_val v, const rbf_node *at)
{
    if(dst.bt == RB_USER || v.bt == RB_USER)
    {
        if(dst.bt != v.bt || dst.utype != v.utype) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, at);
        rbc_emit(c, RBIR_MOV, RBIR_REC, RBIR_REC, 0, dst.op, v.op, (int32_t)rbc_utype_size(c, dst.utype));
        return;
    }
    if(is_string((rb_type)dst.bt) != is_string((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, at);
    rbir_type st    = (rbir_type)dst.st;
    // A string made by the expression is given to the variable; a constant's or a variable's is copied
    uint8_t   steal = st == RBIR_STR && v.st == RBIR_STR && !v.lvalue && !v.isconst;
    if(v.isconst)
    {
        rbir_type vt = st == RBIR_F32 ? RBIR_SNG : st;
        if(st == RBIR_FIX) vt = RBIR_STR;
        v = mkval(rbc_as(c, v, vt, 0), vt, (rb_type)(vt == RBIR_STR ? RB_STRING : dst.bt), at);
        if(vt == st && st != RBIR_STR)
        {
            // The constant's temporary becomes the store: LDK straight into the destination
            rbir_insn *last = &c->cur->ir->code[c->cur->ir->ncode - 1];
            if(last->op == RBIR_LDK && last->a == v.op)
            {
                last->a = dst.op;
                return;
            }
        }
    }
    int32_t w = st == RBIR_FIX || v.st == RBIR_FIX ? (int32_t)(dst.width | (v.width << 16)) : 0;
    rbc_emit(c, RBIR_MOV, st, (rbir_type)v.st, steal, dst.op, v.op, w);
}
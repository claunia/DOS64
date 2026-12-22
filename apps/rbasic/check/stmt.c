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
 * @file stmt.c
 * @brief The checker's statements: blocks matched, declarations made, labels resolved, and their IR (D323).
 *
 * Each procedure's lines are lowered in order, a statement mark before each statement. Blocks are a stack: IF,
 * SELECT CASE, FOR, DO and WHILE open one, and the statements that close them patch their jumps. A FOR keeps its
 * limit and its step in hidden slots of its variable's type, as QBasic does, so a SINGLE loop rounds them to SINGLE
 * and adds the step to the variable rounded at each store, which gives QBasic's counts for steps such as .1. Arrays
 * dimensioned with constants in the main module or a STATIC procedure are $STATIC unless $DYNAMIC is in force: they
 * are allocated with their slot, and their DIM does nothing when it runs. Arrays with other bounds, those of REDIM,
 * and those of a procedure that is not STATIC, are dynamic, dimensioned when their DIM runs.
 */

#include "check/internal.h"

#include "runtime/string.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static void lower_stmt(rbc_ctx *c, const rbf_node *s);

static const rbf_line *cur_line(rbc_ctx *c) { return c->prog->procs[c->cur->src]->lines[c->line]; }

/* ---- Marks and blocks ------------------------------------------------------------------------------------------- */

/** A statement mark: the statement's entry in the table, and STMT. Starts the statement's temporaries afresh. */
static uint32_t mark(rbc_ctx *c, const rbf_node *s)
{
    const rbf_line *ln = cur_line(c);
    rbir_stmt       st;
    memset(&st, 0, sizeof st);
    st.proc    = c->cur->src;
    st.line    = c->line;
    st.col     = s->tok < ln->ntokens ? ln->tokens[s->tok].lcol : 0;
    st.erl     = c->cur->parent ? c->cur->parent->erl : c->cur->erl;
    st.irproc  = c->cur->irindex;
    st.insn    = rbc_here(c);
    uint32_t i = rbir_add_stmt(c->ir, &st);
    if(i == UINT32_MAX) rbc_oom(c);
    rbc_reset_temps(c);
    rbc_emit(c, RBIR_STMT, RBIR_VOID, RBIR_VOID, 0, (int32_t)i, 0, 0);
    return i;
}

/** Where RESUME NEXT goes on after a statement: the instruction lowered next, unless the statement says otherwise. */
static void set_next(rbc_ctx *c, uint32_t stmt)
{
    if(stmt != UINT32_MAX) c->ir->stmts[stmt].next = rbc_here(c);
}

static rbc_block *push(rbc_ctx *c, uint8_t kind, const rbf_node *s)
{
    rbc_proc *p = c->cur;
    if(p->nblocks == p->cblocks)
    {
        uint32_t   cap = p->cblocks ? p->cblocks * 2 : 8;
        rbc_block *n   = realloc(p->blocks, cap * sizeof *n);
        if(!n) rbc_oom(c);
        p->blocks  = n;
        p->cblocks = cap;
    }
    rbc_block *b = &p->blocks[p->nblocks++];
    memset(b, 0, sizeof *b);
    b->kind = kind;
    b->line = c->line;
    b->node = s;
    return b;
}

static rbc_block *top(rbc_ctx *c) { return c->cur->nblocks ? &c->cur->blocks[c->cur->nblocks - 1] : NULL; }

static void pop(rbc_ctx *c)
{
    rbc_block *b = &c->cur->blocks[--c->cur->nblocks];
    free(b->exits.v);
    free(b->ends.v);
    free(b->next.v);
}

static uint32_t jump(rbc_ctx *c) { return rbc_emit(c, RBIR_JMP, RBIR_VOID, RBIR_VOID, 0, -1, 0, 0); }

/** A condition: jumps when it is zero (JZ) or not (JNZ); returns the jump to patch. */
static uint32_t cond_jump(rbc_ctx *c, const rbf_node *e, rbir_opcode op)
{
    rbc_val v = rbc_expr(c, e);
    if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, e);
    rbir_type t   = v.isconst ? rbc_value_type(v.k.type) : (v.st == RBIR_F32 ? RBIR_SNG : (rbir_type)v.st);
    int32_t   op_ = rbc_as(c, v, t, 0);
    return rbc_emit(c, op, t, RBIR_VOID, 0, op_, -1, 0);
}

/* ---- Labels ----------------------------------------------------------------------------------------------------- */

static void define_label(rbc_ctx *c, const rbf_line *ln)
{
    rbc_proc *p = c->cur;
    for(uint32_t i = 0; i < p->nlabels; i++)
        if(p->labels[i].kind == ln->label_kind && p->labels[i].value == ln->label)
            rbc_fail_tok(c, RBC_MSG_DUPLICATE_LABEL, 0);
    if(p->nlabels == p->clabels)
    {
        uint32_t      cap = p->clabels ? p->clabels * 2 : 16;
        rbc_labeldef *n   = realloc(p->labels, cap * sizeof *n);
        if(!n) rbc_oom(c);
        p->labels  = n;
        p->clabels = cap;
    }
    rbc_labeldef *d = &p->labels[p->nlabels++];
    d->kind         = ln->label_kind;
    d->value        = ln->label;
    d->insn         = rbc_here(c);
    d->line         = c->line;
    if(ln->label_kind == RBF_LABEL_NUMBER) p->erl = (int32_t)ln->label;
}

static void label_ref(rbc_ctx *c, const rbf_node *label, uint32_t insn, uint8_t field, const rbf_node *at)
{
    rbc_proc *p = c->cur;
    if(p->nrefs == p->crefs)
    {
        uint32_t      cap = p->crefs ? p->crefs * 2 : 16;
        rbc_labelref *n   = realloc(p->refs, cap * sizeof *n);
        if(!n) rbc_oom(c);
        p->refs  = n;
        p->crefs = cap;
    }
    rbc_labelref *r = &p->refs[p->nrefs++];
    memset(r, 0, sizeof *r);
    r->label = label;
    r->insn  = insn;
    r->field = field;
    r->line  = c->line;
    r->at    = at;
}

static bool label_is(const rbf_node *label, uint8_t kind, uint32_t value)
{
    if(label->flags & RBF_F_NUMBER) return kind == RBF_LABEL_NUMBER && value == (uint32_t)label->num.i;
    return kind == RBF_LABEL_NAME && value == label->name;
}

/** The DATA item RESTORE goes to: the first at or after a line of the main module with the label. */
static int32_t restore_target(rbc_ctx *c, const rbf_node *label)
{
    const rbf_proc *main = c->prog->procs[0];
    for(uint32_t l = 0; l < main->nlines; l++)
        if(main->lines[l]->label_kind != RBF_LABEL_NONE &&
           label_is(label, main->lines[l]->label_kind, main->lines[l]->label))
            return (int32_t)c->datamap[0][l];
    rbc_fail(c, RBC_MSG_LABEL_NOT_DEFINED, label);
}

/* ---- Declarations ----------------------------------------------------------------------------------------------- */

/** A declaration's type: its AS clause, its suffix, or its first letter's DEFtype. */
static rb_type decl_type(rbc_ctx *c, const rbf_node *d, uint32_t *width, uint32_t *utype, bool *as)
{
    *width = 0;
    *utype = UINT32_MAX;
    *as    = d->kids[0] != NULL;
    if(!*as) return d->type != RB_TYPE_NONE ? (rb_type)d->type : rbc_default_type(c, d->name);
    const rbf_node *t = d->kids[0];
    if(d->type != RB_TYPE_NONE && !(d->type == RB_STRING && (t->type == RB_STRING || t->type == RB_FIXED_STRING)) &&
       d->type != t->type)
        rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
    if(t->type == RB_USER)
    {
        *utype = rbc_utype_find(c, t->name);
        if(*utype == UINT32_MAX) rbc_fail(c, RBC_MSG_TYPE_NOT_DEFINED, t);
    }
    if(t->type == RB_FIXED_STRING)
    {
        rbc_kval k = rbc_const_expr(c, t->kids[0]);
        double   w = k.type == RB_STRING ? -1 : rbrt_value(k.num);
        if(w < 1 || w > RB_STRING_MAX) rbc_fail(c, RBC_MSG_ILLEGAL_FUNCTION_CALL, t->kids[0]);
        *width = (uint32_t)w;
    }
    return (rb_type)t->type;
}

/** Is an expression a constant, as DIM's bounds must be for a $STATIC array? */
static bool is_const(rbc_ctx *c, const rbf_node *n)
{
    switch(n->kind)
    {
        case RBF_N_NUM:
        case RBF_N_STR:
            return true;
        case RBF_N_PAREN:
        case RBF_N_PLUS:
        case RBF_N_NEG:
        case RBF_N_NOT:
            return is_const(c, n->kids[0]);
        case RBF_N_BINARY:
            return is_const(c, n->kids[0]) && is_const(c, n->kids[1]);
        case RBF_N_VAR:
            if(n->flags & (RBF_F_PARENS | RBF_F_DOTTED)) return false;
            for(rbc_proc *p = c->cur; p; p = p->parent)
                if(rbc_find(&p->loc, n->name, RBC_CONST)) return true;
            return rbc_find(&c->glob, n->name, RBC_CONST) != NULL;
        default:
            return false;
    }
}

/** The INTEGER value of a constant bound: Overflow beyond INTEGER, as QBasic says for DIM a(40000). */
static int32_t const_bound(rbc_ctx *c, const rbf_node *n)
{
    rbc_kval k = rbc_const_expr(c, n);
    if(k.type == RB_STRING) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, n);
    rbrt_num out;
    if(rbrt_convert(k.num, RB_INTEGER, &out) != 0) rbc_fail(c, RBC_MSG_OVERFLOW, n);
    return out.i;
}

/** Emits DIM (or REDIM) of a dynamic array from a declaration's bounds. */
static void emit_dim(rbc_ctx *c, const rbc_sym *s, const rbf_node *d, bool redim)
{
    uint32_t nd    = d->nkids - 1;
    int32_t  first = rbc_temp_block(c, 2 * nd);
    for(uint32_t i = 0; i < nd; i++)
    {
        const rbf_node *b = d->kids[1 + i];
        for(int k = 0; k < 2; k++)
        {
            int32_t dst = first + (int32_t)(2 * i + k);
            if(k == 0 && !b->kids[0])
            {
                uint32_t idx = rbir_add_number(c->ir, RBIR_I16, c->option_base);
                if(idx == UINT32_MAX) rbc_oom(c);
                rbc_emit(c, RBIR_LDK, RBIR_I16, RBIR_VOID, 0, dst, (int32_t)idx, 0);
                continue;
            }
            const rbf_node *e = b->kids[k];
            rbc_val         v = rbc_expr(c, e);
            if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, e);
            int32_t   src = rbc_as(c, v, v.isconst ? RBIR_I16 : (v.st == RBIR_F32 ? RBIR_SNG : (rbir_type)v.st), 0);
            rbir_type st  = v.isconst ? RBIR_I16 : (v.st == RBIR_F32 ? RBIR_SNG : (rbir_type)v.st);
            rbc_emit(c, RBIR_MOV, RBIR_I16, st, 0, dst, src, 0);
        }
    }
    rbc_emit(c, RBIR_DIM, RBIR_VOID, redim ? RBIR_I16 : RBIR_VOID, (uint8_t)nd, s->op, 0, first);
}

/** Is a variable of this name in the current procedure's own scope (any type when @p any)? */
static rbc_sym *own_var(rbc_ctx *c, uint32_t name, rb_type bt, bool any)
{
    bool       global;
    rbc_scope *sc = rbc_new_scope(c, &global);
    for(uint32_t i = 0; i < sc->n; i++)
        if(sc->v[i].name == name && (sc->v[i].kind == RBC_VAR || sc->v[i].kind == RBC_CONST) &&
           (any || sc->v[i].as || sc->v[i].kind == RBC_CONST || sc->v[i].btype == bt))
            return &sc->v[i];
    return NULL;
}

static rbc_sym *declare_scalar(rbc_ctx *c, const rbf_node *d, bool shared, bool global_slot)
{
    uint32_t width, utype;
    bool     as;
    rb_type  bt = decl_type(c, d, &width, &utype, &as);
    if(own_var(c, d->name, bt, as)) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
    rbc_check_proc_name(c, d->name, d);
    bool       global;
    rbc_scope *sc = rbc_new_scope(c, &global);
    rbc_sym    ns;
    memset(&ns, 0, sizeof ns);
    ns.name   = d->name;
    ns.kind   = RBC_VAR;
    ns.btype  = (uint8_t)bt;
    ns.as     = as;
    ns.shared = shared;
    ns.width  = width;
    ns.utype  = utype;
    ns.op     = rbc_new_var_slot(c, bt, width, utype, d->name, global || global_slot);
    return rbc_add(c, sc, &ns);
}

/** DIM and REDIM of an array. */
static void dim_array(rbc_ctx *c, const rbf_node *d, bool redim, bool shared)
{
    uint32_t width, utype;
    bool     as;
    rb_type  bt = decl_type(c, d, &width, &utype, &as);
    uint32_t nd = d->nkids - 1;
    rbc_sym *s  = rbc_array_sym(c, d, d->name, as ? RB_TYPE_NONE : d->type, 0, false);
    if(s && !as && d->type == RB_TYPE_NONE && s->btype != bt) s = NULL;
    if(s && as && (s->btype != bt || s->utype != utype)) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
    if(nd == 0) rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, d);
    if(s)
    {
        if(!s->dynamic) rbc_fail(c, RBC_MSG_ARRAY_ALREADY_DIMENSIONED, d);
        if(s->ndims && s->ndims != nd) rbc_fail(c, RBC_MSG_WRONG_DIMENSIONS, d);
        s->ndims  = (uint8_t)nd;
        s->dimmed = 1;
        emit_dim(c, s, d, redim);
        return;
    }
    bool static_ok = !redim && !c->cur->dynamic &&
                     (c->cur->kind == RBIR_PROC_MAIN || c->cur->kind == RBIR_PROC_DEFFN || c->cur->is_static);
    for(uint32_t i = 0; i < nd && static_ok; i++)
    {
        const rbf_node *b = d->kids[1 + i];
        if((b->kids[0] && !is_const(c, b->kids[0])) || !is_const(c, b->kids[1])) static_ok = false;
    }
    if(static_ok)
    {
        int32_t bounds[2 * RBIR_MAX_DIMS];
        for(uint32_t i = 0; i < nd; i++)
        {
            const rbf_node *b = d->kids[1 + i];
            bounds[2 * i]     = b->kids[0] ? const_bound(c, b->kids[0]) : c->option_base;
            bounds[2 * i + 1] = const_bound(c, b->kids[1]);
            if(bounds[2 * i] > bounds[2 * i + 1]) rbc_fail(c, RBC_MSG_SUBSCRIPT_OUT_OF_RANGE, b);
        }
        s         = rbc_new_array(c, d->name, bt, width, utype, as, bounds, nd, d);
        s->shared = shared;
        return;
    }
    s         = rbc_new_array(c, d->name, bt, width, utype, as, NULL, nd, d);
    s->shared = shared;
    s->dimmed = 1;
    emit_dim(c, s, d, redim);
}

static void dim(rbc_ctx *c, const rbf_node *s, bool redim)
{
    bool shared = (s->flags & RBF_F_SHARED) != 0;
    if(shared && c->cur->kind != RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ILLEGAL_IN_PROCEDURE, s);
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node *d = s->kids[i];
        if(d->flags & RBF_F_PARENS)
            dim_array(c, d, redim, shared);
        else if(redim)
            rbc_fail(c, RBC_MSG_ARRAY_NOT_DEFINED, d);
        else
            declare_scalar(c, d, shared, false);
    }
}

/** SHARED in a procedure, STATIC in a procedure, COMMON in the module. */
static void share(rbc_ctx *c, const rbf_node *s)
{
    if(c->cur->kind == RBIR_PROC_MAIN || c->cur->kind == RBIR_PROC_DEFFN)
        rbc_fail(c, RBC_MSG_ILLEGAL_OUTSIDE_PROCEDURE, s);
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node *d = s->kids[i];
        uint32_t        width, utype;
        bool            as;
        rb_type         bt   = decl_type(c, d, &width, &utype, &as);
        uint8_t         kind = (d->flags & RBF_F_PARENS) ? RBC_ARRAY : RBC_VAR;
        for(uint32_t k = 0; k < c->cur->loc.n; k++)
            if(c->cur->loc.v[k].name == d->name && c->cur->loc.v[k].kind == kind &&
               (as || c->cur->loc.v[k].as || c->cur->loc.v[k].btype == bt))
                rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
        rbc_sym *g = NULL;
        for(uint32_t k = 0; k < c->glob.n && !g; k++)
            if(c->glob.v[k].name == d->name && c->glob.v[k].kind == kind &&
               (c->glob.v[k].as ? true : c->glob.v[k].btype == bt))
                g = &c->glob.v[k];
        if(!g)
        {
            rbc_sym ns;
            memset(&ns, 0, sizeof ns);
            ns.name    = d->name;
            ns.kind    = kind;
            ns.btype   = (uint8_t)bt;
            ns.as      = as;
            ns.width   = width;
            ns.utype   = utype;
            ns.dynamic = kind == RBC_ARRAY;
            if(kind == RBC_ARRAY)
            {
                rbc_proc *save = c->cur;
                ns.op          = 0;
                rbc_sym *tmp   = NULL;
                (void)tmp;
                rbir_slot sl;
                memset(&sl, 0, sizeof sl);
                sl.type      = RBIR_ARR;
                sl.etype     = (uint8_t)rbc_storage_type(bt);
                sl.size      = sl.etype == RBIR_FIX   ? width
                               : sl.etype == RBIR_REC ? rbc_utype_size(c, utype)
                                                      : rbir_type_size((rbir_type)sl.etype);
                sl.name      = d->name;
                sl.btype     = (uint8_t)bt;
                sl.utype     = utype;
                uint32_t idx = rbir_add_slot(c->ir, NULL, &sl);
                if(idx == UINT32_MAX) rbc_oom(c);
                ns.op  = (int32_t)(idx | RBIR_GLOBAL);
                c->cur = save;
            }
            else
                ns.op = rbc_new_var_slot(c, bt, width, utype, d->name, true);
            g = rbc_add(c, &c->glob, &ns);
        }
        rbc_sym alias = *g;
        alias.shared  = 0;
        rbc_add(c, &c->cur->loc, &alias);
    }
}

static void static_decl(rbc_ctx *c, const rbf_node *s)
{
    if(c->cur->kind == RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ILLEGAL_OUTSIDE_PROCEDURE, s);
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node *d = s->kids[i];
        uint32_t        width, utype;
        bool            as;
        rb_type         bt = decl_type(c, d, &width, &utype, &as);
        if(d->flags & RBF_F_PARENS)
        {
            // STATIC a(): an array kept between calls, dimensioned later
            rbc_sym ns;
            memset(&ns, 0, sizeof ns);
            ns.name    = d->name;
            ns.kind    = RBC_ARRAY;
            ns.btype   = (uint8_t)bt;
            ns.as      = as;
            ns.width   = width;
            ns.utype   = utype;
            ns.dynamic = 1;
            rbir_slot sl;
            memset(&sl, 0, sizeof sl);
            sl.type      = RBIR_ARR;
            sl.etype     = (uint8_t)rbc_storage_type(bt);
            sl.size      = sl.etype == RBIR_FIX   ? width
                           : sl.etype == RBIR_REC ? rbc_utype_size(c, utype)
                                                  : rbir_type_size((rbir_type)sl.etype);
            sl.name      = d->name;
            sl.btype     = (uint8_t)bt;
            sl.utype     = utype;
            uint32_t idx = rbir_add_slot(c->ir, NULL, &sl);
            if(idx == UINT32_MAX) rbc_oom(c);
            ns.op = (int32_t)(idx | RBIR_GLOBAL);
            rbc_add(c, &c->cur->loc, &ns);
            continue;
        }
        for(uint32_t k = 0; k < c->cur->loc.n; k++)
            if(c->cur->loc.v[k].name == d->name && c->cur->loc.v[k].kind == RBC_VAR &&
               (as || c->cur->loc.v[k].as || c->cur->loc.v[k].btype == bt))
                rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
        rbc_sym ns;
        memset(&ns, 0, sizeof ns);
        ns.name  = d->name;
        ns.kind  = RBC_VAR;
        ns.btype = (uint8_t)bt;
        ns.as    = as;
        ns.width = width;
        ns.utype = utype;
        ns.op    = rbc_new_var_slot(c, bt, width, utype, d->name, true);
        rbc_add(c, &c->cur->loc, &ns);
    }
}

/** Notes a variable or an array COMMON names, for CHAIN to hand on in COMMON's order (D339). */
static void add_common(rbc_ctx *c, const rbc_sym *v)
{
    if(!(v->op & RBIR_GLOBAL)) return;
    if(rbir_add_common(c->ir, (uint32_t)(v->op & RBIR_SLOT_MASK)) == UINT32_MAX) rbc_oom(c);
}

static void common(rbc_ctx *c, const rbf_node *s)
{
    if(c->cur->kind != RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ILLEGAL_IN_PROCEDURE, s);
    bool shared = (s->flags & RBF_F_SHARED) != 0;
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node *d = s->kids[i];
        uint32_t        width, utype;
        bool            as;
        rb_type         bt = decl_type(c, d, &width, &utype, &as);
        if(d->flags & RBF_F_PARENS)
        {
            rbc_sym *a = rbc_array_sym(c, d, d->name, as ? RB_TYPE_NONE : d->type, 0, false);
            if(!a) a = rbc_new_array(c, d->name, bt, width, utype, as, NULL, 0, d);
            a->shared |= shared;
            add_common(c, a);
            continue;
        }
        rbc_sym *v = rbc_var_sym(c, d, d->name, as ? RB_TYPE_NONE : d->type, false);
        if(v && as && v->btype != bt) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
        if(!v) v = declare_scalar(c, d, shared, false);
        v->shared |= shared;
        add_common(c, v);
    }
}

static void constants(rbc_ctx *c, const rbf_node *s)
{
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node *d = s->kids[i];
        rbc_kval        k = rbc_const_expr(c, d->kids[0]);
        if(d->type != RB_TYPE_NONE)
        {
            if((d->type == RB_STRING) != (k.type == RB_STRING)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, d->kids[0]);
            if(k.type != RB_STRING)
            {
                rbrt_num out;
                if(rbrt_convert(k.num, (rb_type)d->type, &out)) rbc_fail(c, RBC_MSG_OVERFLOW, d->kids[0]);
                k.num  = out;
                k.type = (rb_type)d->type;
            }
        }
        bool       global;
        rbc_scope *sc = rbc_new_scope(c, &global);
        if(c->cur->kind == RBIR_PROC_DEFFN) sc = &c->cur->loc;
        for(uint32_t j = 0; j < sc->n; j++)
            if(sc->v[j].name == d->name) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, d);
        rbc_check_proc_name(c, d->name, d);
        rbc_sym ns;
        memset(&ns, 0, sizeof ns);
        ns.name  = d->name;
        ns.kind  = RBC_CONST;
        ns.btype = (uint8_t)k.type;
        ns.k     = k;
        rbc_add(c, sc, &ns);
    }
}

/* ---- Procedures ------------------------------------------------------------------------------------------------- */

/** Makes a procedure's parameter slots and symbols, and a function's result slot. */
static void make_params(rbc_ctx *c, rbc_proc *p)
{
    rbc_sig *sig = p->sig;
    for(uint32_t i = 0; i < sig->nparams; i++)
    {
        const rbc_param *pm = &sig->params[i];
        rbir_slot        sl;
        memset(&sl, 0, sizeof sl);
        sl.flags     = RBIR_SF_PARAM;
        sl.name      = pm->name;
        sl.btype     = pm->btype;
        sl.utype     = pm->utype;
        sl.etype     = (uint8_t)rbc_storage_type((rb_type)pm->btype);
        sl.type      = pm->array ? RBIR_ARR : pm->btype == RB_USER ? RBIR_REC : RBIR_PTR;
        sl.size      = pm->btype == RB_USER ? rbc_utype_size(c, pm->utype) : rbir_type_size((rbir_type)sl.etype);
        uint32_t idx = rbir_add_slot(c->ir, p->ir, &sl);
        if(idx == UINT32_MAX) rbc_oom(c);
        rbc_sym ns;
        memset(&ns, 0, sizeof ns);
        ns.name    = pm->name;
        ns.kind    = pm->array ? RBC_ARRAY : RBC_VAR;
        ns.btype   = pm->btype;
        ns.utype   = pm->utype;
        ns.as      = pm->as;
        ns.dynamic = 1;
        ns.dimmed  = 1;
        ns.op      = sl.type == RBIR_PTR ? (int32_t)(idx | RBIR_INDIRECT) : (int32_t)idx;
        rbc_add(c, &p->loc, &ns);
    }
    p->ir->nparams = sig->nparams;
    if(sig->kind != RBIR_PROC_SUB)
    {
        rbir_slot sl;
        memset(&sl, 0, sizeof sl);
        sl.type       = (uint8_t)rbc_storage_type((rb_type)sig->btype);
        sl.flags      = RBIR_SF_RESULT;
        sl.name       = sig->name;
        sl.btype      = sig->btype;
        sl.utype      = UINT32_MAX;
        p->ir->result = rbir_add_slot(c->ir, p->ir, &sl);
        if(p->ir->result == UINT32_MAX) rbc_oom(c);
        p->ir->rtype = sl.type;
    }
}

/** Starts a DEF FN: a procedure of its own, whose lines are the module's until END DEF. */
static void def_fn(rbc_ctx *c, const rbf_node *s)
{
    if(c->cur->kind != RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ILLEGAL_IN_PROCEDURE, s);
    if(rbc_find_sig(c, s->name, RBIR_PROC_DEFFN)) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, s);
    rbc_proc *p = calloc(1, sizeof *p);
    rbc_sig  *g = calloc(1, sizeof *g);
    if(!p || !g)
    {
        free(p);
        free(g);
        rbc_oom(c);
    }
    c->deffn       = p;
    p->sig         = g;
    g->name        = s->name;
    g->kind        = RBIR_PROC_DEFFN;
    rbc_proc *main = c->cur;
    memcpy(p->deftype, main->deftype, 26);
    p->parent = main;
    p->kind   = RBIR_PROC_DEFFN;
    p->src    = main->src;
    g->btype  = (uint8_t)(s->type != RB_TYPE_NONE ? s->type : rbc_default_type(c, s->name));
    rbc_read_params(c, g, s, 1);
    for(uint32_t i = 0; i < g->nparams; i++)
        if(g->params[i].btype == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[1 + i]);
    g->ir = rbir_add_proc(c->ir, RBIR_PROC_DEFFN, s->name);
    if(g->ir == UINT32_MAX) rbc_oom(c);
    p->irindex    = g->ir;
    p->ir         = c->ir->procs[g->ir];
    p->ir->source = main->src;
    c->cur        = p;
    make_params(c, p);
    if(s->kids[0])
    {
        // DEF FN name(params) = expression
        uint32_t st = mark(c, s);
        rbc_val  r;
        memset(&r, 0, sizeof r);
        rbc_val   v = rbc_expr(c, s->kids[0]);
        rbir_type t = (rbir_type)p->ir->rtype;
        r.op        = (int32_t)p->ir->result;
        r.st        = (uint8_t)t;
        r.bt        = g->btype;
        r.utype     = UINT32_MAX;
        rbc_store(c, r, v, s->kids[0]);
        set_next(c, st);
    }
}

/** Ends a DEF FN: its exits, RET, and its name made known to what follows. */
static void end_def(rbc_ctx *c, const rbf_node *s)
{
    rbc_proc *p = c->deffn;
    if(!p || c->cur != p) rbc_fail(c, RBC_MSG_END_DEF_WITHOUT_DEF, s);
    if(p->nblocks)
    {
        c->line = p->blocks[p->nblocks - 1].line;
        rbc_fail(c, RBC_MSG_DEF_WITHOUT_END_DEF, p->blocks[p->nblocks - 1].node);
    }
    rbc_patch(c, &p->exitproc, rbc_here(c));
    rbc_emit(c, RBIR_RET, RBIR_VOID, RBIR_VOID, 0, 0, 0, 0);
    rbc_finish_proc(c, p);
    rbc_sig *g = NULL;
    // add the signature to the program's: copy it, the DEF FN's own goes with it
    if(c->nsigs == c->csigs)
    {
        uint32_t cap = c->csigs ? c->csigs * 2 : 16;
        rbc_sig *n   = realloc(c->sigs, cap * sizeof *n);
        if(!n) rbc_oom(c);
        c->sigs  = n;
        c->csigs = cap;
    }
    g              = &c->sigs[c->nsigs++];
    *g             = *p->sig;
    p->sig->params = NULL;
    c->cur         = p->parent;
    rbc_free_deffn(c);
}

void rbc_free_deffn(rbc_ctx *c)
{
    rbc_proc *p = c->deffn;
    if(!p) return;
    if(p->sig) free(p->sig->params);
    free(p->sig);
    free(p->loc.v);
    for(uint32_t i = 0; i < p->nblocks; i++)
    {
        free(p->blocks[i].exits.v);
        free(p->blocks[i].ends.v);
        free(p->blocks[i].next.v);
    }
    free(p->blocks);
    free(p->labels);
    free(p->refs);
    free(p->exitproc.v);
    for(int t = 0; t < RBIR_TYPE_COUNT; t++) free(p->pool[t].v);
    for(int t = 0; t < 8; t++) free(p->blocks_of[t].v);
    free(p);
    c->deffn = NULL;
}

/* ---- PRINT and INPUT -------------------------------------------------------------------------------------------- */

static void rt_call(rbc_ctx *c, rbir_rt fn, const int32_t *ops, const uint8_t *types, uint32_t n)
{
    rbc_emit(c, RBIR_RT, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, (int32_t)fn, (int32_t)n);
    for(uint32_t i = 0; i < n; i++) rbc_emit(c, RBIR_ARG, (rbir_type)types[i], RBIR_VOID, 0, ops[i], 0, 0);
}

static void unsupported_stmt(rbc_ctx *c, const rbf_node *s)
{
    const rbf_line *ln = cur_line(c);
    uint32_t        kw = 0;
    if(s->tok < ln->ntokens && ln->tokens[s->tok].kind == RBF_TK_KEYWORD) kw = ln->tokens[s->tok].v;
    for(uint32_t i = 0; i < s->nkids; i++)
        if(s->kids[i] && s->kids[i]->kind <= RBF_N_BUILTIN) rbc_expr(c, s->kids[i]);
    uint32_t idx = rbir_add_number(c->ir, RBIR_I16, kw);
    if(idx == UINT32_MAX) rbc_oom(c);
    int32_t k = rbc_temp(c, RBIR_I16);
    rbc_emit(c, RBIR_LDK, RBIR_I16, RBIR_VOID, 0, k, (int32_t)idx, 0);
    uint8_t t = RBIR_I16;
    rt_call(c, RBIR_RT_UNSUPPORTED, &k, &t, 1);
}

static void print(rbc_ctx *c, const rbf_node *s)
{
    if(s->kids[0])
    {
        rbc_lower_part(c, s);
        return;
    }
    bool using = s->kids[1] != NULL;
    if(using)
    {
        rbc_val f = rbc_expr(c, s->kids[1]);
        if(f.bt != RB_STRING && f.bt != RB_FIXED_STRING) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[1]);
        int32_t op = rbc_as(c, f, RBIR_STR, 0);
        uint8_t t  = RBIR_STR;
        rt_call(c, RBIR_RT_USING_BEGIN, &op, &t, 1);
    }
    bool newline = true;
    for(uint32_t i = 2; i < s->nkids; i++)
    {
        const rbf_node *e = s->kids[i];
        newline           = true;
        if(e->kind == RBF_N_SEP)
        {
            newline = false;
            if(e->op == RBF_P_COMMA && !using) rt_call(c, RBIR_RT_PRINT_COMMA, NULL, NULL, 0);
            continue;
        }
        if(e->kind == RBF_N_BUILTIN && (e->kw == RBF_KW_TAB || e->kw == RBF_KW_SPC) && !using)
        {
            rbc_val v = rbc_expr(c, e->kids[0]);
            if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, e->kids[0]);
            int32_t op = rbc_as(c, v, RBIR_I16, 0);
            uint8_t t  = RBIR_I16;
            rt_call(c, e->kw == RBF_KW_TAB ? RBIR_RT_PRINT_TAB : RBIR_RT_PRINT_SPC, &op, &t, 1);
            continue;
        }
        rbc_val v = rbc_expr(c, e);
        if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, e);
        if(v.bt == RB_STRING || v.bt == RB_FIXED_STRING)
        {
            int32_t op = rbc_as(c, v, RBIR_STR, 0);
            uint8_t t  = RBIR_STR;
            rt_call(c, using ? RBIR_RT_USING_STR : RBIR_RT_PRINT_STR, &op, &t, 1);
        }
        else
        {
            rbir_type t  = v.isconst ? rbc_value_type(v.k.type) : (v.st == RBIR_F32 ? RBIR_SNG : (rbir_type)v.st);
            int32_t   op = rbc_as(c, v, t, 0);
            uint8_t   tt = (uint8_t)t;
            rt_call(c, using ? RBIR_RT_USING_NUM : RBIR_RT_PRINT_NUM, &op, &tt, 1);
        }
    }
    if(using)
    {
        int32_t op = rbc_kval_operand(c, (rbc_kval){.type = RB_INTEGER, .num = rbrt_integer(newline)}, RBIR_I16);
        uint8_t t  = RBIR_I16;
        rt_call(c, RBIR_RT_USING_END, &op, &t, 1);
    }
    else if(newline)
        rt_call(c, RBIR_RT_PRINT_END, NULL, NULL, 0);
}

static void input(rbc_ctx *c, const rbf_node *s, bool line)
{
    if(s->kids[0])
    {
        rbc_lower_part(c, s);
        return;
    }
    uint32_t nvars = s->nkids - 2;
    int32_t  prompt;
    if(s->kids[1])
        prompt = rbc_as(c, rbc_expr(c, s->kids[1]), RBIR_STR, 0);
    else
        prompt = rbc_kval_operand(c, (rbc_kval){.type = RB_STRING, .s = "", .len = 0}, RBIR_STR);
    int flags =
        ((s->flags & RBF_F_SEMI) ? RBIR_INPUT_SEMI : 0) | ((s->flags & RBF_F_NOQUESTION) ? RBIR_INPUT_NOQUESTION : 0);
    int32_t  fl = rbc_kval_operand(c, (rbc_kval){.type = RB_INTEGER, .num = rbrt_integer((rb_integer)flags)}, RBIR_I16);
    rbc_val *vars = calloc(nvars ? nvars : 1, sizeof *vars);
    if(!vars) rbc_oom(c);
    for(uint32_t i = 0; i < nvars; i++)
    {
        vars[i] = rbc_lvalue(c, s->kids[2 + i], true);
        if(vars[i].bt == RB_USER || (line && vars[i].bt != RB_STRING && vars[i].bt != RB_FIXED_STRING))
        {
            free(vars);
            rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[2 + i]);
        }
    }
    rbc_emit(c, RBIR_RT, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, line ? RBIR_RT_LINE_INPUT : RBIR_RT_INPUT,
             (int32_t)(2 + nvars));
    rbc_emit(c, RBIR_ARG, RBIR_STR, RBIR_VOID, 0, prompt, 0, 0);
    rbc_emit(c, RBIR_ARG, RBIR_I16, RBIR_VOID, 0, fl, 0, 0);
    for(uint32_t i = 0; i < nvars; i++)
        rbc_emit(c, RBIR_ARG, (rbir_type)vars[i].st, RBIR_VOID, 1, vars[i].op, 0, (int32_t)vars[i].width);
    free(vars);
}

/* ---- Statements ------------------------------------------------------------------------------------------------- */

static void lower_block(rbc_ctx *c, const rbf_node *b)
{
    for(uint32_t i = 0; i < b->nkids; i++) lower_stmt(c, b->kids[i]);
}

/**
 * Whether a FOR's value @p v (of the variable's value type) is past its limit: above it for a positive step, below it
 * for a negative one. Returns an INTEGER temporary, -1 or 0.
 */
static int32_t beyond(rbc_ctx *c, rbc_block *b, int32_t v)
{
    rbir_type st = (rbir_type)b->var.st;
    rbir_type vt = st == RBIR_F32 ? RBIR_SNG : st;
    int32_t   l  = b->limit;
    if(st == RBIR_F32)
    {
        l = rbc_temp(c, RBIR_SNG);
        rbc_emit(c, RBIR_MOV, RBIR_SNG, RBIR_F32, 0, l, b->limit, 0);
    }
    int32_t t = rbc_temp(c, RBIR_I16);
    if(b->step_sign != 0)
    {
        rbc_emit(c, RBIR_BIN, vt, RBIR_I16, b->step_sign > 0 ? RBRT_GT : RBRT_LT, t, v, l);
        return t;
    }
    int32_t stp = b->step;
    if(st == RBIR_F32)
    {
        stp = rbc_temp(c, RBIR_SNG);
        rbc_emit(c, RBIR_MOV, RBIR_SNG, RBIR_F32, 0, stp, b->step, 0);
    }
    int32_t  zero = rbc_temp(c, vt);
    uint32_t idx  = rbir_add_number(c->ir, vt, 0);
    if(idx == UINT32_MAX) rbc_oom(c);
    rbc_emit(c, RBIR_LDK, vt, RBIR_VOID, 0, zero, (int32_t)idx, 0);
    int32_t neg = rbc_temp(c, RBIR_I16);
    rbc_emit(c, RBIR_BIN, vt, RBIR_I16, RBRT_LT, neg, stp, zero);
    uint32_t to_neg = rbc_emit(c, RBIR_JNZ, RBIR_I16, RBIR_VOID, 0, neg, -1, 0);
    rbc_emit(c, RBIR_BIN, vt, RBIR_I16, RBRT_GT, t, v, l);
    uint32_t to_end            = jump(c);
    c->cur->ir->code[to_neg].b = (int32_t)rbc_here(c);
    rbc_emit(c, RBIR_BIN, vt, RBIR_I16, RBRT_LT, t, v, l);
    c->cur->ir->code[to_end].a = (int32_t)rbc_here(c);
    return t;
}

/** FOR: the variable set, the limit and the step kept, and the test the loop starts with. */
static void for_stmt(rbc_ctx *c, const rbf_node *s)
{
    const rbf_node *vn = s->kids[0];
    if(vn->kind != RBF_N_VAR || (vn->flags & RBF_F_PARENS)) rbc_fail(c, RBC_MSG_VARIABLE_REQUIRED, vn);
    rbc_val var = rbc_lvalue(c, vn, true);
    if(!rbc_is_numeric((rb_type)var.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, vn);
    rbc_val from = rbc_expr(c, s->kids[1]);
    if(!rbc_is_numeric((rb_type)from.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[1]);
    rbc_val to = rbc_expr(c, s->kids[2]);
    if(!rbc_is_numeric((rb_type)to.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[2]);
    rbc_val step;
    memset(&step, 0, sizeof step);
    if(s->kids[3])
    {
        step = rbc_expr(c, s->kids[3]);
        if(!rbc_is_numeric((rb_type)step.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[3]);
    }
    rbir_type st = (rbir_type)var.st;
    rbc_store(c, var, from, vn);
    int32_t limit = rbc_hidden(c, st, 0);
    rbc_val lv    = var;
    lv.op         = limit;
    lv.lvalue     = 1;
    rbc_store(c, lv, to, s->kids[2]);
    int8_t  sign  = 1;
    int32_t stepv = rbc_hidden(c, st, 0);
    rbc_val sv    = var;
    sv.op         = stepv;
    if(s->kids[3])
    {
        rbc_store(c, sv, step, s->kids[3]);
        if(step.isconst)
            sign = rbrt_value(step.k.num) < 0 ? -1 : 1;
        else
            sign = 0;
    }
    else
    {
        rbc_kval one = {.type = RB_INTEGER, .num = rbrt_integer(1)};
        rbc_val  k;
        memset(&k, 0, sizeof k);
        k.isconst = 1;
        k.k       = one;
        k.bt      = RB_INTEGER;
        k.st      = RBIR_I16;
        rbc_store(c, sv, k, vn);
    }
    rbc_block *b = push(c, RBC_BLK_FOR, s);
    b->var       = var;
    b->limit     = limit;
    b->step      = stepv;
    b->step_sign = sign;
    rbc_reset_temps(c);
    int32_t v = var.op;
    if(st == RBIR_F32)
    {
        v = rbc_temp(c, RBIR_SNG);
        rbc_emit(c, RBIR_MOV, RBIR_SNG, RBIR_F32, 0, v, var.op, 0);
    }
    int32_t t = beyond(c, b, v);
    rbc_list_add(c, &b->exits, rbc_emit(c, RBIR_JNZ, RBIR_I16, RBIR_VOID, 0, t, -1, 0));
    b->top = rbc_here(c);
}

/**
 * NEXT for one FOR: the step added to the variable, rounded and checked as it is stored, and back to the loop's
 * statements while the sum is within the limit. The sum is compared before it is rounded: QBasic compares the x87's
 * value, so FOR x! = 0 TO 2 STEP 1 / 3 ends when the sum is 2.0000001 though x! holds 2.
 */
static void next_one(rbc_ctx *c, const rbf_node *s, const rbf_node *vn)
{
    rbc_block *b = top(c);
    if(!b || b->kind != RBC_BLK_FOR) rbc_fail(c, RBC_MSG_NEXT_WITHOUT_FOR, s);
    if(vn)
    {
        if(vn->kind != RBF_N_VAR || (vn->flags & RBF_F_PARENS)) rbc_fail(c, RBC_MSG_NEXT_WITHOUT_FOR, s);
        rbc_val v = rbc_lvalue(c, vn, false);
        if(v.op != b->var.op) rbc_fail(c, RBC_MSG_NEXT_WITHOUT_FOR, s);
    }
    rbir_type st = (rbir_type)b->var.st;
    rbir_type vt = st == RBIR_F32 ? RBIR_SNG : st;
    int32_t   v = b->var.op, stp = b->step;
    if(st == RBIR_F32)
    {
        v = rbc_temp(c, RBIR_SNG);
        rbc_emit(c, RBIR_MOV, RBIR_SNG, RBIR_F32, 0, v, b->var.op, 0);
        stp = rbc_temp(c, RBIR_SNG);
        rbc_emit(c, RBIR_MOV, RBIR_SNG, RBIR_F32, 0, stp, b->step, 0);
    }
    int32_t sum = rbc_temp(c, vt);
    rbc_emit(c, RBIR_BIN, vt, vt, RBRT_ADD, sum, v, stp);
    rbc_emit(c, RBIR_MOV, st, vt, 0, b->var.op, sum, 0);
    int32_t t = beyond(c, b, sum);
    rbc_emit(c, RBIR_JZ, RBIR_I16, RBIR_VOID, 0, t, (int32_t)b->top, 0);
    rbc_patch(c, &b->exits, rbc_here(c));
    pop(c);
}

/** CASE: a test of SELECT's value against each item, any of which goes to the CASE's statements. */
static uint32_t case_stmt(rbc_ctx *c, const rbf_node *s)
{
    rbc_block *b = top(c);
    if(!b || b->kind != RBC_BLK_SELECT) rbc_fail(c, RBC_MSG_CASE_WITHOUT_SELECT, s);
    if(b->had_case) rbc_list_add(c, &b->ends, jump(c));
    rbc_patch(c, &b->next, rbc_here(c));
    b->had_case = 1;
    if(s->kind == RBF_N_S_CASE_ELSE)
    {
        b->had_else = 1;
        return UINT32_MAX;
    }
    uint32_t st    = mark(c, s);
    rbc_list match = {0};
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node *item = s->kids[i];
        rbc_val         sel  = b->var;
        if(item->kind == RBF_N_CASE_RANGE)
        {
            uint32_t skip = UINT32_MAX;
            for(int k = 0; k < 2; k++)
            {
                rbc_val v   = rbc_expr(c, item->kids[k]);
                bool    str = sel.bt == RB_STRING;
                if(str != (v.bt == RB_STRING || v.bt == RB_FIXED_STRING) || v.bt == RB_USER)
                    rbc_fail(c, RBC_MSG_TYPE_MISMATCH, item->kids[k]);
                rbir_type ot =
                    str ? RBIR_STR : rbc_value_type(rbrt_operand_type(RBRT_GE, (rb_type)sel.bt, (rb_type)v.bt));
                int32_t x = rbc_as(c, sel, ot, 0);
                int32_t y = rbc_as(c, v, ot, 0);
                int32_t t = rbc_temp(c, RBIR_I16);
                rbc_emit(c, RBIR_BIN, ot, RBIR_I16, k == 0 ? RBRT_GE : RBRT_LE, t, x, y);
                if(k == 0)
                    skip = rbc_emit(c, RBIR_JZ, RBIR_I16, RBIR_VOID, 0, t, -1, 0);
                else
                    rbc_list_add(c, &match, rbc_emit(c, RBIR_JNZ, RBIR_I16, RBIR_VOID, 0, t, -1, 0));
            }
            c->cur->ir->code[skip].b = (int32_t)rbc_here(c);
            continue;
        }
        rbc_val v   = rbc_expr(c, item->kids[0]);
        bool    str = sel.bt == RB_STRING;
        if(str != (v.bt == RB_STRING || v.bt == RB_FIXED_STRING) || v.bt == RB_USER)
            rbc_fail(c, RBC_MSG_TYPE_MISMATCH, item->kids[0]);
        rbrt_op   op = item->op == RBF_OP_EQ   ? RBRT_EQ
                       : item->op == RBF_OP_NE ? RBRT_NE
                       : item->op == RBF_OP_LT ? RBRT_LT
                       : item->op == RBF_OP_GT ? RBRT_GT
                       : item->op == RBF_OP_LE ? RBRT_LE
                                               : RBRT_GE;
        rbir_type ot = str ? RBIR_STR : rbc_value_type(rbrt_operand_type(op, (rb_type)sel.bt, (rb_type)v.bt));
        int32_t   x  = rbc_as(c, sel, ot, 0);
        int32_t   y  = rbc_as(c, v, ot, 0);
        int32_t   t  = rbc_temp(c, RBIR_I16);
        rbc_emit(c, RBIR_BIN, ot, RBIR_I16, (uint8_t)op, t, x, y);
        rbc_list_add(c, &match, rbc_emit(c, RBIR_JNZ, RBIR_I16, RBIR_VOID, 0, t, -1, 0));
    }
    rbc_list_add(c, &b->next, jump(c));
    rbc_patch(c, &match, rbc_here(c));
    free(match.v);
    return st;
}

static rbc_block *find_block(rbc_ctx *c, uint8_t kind)
{
    for(uint32_t i = c->cur->nblocks; i-- > 0;)
        if(c->cur->blocks[i].kind == kind) return &c->cur->blocks[i];
    return NULL;
}

static void exit_stmt(rbc_ctx *c, const rbf_node *s)
{
    switch(s->kw)
    {
        case RBF_KW_FOR:
        case RBF_KW_DO:
        {
            rbc_block *b = find_block(c, s->kw == RBF_KW_FOR ? RBC_BLK_FOR : RBC_BLK_DO);
            if(!b) rbc_fail(c, s->kw == RBF_KW_FOR ? RBC_MSG_EXIT_NOT_IN_FOR : RBC_MSG_EXIT_DO_NOT_IN_DO, s);
            rbc_list_add(c, &b->exits, jump(c));
            return;
        }
        case RBF_KW_DEF:
            // Outside a procedure EXIT SUB and EXIT FUNCTION list as EXIT DEF, and QBasic says this of them all
            if(c->cur->kind != RBIR_PROC_DEFFN) rbc_fail(c, RBC_MSG_ILLEGAL_OUTSIDE_SUB, s);
            break;
        case RBF_KW_SUB:
            if(c->cur->kind != RBIR_PROC_SUB) rbc_fail(c, RBC_MSG_ILLEGAL_OUTSIDE_SUB, s);
            break;
        default:
            if(c->cur->kind != RBIR_PROC_FUNCTION) rbc_fail(c, RBC_MSG_ILLEGAL_OUTSIDE_SUB, s);
            break;
    }
    rbc_list_add(c, &c->cur->exitproc, jump(c));
}

static void goto_label(rbc_ctx *c, const rbf_node *s, rbir_opcode op)
{
    uint32_t i = rbc_emit(c, op, RBIR_VOID, RBIR_VOID, 0, -1, 0, 0);
    label_ref(c, s->kids[0], i, 0, s);
}

static void on_goto(rbc_ctx *c, const rbf_node *s, bool gosub)
{
    rbc_val v = rbc_expr(c, s->kids[0]);
    if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[0]);
    int32_t  sel = rbc_as(c, v, RBIR_I16, 0);
    uint32_t n   = s->nkids - 1;
    rbc_emit(c, RBIR_ON, RBIR_I16, RBIR_VOID, gosub, sel, (int32_t)n, 0);
    for(uint32_t i = 0; i < n; i++)
    {
        uint32_t a = rbc_emit(c, RBIR_ARG, RBIR_VOID, RBIR_VOID, 0, -1, 0, 0);
        label_ref(c, s->kids[1 + i], a, 0, s);
    }
}

/** Compares a word with an upper-case keyword, whatever the word's case. */
static bool word_is(const char *t, size_t len, const char *kw)
{
    size_t n = strlen(kw);
    if(len < n) return false;
    for(size_t i = 0; i < n; i++)
        if(toupper((unsigned char)t[i]) != kw[i]) return false;
    return len == n || !isalnum((unsigned char)t[n]);
}

/** A metacommand in a comment: QBasic takes $STATIC and $DYNAMIC wherever they are in it, the last one winning. */
static void metacommands(rbc_ctx *c, const rbf_node *s)
{
    const char *t = s->text;
    for(uint32_t i = 0; i + 1 < s->textlen; i++)
    {
        if(t[i] != '$' || (i > 0 && !isspace((unsigned char)t[i - 1]))) continue;
        size_t rest = s->textlen - i - 1;
        if(word_is(t + i + 1, rest, "STATIC")) c->cur->dynamic = 0;
        if(word_is(t + i + 1, rest, "DYNAMIC")) c->cur->dynamic = 1;
    }
}

/** Does a statement start nothing that runs: no mark before it? */
static bool no_mark(uint16_t kind)
{
    switch(kind)
    {
        case RBF_N_S_EMPTY:
        case RBF_N_S_REM:
        case RBF_N_S_DATA:
        case RBF_N_S_DEFTYPE:
        case RBF_N_S_DECLARE:
        case RBF_N_S_SUB:
        case RBF_N_S_FUNCTION:
        case RBF_N_S_DEF_FN:
        case RBF_N_S_END_DEF:
        case RBF_N_S_ELSE:
        case RBF_N_S_ELSEIF:
        case RBF_N_S_END_IF:
        case RBF_N_S_CASE:
        case RBF_N_S_CASE_ELSE:
        case RBF_N_S_END_SELECT:
        case RBF_N_S_CONST:
        case RBF_N_S_TYPE:
        case RBF_N_S_ELEMENT:
        case RBF_N_S_END_TYPE:
        case RBF_N_S_COMMON:
        case RBF_N_S_SHARED:
        case RBF_N_S_STATIC:
        case RBF_N_S_OPTION_BASE:
            return true;
        default:
            return false;
    }
}

static void lower_stmt(rbc_ctx *c, const rbf_node *s)
{
    rbc_block *b = top(c);
    if(b && b->kind == RBC_BLK_SELECT && !b->had_case && s->kind != RBF_N_S_CASE && s->kind != RBF_N_S_CASE_ELSE &&
       s->kind != RBF_N_S_REM && s->kind != RBF_N_S_EMPTY && s->kind != RBF_N_S_END_SELECT)
        rbc_fail(c, RBC_MSG_STATEMENTS_BEFORE_CASE, s);
    uint32_t st = no_mark(s->kind) ? UINT32_MAX : mark(c, s);
    switch(s->kind)
    {
        case RBF_N_S_DECLARE:
            rbc_check_declare(c, s);
            break;
        case RBF_N_S_EMPTY:
        case RBF_N_S_DATA:
        case RBF_N_S_TRON:
        case RBF_N_S_TROFF:
            break;
        case RBF_N_S_REM:
            metacommands(c, s);
            break;
        case RBF_N_S_DEFTYPE:
            for(int l = 0; l < 26; l++)
                if(s->num.i & (1 << l)) c->cur->deftype[l] = s->type;
            if(c->cur->parent)
                for(int l = 0; l < 26; l++)
                    if(s->num.i & (1 << l)) c->cur->parent->deftype[l] = s->type;
            break;
        case RBF_N_S_LET:
        {
            rbc_val v   = rbc_expr(c, s->kids[1]);
            rbc_val dst = rbc_lvalue(c, s->kids[0], true);
            rbc_store(c, dst, v, s->kids[0]);
            break;
        }
        case RBF_N_S_CALL:
        {
            rbc_sig *sig = rbc_find_sig(c, s->name, RBIR_PROC_SUB);
            if(!sig && !rbc_find_sig(c, s->name, -1) && s->name == rbf_names_find(c->prog->names, "ABSOLUTE", 8))
            {
                // QBasic's own CALL ABSOLUTE, unless the program has a procedure of that name
                rbc_call_absolute(c, s);
                break;
            }
            if(!sig) rbc_fail(c, RBC_MSG_SUBPROGRAM_NOT_DEFINED, s);
            rbc_call_args(c, sig, s, 0, s);
            break;
        }
        case RBF_N_S_PRINT:
            print(c, s);
            break;
        case RBF_N_S_INPUT:
            input(c, s, false);
            break;
        case RBF_N_S_LINE_INPUT:
            input(c, s, true);
            break;
        case RBF_N_S_IF:
        {
            uint32_t jz = cond_jump(c, s->kids[0], RBIR_JZ);
            // RESUME NEXT after an error in the condition goes on with THEN's statements, as QBasic does
            set_next(c, st);
            st = UINT32_MAX;
            lower_block(c, s->kids[1]);
            if(s->kids[2])
            {
                uint32_t j             = jump(c);
                c->cur->ir->code[jz].b = (int32_t)rbc_here(c);
                lower_block(c, s->kids[2]);
                c->cur->ir->code[j].a = (int32_t)rbc_here(c);
            }
            else
                c->cur->ir->code[jz].b = (int32_t)rbc_here(c);
            break;
        }
        case RBF_N_S_IF_BLOCK:
        {
            uint32_t   jz = cond_jump(c, s->kids[0], RBIR_JZ);
            rbc_block *nb = push(c, RBC_BLK_IF, s);
            rbc_list_add(c, &nb->next, jz);
            break;
        }
        case RBF_N_S_ELSEIF:
        case RBF_N_S_ELSE:
        {
            if(!b || b->kind != RBC_BLK_IF || b->had_else) rbc_fail(c, RBC_MSG_ELSE_WITHOUT_IF, s);
            rbc_list_add(c, &b->ends, jump(c));
            rbc_patch(c, &b->next, rbc_here(c));
            if(s->kind == RBF_N_S_ELSE)
            {
                b->had_else = 1;
                break;
            }
            st = mark(c, s);
            rbc_list_add(c, &b->next, cond_jump(c, s->kids[0], RBIR_JZ));
            break;
        }
        case RBF_N_S_END_IF:
            if(!b || b->kind != RBC_BLK_IF) rbc_fail(c, RBC_MSG_END_IF_WITHOUT_BLOCK_IF, s);
            rbc_patch(c, &b->next, rbc_here(c));
            rbc_patch(c, &b->ends, rbc_here(c));
            pop(c);
            break;
        case RBF_N_S_SELECT:
        {
            rbc_val v = rbc_expr(c, s->kids[0]);
            if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[0]);
            rb_type   bt = v.bt == RB_FIXED_STRING ? RB_STRING : (rb_type)v.bt;
            rbir_type vt = rbc_value_type(bt);
            int32_t   h  = rbc_hidden(c, vt, 0);
            rbc_val   hv;
            memset(&hv, 0, sizeof hv);
            hv.op    = h;
            hv.st    = (uint8_t)vt;
            hv.bt    = (uint8_t)bt;
            hv.utype = UINT32_MAX;
            if(v.isconst)
                rbc_emit(c, RBIR_MOV, vt, vt, 0, h, rbc_as(c, v, vt, 0), 0);
            else
                rbc_emit(c, RBIR_MOV, vt, (rbir_type)v.st, 0, h, v.op, v.st == RBIR_FIX ? (int32_t)(v.width << 16) : 0);
            rbc_block *nb = push(c, RBC_BLK_SELECT, s);
            nb->var       = hv;
            // RESUME NEXT after an error in SELECT's expression goes past its END SELECT, as QBasic does
            nb->mark      = st;
            st            = UINT32_MAX;
            break;
        }
        case RBF_N_S_CASE:
        case RBF_N_S_CASE_ELSE:
            st = case_stmt(c, s);
            break;
        case RBF_N_S_END_SELECT:
            if(!b || b->kind != RBC_BLK_SELECT) rbc_fail(c, RBC_MSG_END_SELECT_WITHOUT_SELECT, s);
            rbc_patch(c, &b->next, rbc_here(c));
            rbc_patch(c, &b->ends, rbc_here(c));
            set_next(c, b->mark);
            pop(c);
            break;
        case RBF_N_S_FOR:
            for_stmt(c, s);
            break;
        case RBF_N_S_NEXT:
            if(s->nkids == 0)
                next_one(c, s, NULL);
            else
                for(uint32_t i = 0; i < s->nkids; i++) next_one(c, s, s->kids[i]);
            break;
        case RBF_N_S_DO:
        case RBF_N_S_WHILE:
        {
            rbc_block *nb = push(c, s->kind == RBF_N_S_DO ? RBC_BLK_DO : RBC_BLK_WHILE, s);
            if(s->kind == RBF_N_S_WHILE || s->kw != RBF_KW_NONE)
            {
                nb->top        = rbc_here(c) - 1;  // the mark: the test is a statement of its own each time
                bool     until = s->kind == RBF_N_S_DO && s->kw == RBF_KW_UNTIL;
                uint32_t j     = cond_jump(c, s->kids[0], until ? RBIR_JNZ : RBIR_JZ);
                b              = top(c);
                rbc_list_add(c, &b->exits, j);
            }
            else
                nb->top = rbc_here(c);
            break;
        }
        case RBF_N_S_LOOP:
            if(!b || b->kind != RBC_BLK_DO) rbc_fail(c, RBC_MSG_LOOP_WITHOUT_DO, s);
            if(s->kw != RBF_KW_NONE)
            {
                uint32_t j            = cond_jump(c, s->kids[0], s->kw == RBF_KW_UNTIL ? RBIR_JZ : RBIR_JNZ);
                b                     = top(c);
                c->cur->ir->code[j].b = (int32_t)b->top;
            }
            else
                rbc_emit(c, RBIR_JMP, RBIR_VOID, RBIR_VOID, 0, (int32_t)b->top, 0, 0);
            rbc_patch(c, &b->exits, rbc_here(c));
            pop(c);
            break;
        case RBF_N_S_WEND:
            if(!b || b->kind != RBC_BLK_WHILE) rbc_fail(c, RBC_MSG_WEND_WITHOUT_WHILE, s);
            rbc_emit(c, RBIR_JMP, RBIR_VOID, RBIR_VOID, 0, (int32_t)b->top, 0, 0);
            rbc_patch(c, &b->exits, rbc_here(c));
            pop(c);
            break;
        case RBF_N_S_EXIT:
            exit_stmt(c, s);
            break;
        case RBF_N_S_GOTO:
            goto_label(c, s, RBIR_JMP);
            break;
        case RBF_N_S_GOSUB:
            goto_label(c, s, RBIR_GOSUB);
            break;
        case RBF_N_S_RETURN:
            if(s->nkids)
                goto_label(c, s, RBIR_RETURN);
            else
                rbc_emit(c, RBIR_RETURN, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, 0, 0);
            break;
        case RBF_N_S_ON_GOTO:
        case RBF_N_S_ON_GOSUB:
            on_goto(c, s, s->kind == RBF_N_S_ON_GOSUB);
            break;
        case RBF_N_S_END:
            rbc_emit(c, RBIR_END, RBIR_VOID, RBIR_VOID, RBIR_END_END, 0, 0, 0);
            break;
        case RBF_N_S_STOP:
            rbc_emit(c, RBIR_END, RBIR_VOID, RBIR_VOID, RBIR_END_STOP, 0, 0, 0);
            break;
        case RBF_N_S_SYSTEM:
            rbc_emit(c, RBIR_END, RBIR_VOID, RBIR_VOID, RBIR_END_SYSTEM, 0, 0, 0);
            break;
        case RBF_N_S_DIM:
            dim(c, s, false);
            break;
        case RBF_N_S_REDIM:
            dim(c, s, true);
            break;
        case RBF_N_S_SHARED:
            share(c, s);
            break;
        case RBF_N_S_STATIC:
            static_decl(c, s);
            break;
        case RBF_N_S_COMMON:
            common(c, s);
            break;
        case RBF_N_S_ERASE:
            for(uint32_t i = 0; i < s->nkids; i++)
            {
                rbc_sym *a = rbc_named_array(c, s->kids[i]);
                rbc_emit(c, RBIR_ERASE, RBIR_VOID, RBIR_VOID, 0, a->op, 0, 0);
            }
            break;
        case RBF_N_S_CONST:
            constants(c, s);
            break;
        case RBF_N_S_OPTION_BASE:
        {
            rbc_kval k = rbc_const_expr(c, s->kids[0]);
            if(c->any_array) rbc_fail(c, RBC_MSG_ARRAY_ALREADY_DIMENSIONED, s);
            c->option_base = (int)rbrt_value(k.num);
            break;
        }
        case RBF_N_S_TYPE:
        case RBF_N_S_ELEMENT:
        case RBF_N_S_END_TYPE:
            if(c->cur->kind != RBIR_PROC_MAIN) rbc_fail(c, RBC_MSG_ILLEGAL_IN_PROCEDURE, s);
            if(s->kind != RBF_N_S_TYPE)
                rbc_fail(c, s->kind == RBF_N_S_ELEMENT ? RBC_MSG_ELEMENT_OUTSIDE_TYPE : RBC_MSG_END_TYPE_WITHOUT_TYPE,
                         s);
            break;
        case RBF_N_S_SUB:
        case RBF_N_S_FUNCTION:
            if(c->cur->kind == RBIR_PROC_MAIN || c->cur->ir->nparams || c->cur->loc.n)
                rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, s);
            make_params(c, c->cur);
            break;
        case RBF_N_S_END_SUB:
        case RBF_N_S_END_FUNCTION:
            if(c->cur->kind != (s->kind == RBF_N_S_END_SUB ? RBIR_PROC_SUB : RBIR_PROC_FUNCTION))
                rbc_fail(c, RBC_MSG_ILLEGAL_OUTSIDE_PROCEDURE, s);
            if(c->cur->nblocks)
            {
                rbc_block *ob = top(c);
                c->line       = ob->line;
                break;  // reported by the procedure's end
            }
            rbc_patch(c, &c->cur->exitproc, rbc_here(c));
            rbc_emit(c, RBIR_RET, RBIR_VOID, RBIR_VOID, 0, 0, 0, 0);
            break;
        case RBF_N_S_DEF_FN:
            def_fn(c, s);
            if(s->kids[0]) end_def(c, s);
            break;
        case RBF_N_S_END_DEF:
            end_def(c, s);
            break;
        case RBF_N_S_READ:
            for(uint32_t i = 0; i < s->nkids; i++)
            {
                rbc_val v = rbc_lvalue(c, s->kids[i], true);
                if(v.bt == RB_USER) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[i]);
                rbc_emit(c, RBIR_READ, (rbir_type)v.st, RBIR_VOID, 0, v.op, 0, (int32_t)v.width);
            }
            break;
        case RBF_N_S_RESTORE:
            if(s->nkids)
            {
                int32_t at = restore_target(c, s->kids[0]);
                rbc_emit(c, RBIR_RESTORE, RBIR_VOID, RBIR_VOID, 0, at, 0, 0);
            }
            else
                rbc_emit(c, RBIR_RESTORE, RBIR_VOID, RBIR_VOID, 0, 0, 0, 0);
            break;
        case RBF_N_S_SWAP:
        {
            rbc_val x = rbc_lvalue(c, s->kids[0], true);
            rbc_val y = rbc_lvalue(c, s->kids[1], true);
            if(x.bt != y.bt || x.utype != y.utype || x.width != y.width) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[1]);
            uint32_t size = x.st == RBIR_FIX ? x.width : x.st == RBIR_REC ? rbc_utype_size(c, x.utype) : 0;
            rbc_emit(c, RBIR_SWAP, (rbir_type)x.st, RBIR_VOID, 0, x.op, y.op, (int32_t)size);
            break;
        }
        case RBF_N_S_LSET:
        case RBF_N_S_RSET:
        {
            rbc_val v = rbc_expr(c, s->kids[1]);
            rbc_val t = rbc_lvalue(c, s->kids[0], true);
            if(s->kind == RBF_N_S_LSET && t.bt == RB_USER && v.bt == RB_USER)
            {
                // LSET between records copies the bytes the smaller holds, and leaves the rest of the target
                uint32_t tsize = rbc_utype_size(c, t.utype), vsize = rbc_utype_size(c, v.utype);
                rbc_emit(c, RBIR_MOV, RBIR_REC, RBIR_REC, 0, t.op, v.op, (int32_t)(tsize < vsize ? tsize : vsize));
                break;
            }
            if((t.bt != RB_STRING && t.bt != RB_FIXED_STRING) || (v.bt != RB_STRING && v.bt != RB_FIXED_STRING))
                rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[0]);
            int32_t src = rbc_as(c, v, RBIR_STR, 0);
            rbc_emit(c, RBIR_RT, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP,
                     s->kind == RBF_N_S_LSET ? RBIR_RT_LSET : RBIR_RT_RSET, 2);
            rbc_emit(c, RBIR_ARG, (rbir_type)t.st, RBIR_VOID, 1, t.op, 0, (int32_t)t.width);
            rbc_emit(c, RBIR_ARG, RBIR_STR, RBIR_VOID, 0, src, 0, 0);
            break;
        }
        case RBF_N_S_MID:
        {
            rbc_val t = rbc_lvalue(c, s->kids[0], true);
            if(t.bt != RB_STRING && t.bt != RB_FIXED_STRING) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[0]);
            rbc_val st = rbc_expr(c, s->kids[1]);
            if(!rbc_is_numeric((rb_type)st.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[1]);
            int32_t start = rbc_as(c, st, RBIR_I16, 0);
            int32_t len;
            if(s->kids[2])
            {
                rbc_val l = rbc_expr(c, s->kids[2]);
                if(!rbc_is_numeric((rb_type)l.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[2]);
                len = rbc_as(c, l, RBIR_I32, 0);
            }
            else
                len = rbc_kval_operand(c, (rbc_kval){.type = RB_LONG, .num = rbrt_long(RBRT_NO_LENGTH)}, RBIR_I32);
            rbc_val v = rbc_expr(c, s->kids[3]);
            if(v.bt != RB_STRING && v.bt != RB_FIXED_STRING) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[3]);
            int32_t src = rbc_as(c, v, RBIR_STR, 0);
            rbc_emit(c, RBIR_RT, RBIR_VOID, RBIR_VOID, 0, RBIR_NO_OP, RBIR_RT_MID_ASSIGN, 4);
            rbc_emit(c, RBIR_ARG, (rbir_type)t.st, RBIR_VOID, 1, t.op, 0, (int32_t)t.width);
            rbc_emit(c, RBIR_ARG, RBIR_I16, RBIR_VOID, 0, start, 0, 0);
            rbc_emit(c, RBIR_ARG, RBIR_I32, RBIR_VOID, 0, len, 0, 0);
            rbc_emit(c, RBIR_ARG, RBIR_STR, RBIR_VOID, 0, src, 0, 0);
            break;
        }
        case RBF_N_S_RANDOMIZE:
            if(s->nkids && s->kids[0])
            {
                rbc_val v = rbc_expr(c, s->kids[0]);
                if(!rbc_is_numeric((rb_type)v.bt)) rbc_fail(c, RBC_MSG_TYPE_MISMATCH, s->kids[0]);
                int32_t op = rbc_as(c, v, RBIR_DBL, 0);
                uint8_t t  = RBIR_DBL;
                rt_call(c, RBIR_RT_RANDOMIZE, &op, &t, 1);
            }
            else
                rt_call(c, RBIR_RT_RANDOMIZE_ASK, NULL, NULL, 0);
            break;
        default:
            // What the other parts of RBASIC run: the console, files, graphics, sound, errors and events; the
            // hardware's statements are checked, not run yet
            if(!rbc_lower_part(c, s)) unsupported_stmt(c, s);
            break;
    }
    set_next(c, st);
}

void rbc_lower_proc(rbc_ctx *c, rbc_proc *p)
{
    const rbf_proc *src     = c->prog->procs[p->src];
    bool            in_type = false;
    for(uint32_t l = 0; l < src->nlines; l++)
    {
        const rbf_line *ln = src->lines[l];
        c->line            = l;
        if(ln->error != RBF_MSG_NONE)
        {
            c->err->msg    = RBC_MSG_NONE;
            c->err->syntax = ln->error;
            c->err->text   = rbf_msg_text(ln->error);
            c->err->proc   = p->src;
            c->err->line   = l;
            c->err->token  = UINT32_MAX;
            c->err->col    = ln->error_col;
            longjmp(c->fail, 1);
        }
        const rbf_node *first = ln->body && ln->body->nkids ? ln->body->kids[0] : NULL;
        // TYPE blocks were read before: their lines are skipped
        if(first && first->kind == RBF_N_S_TYPE && p->kind == RBIR_PROC_MAIN)
        {
            in_type = true;
            continue;
        }
        if(in_type)
        {
            if(first && first->kind == RBF_N_S_END_TYPE) in_type = false;
            continue;
        }
        if(ln->label_kind != RBF_LABEL_NONE)
        {
            rbc_block *b = top(c);
            if(b && b->kind == RBC_BLK_SELECT && !b->had_case) rbc_fail_tok(c, RBC_MSG_STATEMENTS_BEFORE_CASE, 0);
            define_label(c, ln);
        }
        if(ln->body) lower_block(c, ln->body);
    }
    // Blocks left open
    rbc_proc *q = c->deffn ? c->deffn : p;
    if(c->deffn)
    {
        c->cur = c->deffn;
        if(q->nblocks == 0)
        {
            c->line = 0;
            rbc_fail(c, RBC_MSG_DEF_WITHOUT_END_DEF, NULL);
        }
    }
    if(q->nblocks)
    {
        rbc_block *b = &q->blocks[q->nblocks - 1];
        c->line      = b->line;
        rbc_msg msg  = b->kind == RBC_BLK_FOR     ? RBC_MSG_FOR_WITHOUT_NEXT
                       : b->kind == RBC_BLK_IF    ? RBC_MSG_BLOCK_IF_WITHOUT_END_IF
                       : b->kind == RBC_BLK_DO    ? RBC_MSG_DO_WITHOUT_LOOP
                       : b->kind == RBC_BLK_WHILE ? RBC_MSG_WHILE_WITHOUT_WEND
                                                  : RBC_MSG_SELECT_WITHOUT_END_SELECT;
        rbc_fail(c, msg, b->node);
    }
    if(p->kind == RBIR_PROC_MAIN)
        rbc_emit(c, RBIR_END, RBIR_VOID, RBIR_VOID, RBIR_END_MODULE, 0, 0, 0);
    else
    {
        rbc_patch(c, &p->exitproc, rbc_here(c));
        rbc_emit(c, RBIR_RET, RBIR_VOID, RBIR_VOID, 0, 0, 0, 0);
    }
}

void rbc_finish_proc(rbc_ctx *c, rbc_proc *p)
{
    rbc_proc *save = c->cur;
    c->cur         = p;
    for(uint32_t i = 0; i < p->nrefs; i++)
    {
        const rbc_labelref *r   = &p->refs[i];
        const rbc_labeldef *def = NULL;
        for(uint32_t k = 0; k < p->nlabels && !def; k++)
            if(label_is(r->label, p->labels[k].kind, p->labels[k].value)) def = &p->labels[k];
        if(!def)
        {
            c->line = r->line;
            rbc_fail(c, RBC_MSG_LABEL_NOT_DEFINED, r->at);
        }
        p->ir->code[r->insn].a = (int32_t)def->insn;
    }
    if(p->kind == RBIR_PROC_MAIN && !c->main_labels && p->nlabels)
    {
        c->main_labels = malloc(p->nlabels * sizeof *c->main_labels);
        if(!c->main_labels) rbc_oom(c);
        memcpy(c->main_labels, p->labels, p->nlabels * sizeof *c->main_labels);
        c->nmain_labels = p->nlabels;
    }
    c->cur = save;
}

void rbc_module_label(rbc_ctx *c, const rbf_node *label, uint32_t insn, const rbf_node *at)
{
    if(c->cur->kind == RBIR_PROC_SUB || c->cur->kind == RBIR_PROC_FUNCTION)
    {
        // The main module is lowered first: its labels are known, and the error comes in its order, as QBasic's
        for(uint32_t k = 0; k < c->nmain_labels; k++)
            if(label_is(label, c->main_labels[k].kind, c->main_labels[k].value))
            {
                c->cur->ir->code[insn].a = (int32_t)c->main_labels[k].insn;
                return;
            }
        rbc_fail(c, RBC_MSG_LABEL_NOT_DEFINED, at);
    }
    if(c->nmodrefs == c->cmodrefs)
    {
        uint32_t           cap = c->cmodrefs ? c->cmodrefs * 2 : 16;
        struct rbc_modref *n   = realloc(c->modrefs, cap * sizeof *n);
        if(!n) rbc_oom(c);
        c->modrefs  = n;
        c->cmodrefs = cap;
    }
    c->modrefs[c->nmodrefs++] = (struct rbc_modref){label, at, c->cur->irindex, insn, c->cur->src, c->line};
}

void rbc_resolve_module_labels(rbc_ctx *c, rbc_proc *scratch)
{
    for(uint32_t i = 0; i < c->nmodrefs; i++)
    {
        const struct rbc_modref *r   = &c->modrefs[i];
        const rbc_labeldef      *def = NULL;
        for(uint32_t k = 0; k < c->nmain_labels && !def; k++)
            if(label_is(r->label, c->main_labels[k].kind, c->main_labels[k].value)) def = &c->main_labels[k];
        if(!def)
        {
            // QBasic's handlers are the main module's: a label of a procedure is not one
            scratch->src = r->src;
            c->cur       = scratch;
            c->line      = r->line;
            rbc_fail(c, RBC_MSG_LABEL_NOT_DEFINED, r->at);
        }
        c->ir->procs[r->irproc]->code[r->insn].a = (int32_t)def->insn;
    }
}
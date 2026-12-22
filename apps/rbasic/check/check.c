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
 * @file check.c
 * @brief The checker's driver: the program's TYPEs, procedures and DATA first, then each procedure lowered (D323).
 */

#include "check/internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define RBC_MSG_TEXT(id, text) text,
static const char *const messages[] = {RBC_MESSAGE_LIST(RBC_MSG_TEXT)};
#undef RBC_MSG_TEXT

const char *rbc_msg_text(rbc_msg msg) { return msg < RBC_MSG_COUNT ? messages[msg] : ""; }

/* ---- Errors and lists ------------------------------------------------------------------------------------------- */

_Noreturn void rbc_fail_tok(rbc_ctx *c, rbc_msg msg, uint32_t tok)
{
    rbf_node n;
    memset(&n, 0, sizeof n);
    n.tok = (uint16_t)tok;
    rbc_fail(c, msg, &n);
}

_Noreturn void rbc_fail(rbc_ctx *c, rbc_msg msg, const rbf_node *at)
{
    rbc_error *e         = c->err;
    e->msg               = msg;
    e->syntax            = RBF_MSG_NONE;
    e->text              = rbc_msg_text(msg);
    e->proc              = c->cur ? c->cur->src : 0;
    e->line              = c->line;
    e->token             = UINT32_MAX;
    e->col               = 0;
    const rbf_proc *proc = c->prog->procs[e->proc];
    if(at && e->line < proc->nlines)
    {
        const rbf_line *ln = proc->lines[e->line];
        if(at->tok < ln->ntokens)
        {
            e->token = at->tok;
            e->col   = ln->tokens[at->tok].lcol;
        }
    }
    longjmp(c->fail, 1);
}

_Noreturn void rbc_oom(rbc_ctx *c) { rbc_fail(c, RBC_MSG_OUT_OF_MEMORY, NULL); }

void rbc_list_add(rbc_ctx *c, rbc_list *l, uint32_t v)
{
    if(l->n == l->cap)
    {
        uint32_t  cap = l->cap ? l->cap * 2 : 8;
        uint32_t *n   = realloc(l->v, cap * sizeof *n);
        if(!n) rbc_oom(c);
        l->v   = n;
        l->cap = cap;
    }
    l->v[l->n++] = v;
}

/** Points the jumps of a list at an instruction: a JMP's a, a conditional jump's b. */
void rbc_patch(rbc_ctx *c, rbc_list *l, uint32_t target)
{
    for(uint32_t i = 0; i < l->n; i++)
    {
        rbir_insn *in = &c->cur->ir->code[l->v[i]];
        if(in->op == RBIR_JZ || in->op == RBIR_JNZ)
            in->b = (int32_t)target;
        else
            in->a = (int32_t)target;
    }
    l->n = 0;
}

uint32_t rbc_emit(rbc_ctx *c, rbir_opcode op, rbir_type t, rbir_type t2, uint8_t x, int32_t a, int32_t b, int32_t c3)
{
    uint32_t i = rbir_emit(c->cur->ir, op, t, t2, x, a, b, c3);
    if(i == UINT32_MAX) rbc_oom(c);
    return i;
}

uint32_t rbc_here(rbc_ctx *c) { return c->cur->ir->ncode; }

const char *rbc_name(rbc_ctx *c, uint32_t name) { return rbf_names_text(c->prog->names, name); }

/* ---- Types ------------------------------------------------------------------------------------------------------ */

rbir_type rbc_value_type(rb_type bt)
{
    switch(bt)
    {
        case RB_INTEGER:
            return RBIR_I16;
        case RB_LONG:
            return RBIR_I32;
        case RB_SINGLE:
            return RBIR_SNG;
        case RB_DOUBLE:
            return RBIR_DBL;
        case RB_STRING:
        case RB_FIXED_STRING:
            return RBIR_STR;
        case RB_USER:
            return RBIR_REC;
        default:
            return RBIR_VOID;
    }
}

rbir_type rbc_storage_type(rb_type bt)
{
    switch(bt)
    {
        case RB_SINGLE:
            return RBIR_F32;
        case RB_FIXED_STRING:
            return RBIR_FIX;
        default:
            return rbc_value_type(bt);
    }
}

bool rbc_is_numeric(rb_type bt) { return bt >= RB_INTEGER && bt <= RB_DOUBLE; }

rb_type rbc_default_type(rbc_ctx *c, uint32_t name)
{
    const char *s = rbc_name(c, name);
    int         l = toupper((unsigned char)s[0]) - 'A';
    if(l < 0 || l >= 26) return RB_SINGLE;
    return (rb_type)c->cur->deftype[l];
}

/* ---- Slots ------------------------------------------------------------------------------------------------------ */

static int32_t add_slot(rbc_ctx *c, rbir_proc *proc, const rbir_slot *s)
{
    uint32_t i = rbir_add_slot(c->ir, proc, s);
    if(i == UINT32_MAX) rbc_oom(c);
    return proc ? (int32_t)i : (int32_t)(i | RBIR_GLOBAL);
}

static rbir_slot plain_slot(rbir_type t, uint32_t size, uint8_t flags)
{
    rbir_slot s;
    memset(&s, 0, sizeof s);
    s.type  = (uint8_t)t;
    s.size  = size;
    s.flags = flags;
    s.name  = UINT32_MAX;
    s.utype = UINT32_MAX;
    s.btype = RB_TYPE_NONE;
    return s;
}

int32_t rbc_temp(rbc_ctx *c, rbir_type t)
{
    rbc_proc *p = c->cur;
    if(p->used[t] < p->pool[t].n) return (int32_t)p->pool[t].v[p->used[t]++];
    rbir_slot s  = plain_slot(t, 0, RBIR_SF_TEMP);
    int32_t   op = add_slot(c, p->ir, &s);
    rbc_list_add(c, &p->pool[t], (uint32_t)op);
    p->used[t]++;
    return op;
}

int32_t rbc_temp_block(rbc_ctx *c, uint32_t n)
{
    rbc_proc *p = c->cur;
    if(n == 0) n = 1;
    if(n > 8)
    {
        // Rare: more than 8 subscripts take fresh slots every time
        int32_t first = -1;
        for(uint32_t i = 0; i < n; i++)
        {
            rbir_slot s  = plain_slot(RBIR_I16, 0, RBIR_SF_TEMP);
            int32_t   op = add_slot(c, p->ir, &s);
            if(i == 0) first = op;
        }
        return first;
    }
    rbc_list *l = &p->blocks_of[n - 1];
    if(p->used_blocks[n - 1] < l->n) return (int32_t)l->v[p->used_blocks[n - 1]++];
    int32_t first = -1;
    for(uint32_t i = 0; i < n; i++)
    {
        rbir_slot s  = plain_slot(RBIR_I16, 0, RBIR_SF_TEMP);
        int32_t   op = add_slot(c, p->ir, &s);
        if(i == 0) first = op;
    }
    rbc_list_add(c, l, (uint32_t)first);
    p->used_blocks[n - 1]++;
    return first;
}

int32_t rbc_hidden(rbc_ctx *c, rbir_type t, uint32_t size)
{
    rbir_slot s = plain_slot(t, size, RBIR_SF_HIDDEN);
    return add_slot(c, c->cur->ir, &s);
}

void rbc_reset_temps(rbc_ctx *c)
{
    memset(c->cur->used, 0, sizeof c->cur->used);
    memset(c->cur->used_blocks, 0, sizeof c->cur->used_blocks);
}

int32_t rbc_new_var_slot(rbc_ctx *c, rb_type bt, uint32_t width, uint32_t utype, uint32_t name, bool global)
{
    rbir_type st = rbc_storage_type(bt);
    rbir_slot s  = plain_slot(st, st == RBIR_FIX ? width : st == RBIR_REC ? rbc_utype_size(c, utype) : 0, 0);
    s.name       = name;
    s.btype      = (uint8_t)bt;
    s.utype      = utype;
    return add_slot(c, global ? NULL : c->cur->ir, &s);
}

/* ---- Scopes ----------------------------------------------------------------------------------------------------- */

rbc_sym *rbc_find(rbc_scope *s, uint32_t name, uint8_t kind)
{
    for(uint32_t i = 0; i < s->n; i++)
        if(s->v[i].name == name && s->v[i].kind == kind) return &s->v[i];
    return NULL;
}

rbc_sym *rbc_add(rbc_ctx *c, rbc_scope *s, const rbc_sym *sym)
{
    if(s->n == s->cap)
    {
        uint32_t cap = s->cap ? s->cap * 2 : 32;
        rbc_sym *n   = realloc(s->v, cap * sizeof *n);
        if(!n) rbc_oom(c);
        s->v   = n;
        s->cap = cap;
    }
    s->v[s->n] = *sym;
    return &s->v[s->n++];
}

rbc_sig *rbc_find_sig(rbc_ctx *c, uint32_t name, int kind)
{
    for(uint32_t i = 0; i < c->nsigs; i++)
        if(c->sigs[i].name == name && (kind < 0 || c->sigs[i].kind == kind)) return &c->sigs[i];
    return NULL;
}

static rbc_sig *add_sig(rbc_ctx *c)
{
    if(c->nsigs == c->csigs)
    {
        uint32_t cap = c->csigs ? c->csigs * 2 : 16;
        rbc_sig *n   = realloc(c->sigs, cap * sizeof *n);
        if(!n) rbc_oom(c);
        c->sigs  = n;
        c->csigs = cap;
    }
    rbc_sig *s = &c->sigs[c->nsigs++];
    memset(s, 0, sizeof *s);
    return s;
}

/* ---- User types ------------------------------------------------------------------------------------------------- */

uint32_t rbc_utype_find(rbc_ctx *c, uint32_t name)
{
    for(uint32_t i = 0; i < c->ir->nutypes; i++)
        if(c->ir->utypes[i].name == name) return i;
    return UINT32_MAX;
}

uint32_t rbc_utype_size(rbc_ctx *c, uint32_t ut) { return ut < c->ir->nutypes ? c->ir->utypes[ut].size : 0; }

/** The first statement of a parsed line, or NULL. */
static const rbf_node *first_stmt(const rbf_line *ln)
{
    if(!ln->body || ln->body->nkids == 0) return NULL;
    return ln->body->kids[0];
}

/** Is a line nothing but comments and blanks? */
static bool only_comments(const rbf_line *ln)
{
    if(!ln->body) return false;
    for(uint32_t i = 0; i < ln->body->nkids; i++)
    {
        uint16_t k = ln->body->kids[i]->kind;
        if(k != RBF_N_S_REM && k != RBF_N_S_EMPTY) return false;
    }
    return true;
}

/** Reads the main module's TYPE blocks into the program's user types. */
static void read_types(rbc_ctx *c)
{
    const rbf_proc *main = c->prog->procs[0];
    for(uint32_t l = 0; l < main->nlines; l++)
    {
        const rbf_node *s = first_stmt(main->lines[l]);
        if(!s || s->kind != RBF_N_S_TYPE) continue;
        c->line = l;
        if(rbc_utype_find(c, s->name) != UINT32_MAX) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, s);
        uint32_t ut = rbir_add_utype(c->ir, s->name);
        if(ut == UINT32_MAX) rbc_oom(c);
        bool ended = false;
        for(l++; l < main->nlines; l++)
        {
            const rbf_line *ln = main->lines[l];
            c->line            = l;
            if(ln->error != RBF_MSG_NONE) break;  // reported when the main module is lowered
            if(only_comments(ln)) continue;
            const rbf_node *e = first_stmt(ln);
            if(e->kind == RBF_N_S_END_TYPE)
            {
                ended = true;
                break;
            }
            if(e->kind != RBF_N_S_ELEMENT) rbc_fail(c, RBC_MSG_STATEMENT_ILLEGAL_IN_TYPE, e);
            const rbf_node *as = e->kids[0];
            rbir_element    el;
            memset(&el, 0, sizeof el);
            el.name  = e->name;
            el.btype = as->type;
            el.utype = UINT32_MAX;
            switch(as->type)
            {
                case RB_STRING:
                    rbc_fail(c, RBC_MSG_EXPECTED_STAR, as);
                case RB_FIXED_STRING:
                {
                    rbc_kval k = rbc_const_expr(c, as->kids[0]);
                    double   w = k.type == RB_STRING ? -1 : rbrt_value(k.num);
                    if(w < 1 || w > RB_STRING_MAX) rbc_fail(c, RBC_MSG_ILLEGAL_FUNCTION_CALL, as->kids[0]);
                    el.type = RBIR_FIX;
                    el.size = (uint32_t)w;
                    break;
                }
                case RB_USER:
                    el.utype = rbc_utype_find(c, as->name);
                    if(el.utype == UINT32_MAX || el.utype == ut) rbc_fail(c, RBC_MSG_TYPE_NOT_DEFINED, as);
                    el.type = RBIR_REC;
                    el.size = c->ir->utypes[el.utype].size;
                    break;
                default:
                    el.type = (uint8_t)rbc_storage_type((rb_type)as->type);
                    el.size = rbir_type_size((rbir_type)el.type);
                    break;
            }
            rbir_utype *u = &c->ir->utypes[ut];
            for(uint32_t i = 0; i < u->nelements; i++)
                if(u->elements[i].name == e->name) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, e);
            el.offset = u->size;
            if(rbir_add_element(u, &el) == UINT32_MAX) rbc_oom(c);
            u->size += el.size;
        }
        if(!ended)
        {
            c->line = l < main->nlines ? l : main->nlines - 1;
            rbc_fail(c, RBC_MSG_TYPE_WITHOUT_END_TYPE, s);
        }
    }
}

/* ---- Procedures ------------------------------------------------------------------------------------------------- */

static rb_type param_type(rbc_ctx *c, const rbf_node *pm, uint32_t *utype)
{
    *utype = UINT32_MAX;
    if(pm->kids[0])
    {
        const rbf_node *as = pm->kids[0];
        if(as->type == RB_USER)
        {
            *utype = rbc_utype_find(c, as->name);
            if(*utype == UINT32_MAX) rbc_fail(c, RBC_MSG_TYPE_NOT_DEFINED, as);
        }
        if(as->type == RB_FIXED_STRING) rbc_fail(c, RBC_MSG_ILLEGAL_FUNCTION_CALL, as);
        return (rb_type)as->type;
    }
    if(pm->type != RB_TYPE_NONE) return (rb_type)pm->type;
    return rbc_default_type(c, pm->name);
}

/** Fills a signature's parameters from a SUB, FUNCTION or DEF FN line's PARAMs, from kid @p first. */
void rbc_read_params(rbc_ctx *c, rbc_sig *sig, const rbf_node *n, uint32_t first)
{
    sig->nparams = n->nkids > first ? n->nkids - first : 0;
    sig->params  = sig->nparams ? calloc(sig->nparams, sizeof *sig->params) : NULL;
    if(sig->nparams && !sig->params) rbc_oom(c);
    for(uint32_t i = 0; i < sig->nparams; i++)
    {
        const rbf_node *pm = n->kids[first + i];
        for(uint32_t j = 0; j < i; j++)
            if(sig->params[j].name == pm->name && (pm->flags & RBF_F_ARRAY) == (sig->params[j].array ? RBF_F_ARRAY : 0))
                rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, pm);
        sig->params[i].name  = pm->name;
        sig->params[i].array = (pm->flags & RBF_F_ARRAY) != 0;
        sig->params[i].as    = pm->kids[0] != NULL;
        sig->params[i].btype = (uint8_t)param_type(c, pm, &sig->params[i].utype);
    }
}

void rbc_check_declare(rbc_ctx *c, const rbf_node *s)
{
    rbc_sig *sig = rbc_find_sig(c, s->name, s->kw == RBF_KW_FUNCTION ? RBIR_PROC_FUNCTION : RBIR_PROC_SUB);
    if(!sig) return;  // a procedure the program does not have: Subprogram not defined where it is called
    if(sig->kind == RBIR_PROC_FUNCTION)
    {
        // The function's type by the DEFtype in force at the DECLARE: another at its FUNCTION line is Duplicate
        // definition there, as QBasic reports it
        rb_type t = s->type != RB_TYPE_NONE ? (rb_type)s->type : rbc_default_type(c, s->name);
        if(t != sig->btype)
        {
            c->cur       = NULL;
            c->line      = sig->line;
            rbc_error *e = c->err;
            e->msg       = RBC_MSG_DUPLICATE_DEFINITION;
            e->syntax    = RBF_MSG_NONE;
            e->text      = rbc_msg_text(RBC_MSG_DUPLICATE_DEFINITION);
            e->proc      = sig->src;
            e->line      = sig->line;
            e->token     = UINT32_MAX;
            e->col       = 0;
            longjmp(c->fail, 1);
        }
    }
    if(!(s->flags & RBF_F_PARENS)) return;  // DECLARE without a list of parameters checks none
    if(s->nkids != sig->nparams) rbc_fail(c, RBC_MSG_ARGUMENT_COUNT, s);
    for(uint32_t i = 0; i < s->nkids; i++)
    {
        const rbf_node  *pm   = s->kids[i];
        const rbc_param *want = &sig->params[i];
        // BYVAL is for procedures in other languages: a BASIC procedure's parameter never matches it
        if(pm->flags & RBF_F_BYVAL) rbc_fail(c, RBC_MSG_PARAMETER_TYPE, pm);
        if(pm->kids[0] && pm->kids[0]->type == RB_TYPE_NONE) continue;  // AS ANY
        uint32_t ut;
        rb_type  t = param_type(c, pm, &ut);
        if(t != want->btype || ut != want->utype || ((pm->flags & RBF_F_ARRAY) != 0) != (want->array != 0))
            rbc_fail(c, RBC_MSG_PARAMETER_TYPE, pm);
    }
}

/** Finds each SUB's and FUNCTION's line and makes its signature and its IR procedure. */
static void read_procs(rbc_ctx *c, rbc_proc *scratch)
{
    for(uint32_t i = 1; i < c->prog->nprocs; i++)
    {
        const rbf_proc *src = c->prog->procs[i];
        memcpy(scratch->deftype, src->deftype, 26);
        scratch->src = i;
        c->cur       = scratch;
        for(uint32_t l = 0; l < src->nlines; l++)
        {
            const rbf_line *ln = src->lines[l];
            c->line            = l;
            if(ln->error != RBF_MSG_NONE)
            {
                c->err->msg    = RBC_MSG_NONE;
                c->err->syntax = ln->error;
                c->err->text   = rbf_msg_text(ln->error);
                c->err->proc   = i;
                c->err->line   = l;
                c->err->token  = UINT32_MAX;
                c->err->col    = ln->error_col;
                longjmp(c->fail, 1);
            }
            const rbf_node *s = first_stmt(ln);
            if(!s) continue;
            if(s->kind == RBF_N_S_DEFTYPE)
            {
                for(uint32_t k = 0; k < ln->body->nkids; k++)
                {
                    const rbf_node *d = ln->body->kids[k];
                    if(d->kind != RBF_N_S_DEFTYPE) continue;
                    for(int b = 0; b < 26; b++)
                        if(d->num.i & (1 << b)) scratch->deftype[b] = d->type;
                }
                continue;
            }
            if(s->kind != RBF_N_S_SUB && s->kind != RBF_N_S_FUNCTION) continue;
            if(rbc_find_sig(c, s->name, -1)) rbc_fail(c, RBC_MSG_DUPLICATE_DEFINITION, s);
            rbc_sig *sig   = add_sig(c);
            sig->name      = s->name;
            sig->kind      = s->kind == RBF_N_S_SUB ? RBIR_PROC_SUB : RBIR_PROC_FUNCTION;
            sig->src       = i;
            sig->line      = l;
            sig->is_static = (s->flags & RBF_F_STATIC) != 0;
            sig->btype     = sig->kind == RBIR_PROC_FUNCTION
                                 ? (uint8_t)(s->type != RB_TYPE_NONE ? s->type : rbc_default_type(c, s->name))
                                 : RB_TYPE_NONE;
            rbc_read_params(c, sig, s, 0);
            sig->ir = rbir_add_proc(c->ir, sig->kind, s->name);
            if(sig->ir == UINT32_MAX) rbc_oom(c);
            c->ir->procs[sig->ir]->source = i;
            break;
        }
    }
    c->cur = NULL;
}

/** Splits DATA's text into items, as READ takes them: quoted strings, or what is between commas, trimmed. */
static void read_data_items(rbc_ctx *c, const char *t, uint32_t len)
{
    uint32_t i = 0;
    for(;;)
    {
        while(i < len && (t[i] == ' ' || t[i] == '\t')) i++;
        if(i < len && t[i] == '"')
        {
            uint32_t s = ++i;
            while(i < len && t[i] != '"') i++;
            if(rbir_add_data(c->ir, t + s, i - s, true) == UINT32_MAX) rbc_oom(c);
            if(i < len) i++;
            while(i < len && t[i] != ',') i++;
        }
        else
        {
            uint32_t s = i;
            while(i < len && t[i] != ',') i++;
            uint32_t e = i;
            while(e > s && (t[e - 1] == ' ' || t[e - 1] == '\t')) e--;
            if(rbir_add_data(c->ir, t + s, e - s, false) == UINT32_MAX) rbc_oom(c);
        }
        if(i >= len) break;
        i++;  // the comma
    }
}

/** Collects every DATA item, the main module's first, and where each line's first item is. */
static void read_data(rbc_ctx *c)
{
    c->datamap = calloc(c->prog->nprocs, sizeof *c->datamap);
    if(!c->datamap) rbc_oom(c);
    for(uint32_t p = 0; p < c->prog->nprocs; p++)
    {
        const rbf_proc *src = c->prog->procs[p];
        c->datamap[p]       = calloc(src->nlines + 1, sizeof **c->datamap);
        if(!c->datamap[p]) rbc_oom(c);
        for(uint32_t l = 0; l < src->nlines; l++)
        {
            c->datamap[p][l]   = c->ir->ndata;
            const rbf_line *ln = src->lines[l];
            if(!ln->body) continue;
            for(uint32_t k = 0; k < ln->body->nkids; k++)
            {
                const rbf_node *d = ln->body->kids[k];
                if(d->kind == RBF_N_S_DATA) read_data_items(c, d->text, d->textlen);
            }
        }
        c->datamap[p][src->nlines] = c->ir->ndata;
    }
}

/* ---- The whole program ------------------------------------------------------------------------------------------ */

static void free_proc(rbc_proc *p)
{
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
    memset(p, 0, sizeof *p);
}

bool rbc_check(const rbf_program *prog, rbir_program **out, rbc_error *err)
{
    rbc_ctx  *c = calloc(1, sizeof *c);
    rbc_proc *p = calloc(1, sizeof *p);
    *out        = NULL;
    memset(err, 0, sizeof *err);
    if(!c || !p)
    {
        free(c);
        free(p);
        err->msg  = RBC_MSG_OUT_OF_MEMORY;
        err->text = rbc_msg_text(err->msg);
        return false;
    }
    c->prog = prog;
    c->err  = err;
    c->ir   = rbir_program_new();
    bool ok = false;
    if(setjmp(c->fail) == 0)
    {
        if(!c->ir) rbc_oom(c);
        if(rbir_add_proc(c->ir, RBIR_PROC_MAIN, UINT32_MAX) == UINT32_MAX) rbc_oom(c);
        read_types(c);
        read_procs(c, p);
        free_proc(p);
        read_data(c);

        // The main module, then each SUB and FUNCTION in their order
        p->ir      = c->ir->procs[0];
        p->irindex = 0;
        p->src     = 0;
        p->kind    = RBIR_PROC_MAIN;
        memcpy(p->deftype, prog->procs[0]->deftype, 26);
        c->cur = p;
        rbc_lower_proc(c, p);
        rbc_finish_proc(c, p);
        free_proc(p);
        for(uint32_t i = 1; i < prog->nprocs; i++)
        {
            rbc_sig *sig = NULL;
            for(uint32_t s = 0; s < c->nsigs; s++)
                if(c->sigs[s].src == i && c->sigs[s].kind != RBIR_PROC_DEFFN) sig = &c->sigs[s];
            if(!sig) continue;
            p->ir        = c->ir->procs[sig->ir];
            p->irindex   = sig->ir;
            p->src       = i;
            p->kind      = sig->kind;
            p->sig       = sig;
            p->is_static = sig->is_static;
            memcpy(p->deftype, prog->procs[i]->deftype, 26);
            c->cur = p;
            rbc_lower_proc(c, p);
            rbc_finish_proc(c, p);
            free_proc(p);
        }
        rbc_resolve_module_labels(c, p);
        ok = true;
    }
    rbc_free_deffn(c);
    free_proc(p);
    free(p);
    for(uint32_t i = 0; i < c->nsigs; i++) free(c->sigs[i].params);
    free(c->sigs);
    free(c->glob.v);
    if(c->datamap)
        for(uint32_t i = 0; i < prog->nprocs; i++) free(c->datamap[i]);
    free(c->datamap);
    free(c->main_labels);
    free(c->modrefs);
    if(ok)
        *out = c->ir;
    else
        rbir_program_free(c->ir);
    free(c);
    return ok;
}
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
 * @file ir.c
 * @brief RBASIC's intermediate representation: building a program and writing it as text (D323).
 */

#include "ir/ir.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Makes room for one more item in a growing array; false if out of memory. */
static bool grow(void **items, uint32_t n, uint32_t *cap, size_t size)
{
    if(n < *cap) return true;
    uint32_t c = *cap ? *cap * 2 : 16;
    void    *p = realloc(*items, (size_t)c * size);
    if(!p) return false;
    *items = p;
    *cap   = c;
    return true;
}

#define GROW(arr, n, cap) grow((void **)&(arr), (n), &(cap), sizeof(*(arr)))

rbir_program *rbir_program_new(void) { return calloc(1, sizeof(rbir_program)); }

void rbir_program_free(rbir_program *p)
{
    if(!p) return;
    for(uint32_t i = 0; i < p->nprocs; i++)
    {
        free(p->procs[i]->slots);
        free(p->procs[i]->code);
        free(p->procs[i]);
    }
    for(uint32_t i = 0; i < p->nutypes; i++) free(p->utypes[i].elements);
    free(p->procs);
    free(p->globals);
    free(p->consts);
    free(p->pool);
    free(p->stmts);
    free(p->data);
    free(p->bounds);
    free(p->utypes);
    free(p);
}

uint32_t rbir_add_proc(rbir_program *p, uint8_t kind, uint32_t name)
{
    if(!GROW(p->procs, p->nprocs, p->cprocs)) return UINT32_MAX;
    rbir_proc *proc = calloc(1, sizeof(rbir_proc));
    if(!proc) return UINT32_MAX;
    proc->kind          = kind;
    proc->name          = name;
    proc->result        = UINT32_MAX;
    p->procs[p->nprocs] = proc;
    return p->nprocs++;
}

uint32_t rbir_add_slot(rbir_program *p, rbir_proc *proc, const rbir_slot *slot)
{
    if(proc == NULL)
    {
        if(!GROW(p->globals, p->nglobals, p->cglobals)) return UINT32_MAX;
        p->globals[p->nglobals] = *slot;
        return p->nglobals++;
    }
    if(!GROW(proc->slots, proc->nslots, proc->cslots)) return UINT32_MAX;
    proc->slots[proc->nslots] = *slot;
    return proc->nslots++;
}

uint32_t rbir_emit(rbir_proc *proc, rbir_opcode op, rbir_type t, rbir_type t2, uint8_t x, int32_t a, int32_t b,
                   int32_t c)
{
    if(!GROW(proc->code, proc->ncode, proc->ccode)) return UINT32_MAX;
    rbir_insn *i = &proc->code[proc->ncode];
    i->op        = (uint8_t)op;
    i->t         = (uint8_t)t;
    i->t2        = (uint8_t)t2;
    i->x         = x;
    i->a         = a;
    i->b         = b;
    i->c         = c;
    return proc->ncode++;
}

uint32_t rbir_add_number(rbir_program *p, rbir_type type, double value)
{
    for(uint32_t i = 0; i < p->nconsts; i++)
    {
        const rbir_const *k = &p->consts[i];
        if(k->type != type) continue;
        if((type == RBIR_I16 || type == RBIR_I32) ? k->i == (int32_t)value : memcmp(&k->d, &value, sizeof value) == 0)
            return i;
    }
    if(!GROW(p->consts, p->nconsts, p->cconsts)) return UINT32_MAX;
    rbir_const *k = &p->consts[p->nconsts];
    memset(k, 0, sizeof *k);
    k->type = (uint8_t)type;
    if(type == RBIR_I16 || type == RBIR_I32)
        k->i = (int32_t)value;
    else
        k->d = value;
    return p->nconsts++;
}

/** Copies text into the pool; its offset, or UINT32_MAX. */
static uint32_t pool_add(rbir_program *p, const char *text, size_t len)
{
    while(p->npool + len + 1 > p->cpool)
    {
        uint32_t c = p->cpool ? p->cpool * 2 : 256;
        char    *n = realloc(p->pool, c);
        if(!n) return UINT32_MAX;
        p->pool  = n;
        p->cpool = c;
    }
    uint32_t off = p->npool;
    if(len) memcpy(p->pool + off, text, len);
    p->pool[off + len] = 0;
    p->npool += (uint32_t)len + 1;
    return off;
}

uint32_t rbir_add_string(rbir_program *p, const char *text, size_t len)
{
    for(uint32_t i = 0; i < p->nconsts; i++)
    {
        const rbir_const *k = &p->consts[i];
        if(k->type == RBIR_STR && k->len == len && (len == 0 || memcmp(p->pool + k->off, text, len) == 0)) return i;
    }
    uint32_t off = pool_add(p, text, len);
    if(off == UINT32_MAX || !GROW(p->consts, p->nconsts, p->cconsts)) return UINT32_MAX;
    rbir_const *k = &p->consts[p->nconsts];
    memset(k, 0, sizeof *k);
    k->type = RBIR_STR;
    k->len  = (uint32_t)len;
    k->off  = off;
    return p->nconsts++;
}

uint32_t rbir_add_stmt(rbir_program *p, const rbir_stmt *stmt)
{
    if(!GROW(p->stmts, p->nstmts, p->cstmts)) return UINT32_MAX;
    p->stmts[p->nstmts] = *stmt;
    return p->nstmts++;
}

uint32_t rbir_add_data(rbir_program *p, const char *text, size_t len, bool quoted)
{
    uint32_t off = pool_add(p, text, len);
    if(off == UINT32_MAX || !GROW(p->data, p->ndata, p->cdata)) return UINT32_MAX;
    rbir_data *d = &p->data[p->ndata];
    memset(d, 0, sizeof *d);
    d->off    = off;
    d->len    = (uint32_t)len;
    d->quoted = quoted;
    return p->ndata++;
}

uint32_t rbir_add_bounds(rbir_program *p, const int32_t *bounds, uint32_t n)
{
    uint32_t first = p->nbounds;
    for(uint32_t i = 0; i < n; i++)
    {
        if(!GROW(p->bounds, p->nbounds, p->cbounds)) return UINT32_MAX;
        p->bounds[p->nbounds++] = bounds[i];
    }
    return first;
}

uint32_t rbir_add_utype(rbir_program *p, uint32_t name)
{
    if(!GROW(p->utypes, p->nutypes, p->cutypes)) return UINT32_MAX;
    rbir_utype *u = &p->utypes[p->nutypes];
    memset(u, 0, sizeof *u);
    u->name = name;
    return p->nutypes++;
}

uint32_t rbir_add_element(rbir_utype *u, const rbir_element *e)
{
    rbir_element *n = realloc(u->elements, (size_t)(u->nelements + 1) * sizeof *n);
    if(!n) return UINT32_MAX;
    u->elements               = n;
    u->elements[u->nelements] = *e;
    return u->nelements++;
}

uint32_t rbir_type_size(rbir_type t)
{
    switch(t)
    {
        case RBIR_I16:
            return 2;
        case RBIR_I32:
        case RBIR_F32:
            return 4;
        case RBIR_SNG:
        case RBIR_DBL:
            return 8;
        case RBIR_STR:
            return sizeof(void *) * 2;
        case RBIR_PTR:
        case RBIR_ARR:
            return sizeof(void *);
        default:
            return 0;
    }
}

static const char *const type_names[] = {"void", "i16", "i32", "sng", "dbl", "f32", "str", "fix", "rec", "arr", "ptr"};

const char *rbir_type_name(rbir_type t) { return t < RBIR_TYPE_COUNT ? type_names[t] : "?"; }

#define RBIR_OP_NAME(id, text) text,
static const char *const op_names[] = {RBIR_OP_LIST(RBIR_OP_NAME)};
#undef RBIR_OP_NAME

const char *rbir_op_name(rbir_opcode op) { return op < RBIR_OP_COUNT ? op_names[op] : "?"; }

#define RBIR_RT_NAME(id, text, result, args) text,
static const char *const rt_names[] = {RBIR_RT_LIST(RBIR_RT_NAME)};
#undef RBIR_RT_NAME
#define RBIR_RT_ARGS(id, text, result, args) args,
static const char *const rt_args[] = {RBIR_RT_LIST(RBIR_RT_ARGS)};
#undef RBIR_RT_ARGS

const char *rbir_rt_name(rbir_rt fn) { return fn < RBIR_RT_COUNT ? rt_names[fn] : "?"; }

const char *rbir_rt_args(rbir_rt fn) { return fn < RBIR_RT_COUNT ? rt_args[fn] : ""; }

/* ---- Dump ------------------------------------------------------------------------------------------------------- */

typedef struct
{
    char  *buf;
    size_t size;
    size_t len;
} out;

static void put(out *o, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    size_t room = o->len < o->size ? o->size - o->len : 0;
    int    n    = vsnprintf(room ? o->buf + o->len : NULL, room, fmt, ap);
    va_end(ap);
    if(n > 0) o->len += (size_t)n;
}

static void operand(out *o, int32_t v)
{
    if(v == RBIR_NO_OP)
    {
        put(o, " -");
        return;
    }
    put(o, " %s%s%d", (v & RBIR_INDIRECT) ? "*" : "", (v & RBIR_GLOBAL) ? "g" : "s", v & RBIR_SLOT_MASK);
}

static void insn(out *o, const rbir_program *p, const rbir_insn *i)
{
    put(o, "%s", rbir_op_name((rbir_opcode)i->op));
    switch(i->op)
    {
        case RBIR_STMT:
            put(o, " %d", i->a);
            break;
        case RBIR_MOV:
            put(o, ".%s.%s", rbir_type_name(i->t), rbir_type_name(i->t2));
            operand(o, i->a);
            operand(o, i->b);
            if(i->c) put(o, " %d", i->c);
            break;
        case RBIR_LDK:
        {
            put(o, ".%s", rbir_type_name(i->t));
            operand(o, i->a);
            const rbir_const *k = &p->consts[i->b];
            if(k->type == RBIR_STR)
                put(o, " \"%.*s\"", (int)k->len, p->pool + k->off);
            else if(k->type == RBIR_I16 || k->type == RBIR_I32)
                put(o, " %d", k->i);
            else
                put(o, " %.17g", k->d);
            break;
        }
        case RBIR_ELEM:
        case RBIR_FLD:
        case RBIR_DIM:
            if(i->op == RBIR_DIM && i->t2) put(o, ".redim");
            operand(o, i->a);
            operand(o, i->b);
            if(i->op == RBIR_FLD)
                put(o, " +%d", i->c);
            else
            {
                operand(o, i->c);
                put(o, " x%d", i->x);
            }
            break;
        case RBIR_BIN:
            put(o, ".%d.%s.%s", i->x, rbir_type_name(i->t), rbir_type_name(i->t2));
            operand(o, i->a);
            operand(o, i->b);
            operand(o, i->c);
            break;
        case RBIR_NEG:
        case RBIR_NOT:
        case RBIR_MATH:
            if(i->op == RBIR_MATH) put(o, ".%d", i->x);
            put(o, ".%s.%s", rbir_type_name(i->t), rbir_type_name(i->t2));
            operand(o, i->a);
            operand(o, i->b);
            break;
        case RBIR_JMP:
        case RBIR_GOSUB:
            put(o, " @%d", i->a);
            break;
        case RBIR_RETURN:
            if(i->a != RBIR_NO_OP) put(o, " @%d", i->a);
            break;
        case RBIR_JZ:
        case RBIR_JNZ:
            put(o, ".%s", rbir_type_name(i->t));
            operand(o, i->a);
            put(o, " @%d", i->b);
            break;
        case RBIR_ON:
            put(o, ".%s%s", rbir_type_name(i->t), i->x ? " gosub" : "");
            operand(o, i->a);
            put(o, " %d", i->b);
            break;
        case RBIR_CALL:
            put(o, ".%s p%d %d", rbir_type_name(i->t), i->a, i->b);
            operand(o, i->c);
            break;
        case RBIR_END:
            put(o, " %d", i->x);
            break;
        case RBIR_RT:
            put(o, ".%s %s", rbir_type_name(i->t), rbir_rt_name((rbir_rt)i->b));
            operand(o, i->a);
            put(o, " %d", i->c);
            break;
        case RBIR_ARG:
            put(o, ".%s%s", rbir_type_name(i->t), i->x ? " ref" : "");
            if(i->t == RBIR_VOID)
                put(o, " @%d", i->a);
            else
                operand(o, i->a);
            break;
        case RBIR_ERASE:
            operand(o, i->a);
            break;
        case RBIR_BOUND:
            put(o, ".%s", i->x ? "upper" : "lower");
            operand(o, i->a);
            operand(o, i->b);
            operand(o, i->c);
            break;
        case RBIR_SWAP:
        case RBIR_READ:
            put(o, ".%s", rbir_type_name(i->t));
            operand(o, i->a);
            if(i->op == RBIR_SWAP) operand(o, i->b);
            if(i->c) put(o, " %d", i->c);
            break;
        case RBIR_RESTORE:
            put(o, " %d", i->a);
            break;
        case RBIR_ONERROR:
            if(i->a == RBIR_NO_OP)
                put(o, " 0");
            else
                put(o, " @%d", i->a);
            break;
        case RBIR_RESUME:
            put(o, " %d", i->x);
            if(i->x == RBIR_RESUME_LABEL) put(o, " @%d", i->a);
            break;
        case RBIR_ONEVENT:
        case RBIR_EVENT:
            put(o, ".%s ev%d", rbir_type_name(i->t), i->x);
            operand(o, i->b);
            if(i->op == RBIR_EVENT)
                put(o, " %d", i->c);
            else if(i->a == RBIR_NO_OP)
                put(o, " 0");
            else
                put(o, " @%d", i->a);
            break;
        default:
            break;
    }
    put(o, "\n");
}

size_t rbir_dump(const rbir_program *p, char *buf, size_t size)
{
    out o = {buf, size, 0};
    if(size) buf[0] = 0;
    for(uint32_t g = 0; g < p->nglobals; g++)
        put(&o, "global g%u %s %u\n", g, rbir_type_name((rbir_type)p->globals[g].type), p->globals[g].size);
    for(uint32_t n = 0; n < p->nprocs; n++)
    {
        const rbir_proc *proc = p->procs[n];
        put(&o, "proc p%u kind %u params %u\n", n, proc->kind, proc->nparams);
        for(uint32_t s = 0; s < proc->nslots; s++)
            put(&o, "  slot s%u %s %u\n", s, rbir_type_name((rbir_type)proc->slots[s].type), proc->slots[s].size);
        for(uint32_t i = 0; i < proc->ncode; i++)
        {
            put(&o, "  %u: ", i);
            insn(&o, p, &proc->code[i]);
        }
    }
    if(size && o.len >= size) buf[size - 1] = 0;
    return o.len;
}
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file interp.c
 * @brief RBASIC's interpreter: frames of cells, the instructions, arrays, GOSUB, calls, ON ERROR and events (D323,
 *        D326).
 *
 * Each call of a procedure gets a frame: a cell for each of its slots, and the memory of its fixed-length strings,
 * records and array descriptors, allocated together and never moved while the frame lives, as the string space's
 * blocks name the descriptors that own them. The main module's variables are the global frame. The machine keeps
 * its own stack of frames, not C's, so that it can stop at any statement and run on later.
 *
 * An error with an ON ERROR handler, and an event that is trapped, run their handler in the main module's code while
 * the frames of the procedures it came from stay: from a procedure, a frame that borrows the main module's cells is
 * put on top, which RESUME, or the event's RETURN, takes away again.
 */

#include "interp/internal.h"

#include "common/errors.h"
#include "runtime/format.h"

#include <stdlib.h>
#include <string.h>

/* ---- Frames ----------------------------------------------------------------------------------------------------- */

/** The bytes a slot needs beside its cell: a fixed-length string's, a record's, an array's descriptor. */
static size_t slot_extra(const rbir_slot *s)
{
    if(s->flags & RBIR_SF_PARAM) return 0;
    switch(s->type)
    {
        case RBIR_FIX:
        case RBIR_REC:
            return (s->size + 7) & ~(size_t)7;
        case RBIR_ARR:
            return (sizeof(rbir_array) + 7) & ~(size_t)7;
        default:
            return 0;
    }
}

static int alloc_array(rbi_machine *m, rbir_array *a, const int32_t *bounds, uint32_t nd)
{
    uint64_t count = 1;
    for(uint32_t i = 0; i < nd; i++)
    {
        if(bounds[2 * i] > bounds[2 * i + 1]) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
        count *= (uint64_t)(bounds[2 * i + 1] - bounds[2 * i] + 1);
        if(count > 0x10000000u) return RB_ERR_OUT_OF_MEMORY;
    }
    void *data = calloc((size_t)count ? (size_t)count : 1, a->esize ? a->esize : 1);
    if(!data) return RB_ERR_OUT_OF_MEMORY;
    a->data  = data;
    a->count = (uint32_t)count;
    a->ndims = (uint8_t)nd;
    for(uint32_t i = 0; i < nd; i++)
    {
        a->lower[i] = bounds[2 * i];
        a->upper[i] = bounds[2 * i + 1];
    }
    (void)m;
    return RB_OK;
}

/** Frees an array's strings and zeroes its elements (ERASE of a $STATIC array), or frees it all (dynamic). */
static void clear_array(rbi_machine *m, rbir_array *a, bool release)
{
    if(!a->data) return;
    if(a->etype == RBIR_STR)
        for(uint32_t i = 0; i < a->count; i++) rbrt_str_free(&m->heap, (rbrt_str *)((uint8_t *)a->data + i * a->esize));
    if(release)
    {
        rbi_forget_fields(m, a->data, (uint8_t *)a->data + (size_t)a->count * a->esize);
        rbi_hw_release(m, a->data, (uint8_t *)a->data + (size_t)a->count * a->esize);
        free(a->data);
        a->data  = NULL;
        a->count = 0;
        a->ndims = 0;
    }
    else
        memset(a->data, 0, (size_t)a->count * a->esize);
}

/** Makes the cells of a list of slots, and what their slots own. NULL if out of memory. */
static rbi_cell *make_cells(rbi_machine *m, const rbir_slot *slots, uint32_t n, int *err)
{
    size_t extra = 0;
    for(uint32_t i = 0; i < n; i++) extra += slot_extra(&slots[i]);
    size_t   cells = (size_t)(n ? n : 1) * sizeof(rbi_cell);
    uint8_t *mem   = calloc(1, cells + extra);
    *err           = RB_ERR_OUT_OF_MEMORY;
    if(!mem) return NULL;
    rbi_cell *c    = (rbi_cell *)mem;
    uint8_t  *more = mem + cells;
    for(uint32_t i = 0; i < n; i++)
    {
        const rbir_slot *s = &slots[i];
        size_t           x = slot_extra(s);
        if(!x) continue;
        c[i].p = more;
        more += x;
        if(s->type == RBIR_ARR)
        {
            rbir_array *a = c[i].p;
            a->etype      = s->etype;
            a->esize      = s->size;
            a->dynamic    = !(s->flags & RBIR_SF_STATIC);
            if(s->flags & RBIR_SF_STATIC)
            {
                *err = alloc_array(m, a, m->prog->bounds + s->bounds, s->ndims);
                if(*err) return c;  // the caller frees what was made
            }
        }
    }
    *err = RB_OK;
    return c;
}

/** Frees what a list of cells owns: strings, arrays, and the cells. */
static void free_cells(rbi_machine *m, rbi_cell *c, const rbir_slot *slots, uint32_t n)
{
    if(!c) return;
    size_t extra = 0;
    for(uint32_t i = 0; i < n; i++)
    {
        const rbir_slot *s = &slots[i];
        extra += slot_extra(s);
        if(s->flags & RBIR_SF_PARAM) continue;
        if(s->type == RBIR_STR)
            rbrt_str_free(&m->heap, &c[i].s);
        else if(s->type == RBIR_ARR && c[i].p)
            clear_array(m, c[i].p, true);
    }
    // The variables, records and fixed-length strings the model knew go with them
    rbi_hw_release(m, c, (uint8_t *)(c + (n ? n : 1)) + extra);
    free(c);
}

static void free_frame(rbi_machine *m, rbi_frame *f)
{
    if(f->kind == RBI_FRAME_PROC)
    {
        rbi_forget_fields(m, f->cells, f->cells + f->proc->nslots);
        free_cells(m, f->cells, f->proc->slots, f->proc->nslots);
    }
    free(f);
}

/** Takes the top frame away: a procedure's, or a handler's that borrowed the main module's cells. */
static void pop_frame(rbi_machine *m)
{
    rbi_frame *f = m->frame;
    m->frame     = f->caller;
    m->ngosub    = f->gosub;
    m->depth--;
    if(m->frame) m->stmt = m->frame->stmt;
    free_frame(m, f);
}

/** Puts a frame on top that runs the main module's code with its cells: a handler's, from a procedure. */
static int push_borrowed(rbi_machine *m, uint8_t kind, uint8_t trap, uint32_t ret_pc)
{
    rbi_frame *f = calloc(1, sizeof *f);
    if(!f) return RB_ERR_OUT_OF_MEMORY;
    f->proc   = m->main->proc;
    f->cells  = m->main->cells;
    f->kind   = kind;
    f->trap   = trap;
    f->dst    = RBIR_NO_OP;
    f->ret_pc = ret_pc;
    f->gosub  = m->ngosub;
    f->stmt   = m->stmt;
    f->caller = m->frame;
    m->frame  = f;
    m->depth++;
    return RB_OK;
}

/** Whether the machine runs the main module's code with its cells: the main frame or a handler's. */
static bool in_module(const rbi_machine *m) { return m->frame == m->main || m->frame->kind != RBI_FRAME_PROC; }

/* ---- The machine ------------------------------------------------------------------------------------------------ */

rbi_machine *rbi_new(const rbir_program *prog, const rbi_host *host, size_t string_space)
{
    rbi_machine *m = calloc(1, sizeof *m);
    if(!m) return NULL;
    m->prog = prog;
    if(host) m->host = *host;
    if(!string_space) string_space = RBI_STRING_SPACE;
    m->heap_mem = malloc(string_space);
    if(!m->heap_mem)
    {
        free(m);
        return NULL;
    }
    rbrt_heap_init(&m->heap, m->heap_mem, string_space, RBI_STRING_ORIGIN);
    rbrt_rnd_init(&m->rnd);
    if(rbi_parts_init(m))
    {
        free(m->heap_mem);
        free(m);
        return NULL;
    }
    int err;
    m->globals = make_cells(m, prog->globals, prog->nglobals, &err);
    if(!m->globals || err)
    {
        rbi_free(m);
        return NULL;
    }
    rbi_frame *f = calloc(1, sizeof *f);
    if(!f)
    {
        rbi_free(m);
        return NULL;
    }
    f->proc     = prog->procs[0];
    f->cells    = make_cells(m, f->proc->slots, f->proc->nslots, &err);
    f->dst      = RBIR_NO_OP;
    m->frame    = f;
    m->main     = f;
    m->on_error = RBIR_NO_OP;
    if(!f->cells || err)
    {
        rbi_free(m);
        return NULL;
    }
    return m;
}

void rbi_free(rbi_machine *m)
{
    if(!m) return;
    rbi_parts_end(m);
    while(m->frame)
    {
        rbi_frame *up = m->frame->caller;
        free_frame(m, m->frame);
        m->frame = up;
    }
    free_cells(m, m->globals, m->prog->globals, m->prog->nglobals);
    rbi_parts_free(m);
    free(m->gosub);
    free((void *)m->using.format);
    free(m->heap_mem);
    free(m);
}

int rbi_error(const rbi_machine *m) { return m->error; }

const char *rbi_error_text(int err)
{ return err == RBI_ERR_OUT_OF_STACK ? "Out of stack space" : rb_error_message(err); }

uint32_t rbi_stmt(const rbi_machine *m) { return m->stmt; }

uint32_t rbi_depth(const rbi_machine *m) { return m->depth; }

bool rbi_system(const rbi_machine *m) { return m->system; }

void rbi_break(rbi_machine *m) { m->brk = true; }

rbs_console *rbi_console(rbi_machine *m) { return &m->con; }

void rbi_set_hook(rbi_machine *m, bool (*hook)(void *ctx, uint32_t stmt), void *ctx)
{
    m->hook     = hook;
    m->hook_ctx = ctx;
}

/* ---- Operands --------------------------------------------------------------------------------------------------- */

void *rbi_addr(rbi_machine *m, int32_t op)
{
    rbi_cell *base = (op & RBIR_GLOBAL) ? m->globals : m->frame->cells;
    rbi_cell *c    = &base[op & RBIR_SLOT_MASK];
    return (op & RBIR_INDIRECT) ? c->p : (void *)c;
}

/** The address of a FIX's, REC's or ARR's storage: what its slot holds. */
void *rbi_obj(rbi_machine *m, int32_t op) { return ((rbi_cell *)rbi_addr(m, op))->p; }

rbrt_num rbi_num(rbi_machine *m, int32_t op, rbir_type t)
{
    // Records pack their elements, so values are read byte by byte where they may not be aligned
    const void *a = rbi_addr(m, op);
    switch(t)
    {
        case RBIR_I16:
        {
            int16_t v;
            memcpy(&v, a, sizeof v);
            return rbrt_integer(v);
        }
        case RBIR_I32:
        {
            int32_t v;
            memcpy(&v, a, sizeof v);
            return rbrt_long(v);
        }
        case RBIR_F32:
        {
            float v;
            memcpy(&v, a, sizeof v);
            return rbrt_single(v);
        }
        default:
        {
            double v;
            memcpy(&v, a, sizeof v);
            return t == RBIR_SNG ? rbrt_single(v) : rbrt_double(v);
        }
    }
}

int rbi_set_num(rbi_machine *m, int32_t op, rbir_type t, rbrt_num n)
{
    void    *a = rbi_addr(m, op);
    rbrt_num out;
    int      err;
    switch(t)
    {
        case RBIR_I16:
            err = rbrt_convert(n, RB_INTEGER, &out);
            if(!err) memcpy(a, &out.i, sizeof out.i);
            return err;
        case RBIR_I32:
            err = rbrt_convert(n, RB_LONG, &out);
            if(!err) memcpy(a, &out.l, sizeof out.l);
            return err;
        case RBIR_F32:
        {
            float f;
            err = rbrt_to_single(rbrt_value(n), &f);
            if(!err) memcpy(a, &f, sizeof f);
            return err;
        }
        default:
            err = rbrt_convert(n, t == RBIR_SNG ? RB_SINGLE : RB_DOUBLE, &out);
            if(!err) memcpy(a, &out.d, sizeof out.d);
            return err;
    }
}

static bool is_num(rbir_type t)
{ return t == RBIR_I16 || t == RBIR_I32 || t == RBIR_SNG || t == RBIR_DBL || t == RBIR_F32; }

/** MOV: a value of one storage type into another, converted as QBasic converts it. */
static int mov(rbi_machine *m, const rbir_insn *in)
{
    rbir_type t = (rbir_type)in->t, s = (rbir_type)in->t2;
    if(is_num(t) && is_num(s)) return rbi_set_num(m, in->a, t, rbi_num(m, in->b, s));
    uint32_t dw = (uint32_t)in->c & 0xFFFF, sw = (uint32_t)in->c >> 16;
    switch(t)
    {
        case RBIR_STR:
        {
            rbrt_str *d = rbi_addr(m, in->a);
            if(s == RBIR_FIX) return rbrt_str_set(&m->heap, d, rbi_obj(m, in->b), sw);
            rbrt_str *src = rbi_addr(m, in->b);
            if(in->x)
            {
                rbrt_str_move(&m->heap, d, src);
                return RB_OK;
            }
            return rbrt_str_copy(&m->heap, d, src);
        }
        case RBIR_FIX:
        {
            uint8_t *d = rbi_obj(m, in->a);
            if(s == RBIR_FIX)
            {
                rbrt_str v = rbrt_str_view(rbi_obj(m, in->b), sw);
                rbrt_fixed_assign(d, dw, &v);
            }
            else
                rbrt_fixed_assign(d, dw, rbi_addr(m, in->b));
            return RB_OK;
        }
        case RBIR_REC:
            memmove(rbi_obj(m, in->a), rbi_obj(m, in->b), (size_t)in->c);
            return RB_OK;
        default:
            ((rbi_cell *)rbi_addr(m, in->a))->p = ((rbi_cell *)rbi_addr(m, in->b))->p;
            return RB_OK;
    }
}

static int ldk(rbi_machine *m, const rbir_insn *in)
{
    const rbir_const *k = &m->prog->consts[in->b];
    void             *a = rbi_addr(m, in->a);
    switch((rbir_type)in->t)
    {
        case RBIR_I16:
        {
            int16_t v = (int16_t)k->i;
            memcpy(a, &v, sizeof v);
            break;
        }
        case RBIR_I32:
            memcpy(a, &k->i, sizeof k->i);
            break;
        case RBIR_STR:
            rbrt_str_free(&m->heap, a);
            *(rbrt_str *)a = rbrt_str_view(m->prog->pool + k->off, k->len);
            break;
        default:
            memcpy(a, &k->d, sizeof k->d);
            break;
    }
    return RB_OK;
}

static int elem(rbi_machine *m, const rbir_insn *in)
{
    rbir_array *a = rbi_obj(m, in->b);
    if(!a->data || a->ndims != in->x) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
    uint64_t index = 0, scale = 1;
    for(uint32_t d = 0; d < in->x; d++)
    {
        int32_t i = *(int16_t *)rbi_addr(m, in->c + (int32_t)d);
        if(i < a->lower[d] || i > a->upper[d]) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
        index += (uint64_t)(i - a->lower[d]) * scale;
        scale *= (uint64_t)(a->upper[d] - a->lower[d] + 1);
    }
    ((rbi_cell *)rbi_addr(m, in->a))->p = (uint8_t *)a->data + index * a->esize;
    return RB_OK;
}

static int dim(rbi_machine *m, const rbir_insn *in)
{
    rbir_array *a = rbi_obj(m, in->a);
    if(a->data)
    {
        if(!in->t2 || !a->dynamic) return RB_ERR_DUPLICATE_DEFINITION;
        clear_array(m, a, true);
    }
    int32_t bounds[2 * RBIR_MAX_DIMS];
    for(uint32_t i = 0; i < 2u * in->x; i++) bounds[i] = *(int16_t *)rbi_addr(m, in->c + (int32_t)i);
    return alloc_array(m, a, bounds, in->x);
}

static int swap(rbi_machine *m, const rbir_insn *in)
{
    switch((rbir_type)in->t)
    {
        case RBIR_STR:
        {
            rbrt_str  tmp = {0};
            rbrt_str *x = rbi_addr(m, in->a), *y = rbi_addr(m, in->b);
            rbrt_str_move(&m->heap, &tmp, x);
            rbrt_str_move(&m->heap, x, y);
            rbrt_str_move(&m->heap, y, &tmp);
            return RB_OK;
        }
        case RBIR_FIX:
        case RBIR_REC:
        {
            uint8_t *x = rbi_obj(m, in->a), *y = rbi_obj(m, in->b);
            for(int32_t i = 0; i < in->c; i++)
            {
                uint8_t t = x[i];
                x[i]      = y[i];
                y[i]      = t;
            }
            return RB_OK;
        }
        default:
        {
            uint8_t *x = rbi_addr(m, in->a), *y = rbi_addr(m, in->b);
            size_t   n = rbir_type_size((rbir_type)in->t);
            uint8_t  t[8];
            memcpy(t, x, n);
            memcpy(x, y, n);
            memcpy(y, t, n);
            return RB_OK;
        }
    }
}

static int read_data(rbi_machine *m, const rbir_insn *in)
{
    if(m->data >= m->prog->ndata) return RB_ERR_OUT_OF_DATA;
    const rbir_data *d    = &m->prog->data[m->data++];
    const uint8_t   *text = (const uint8_t *)m->prog->pool + d->off;
    rbir_type        t    = (rbir_type)in->t;
    if(t == RBIR_STR) return rbrt_str_set(&m->heap, rbi_addr(m, in->a), text, d->len);
    if(t == RBIR_FIX)
    {
        rbrt_str v = rbrt_str_view(text, d->len);
        rbrt_fixed_assign(rbi_obj(m, in->a), (size_t)in->c, &v);
        return RB_OK;
    }
    if(d->quoted) return RB_ERR_SYNTAX;
    if(d->len == 0) return rbi_set_num(m, in->a, t, rbrt_integer(0));
    rbrt_num n;
    rb_type  bt  = t == RBIR_I16 ? RB_INTEGER : t == RBIR_I32 ? RB_LONG : t == RBIR_DBL ? RB_DOUBLE : RB_SINGLE;
    int      err = rbrt_input_number(text, d->len, bt, &n);
    if(err == RBRT_REDO) return RB_ERR_SYNTAX;
    if(err) return err;
    return rbi_set_num(m, in->a, t, n);
}

/* ---- Calls ------------------------------------------------------------------------------------------------------ */

static int call(rbi_machine *m, const rbir_insn *in, uint32_t pc)
{
    if(m->depth >= RBI_MAX_DEPTH) return RBI_ERR_OUT_OF_STACK;
    const rbir_proc *proc = m->prog->procs[in->a];
    rbi_frame       *f    = calloc(1, sizeof *f);
    if(!f) return RB_ERR_OUT_OF_MEMORY;
    int err;
    f->proc  = proc;
    f->cells = make_cells(m, proc->slots, proc->nslots, &err);
    if(!f->cells || err)
    {
        if(f->cells) free_cells(m, f->cells, proc->slots, proc->nslots);
        free(f);
        return err ? err : RB_ERR_OUT_OF_MEMORY;
    }
    for(int32_t i = 0; i < in->b; i++)
    {
        const rbir_insn *arg = &m->frame->proc->code[pc + 1 + (uint32_t)i];
        rbir_type        t   = (rbir_type)arg->t;
        f->cells[i].p = (t == RBIR_FIX || t == RBIR_REC || t == RBIR_ARR) ? rbi_obj(m, arg->a) : rbi_addr(m, arg->a);
    }
    f->dst      = in->c;
    f->dst_type = in->t;
    f->ret_pc   = pc + 1 + (uint32_t)in->b;
    f->gosub    = m->ngosub;
    f->stmt     = m->stmt;
    f->caller   = m->frame;
    m->frame    = f;
    m->depth++;
    return RB_OK;
}

/** Returns from a procedure: its result to the caller's slot, its frame freed. */
static int ret(rbi_machine *m)
{
    rbi_frame       *f    = m->frame;
    const rbir_proc *proc = f->proc;
    int              err  = RB_OK;
    m->frame              = f->caller;
    m->depth--;
    m->ngosub = f->gosub;
    m->stmt   = m->frame->stmt;
    if(f->dst != RBIR_NO_OP && proc->result != UINT32_MAX)
    {
        rbi_cell *r = &f->cells[proc->result];
        if(proc->rtype == RBIR_STR)
            rbrt_str_move(&m->heap, rbi_addr(m, f->dst), &r->s);
        else
        {
            rbrt_num n;
            switch(proc->rtype)
            {
                case RBIR_I16:
                    n = rbrt_integer(r->i);
                    break;
                case RBIR_I32:
                    n = rbrt_long(r->l);
                    break;
                case RBIR_F32:
                    n = rbrt_single(r->f);
                    break;
                default:
                    n = rbrt_double(r->d);
                    break;
            }
            err = rbi_set_num(m, f->dst, (rbir_type)f->dst_type, n);
        }
    }
    m->pc = f->ret_pc;
    free_frame(m, f);
    return err;
}

static int push_gosub(rbi_machine *m, uint32_t pc, uint8_t trap)
{
    if(m->ngosub == m->cgosub)
    {
        uint32_t cap = m->cgosub ? m->cgosub * 2 : 16;
        if(cap > 65536) return RBI_ERR_OUT_OF_STACK;
        rbi_gosub *n = realloc(m->gosub, cap * sizeof *n);
        if(!n) return RB_ERR_OUT_OF_MEMORY;
        m->gosub  = n;
        m->cgosub = cap;
    }
    m->gosub[m->ngosub].pc     = pc;
    m->gosub[m->ngosub++].trap = trap;
    return RB_OK;
}

/* ---- The loop --------------------------------------------------------------------------------------------------- */

/** The end of the program: its files closed and its music stopped, as QBasic does when a program ends. */
static rbi_status finish(rbi_machine *m, rbi_status status)
{
    m->done        = true;
    m->done_status = status;
    rbi_parts_end(m);
    return status;
}

static rbi_status fail(rbi_machine *m, int err)
{
    m->error = err;
    return finish(m, RBI_ERROR);
}

/** An error the ON ERROR handler takes: the statement noted, the handler run in the module's code. */
static bool take_error(rbi_machine *m, int err, uint32_t pc)
{
    if(m->on_error == RBIR_NO_OP || m->in_handler) return false;
    m->err       = err;
    m->erl       = m->prog->stmts[m->stmt].erl;
    m->err_stmt  = m->stmt;
    m->err_frame = m->frame;
    m->err_gosub = m->ngosub;
    if(!in_module(m) && push_borrowed(m, RBI_FRAME_ERROR, 0, pc)) return false;
    m->in_handler = true;
    m->pc         = (uint32_t)m->on_error;
    return true;
}

/** RESUME: back to the frame that failed (or the module's, for a label), the handler done. */
static int resume(rbi_machine *m, const rbir_insn *in)
{
    if(!m->in_handler) return RB_ERR_RESUME_WITHOUT_ERROR;
    rbi_frame *target = in->x == RBIR_RESUME_LABEL ? m->main : m->err_frame;
    while(m->frame != target && m->frame->caller) pop_frame(m);
    if(m->frame == m->err_frame) m->ngosub = m->err_gosub;
    m->in_handler = false;
    m->err        = 0;
    if(in->x == RBIR_RESUME_LABEL)
    {
        m->pc = (uint32_t)in->a;
        return RB_OK;
    }
    const rbir_stmt *st = &m->prog->stmts[m->err_stmt];
    m->stmt             = m->err_stmt;
    m->frame->stmt      = m->err_stmt;
    m->pc               = in->x == RBIR_RESUME_NEXT ? st->next : st->insn;
    return RB_OK;
}

/** A trapped event: a GOSUB of its handler, coming back to the statement at @p pc, the event held until then. */
static int take_event(rbi_machine *m, int trap, uint32_t pc)
{
    rbi_trap *t = &m->traps[trap];
    int       err;
    if(in_module(m))
        err = push_gosub(m, pc, (uint8_t)(trap + 1));
    else
        err = push_borrowed(m, RBI_FRAME_EVENT, (uint8_t)trap, pc);
    if(err) return err;
    t->pending = false;
    t->held    = true;
    m->pc      = (uint32_t)t->handler;
    return RB_OK;
}

/** RETURN: from a GOSUB, an event's handler, or an event's handler run from a procedure. */
static int return_gosub(rbi_machine *m, const rbir_insn *in)
{
    if(m->ngosub <= m->frame->gosub)
    {
        if(m->frame->kind != RBI_FRAME_EVENT) return RB_ERR_RETURN_WITHOUT_GOSUB;
        rbi_frame *f           = m->frame;
        m->traps[f->trap].held = false;
        if(in->a != RBIR_NO_OP)
        {
            // RETURN label from an event's handler: on in the module's code, the procedures left as they were
            f->kind = RBI_FRAME_ERROR;
            m->pc   = (uint32_t)in->a;
            return RB_OK;
        }
        m->pc       = f->ret_pc;
        m->returned = true;
        pop_frame(m);
        return RB_OK;
    }
    rbi_gosub g = m->gosub[--m->ngosub];
    if(g.trap)
    {
        m->traps[g.trap - 1].held = false;
        m->returned               = in->a == RBIR_NO_OP;
    }
    m->pc = in->a != RBIR_NO_OP ? (uint32_t)in->a : g.pc;
    return RB_OK;
}

/** Whether a runtime function draws, after which QBasic leaves the VGA's graphics controller as it draws (D327). */
static bool graphics_rt(int32_t fn)
{
    switch(fn)
    {
        case RBIR_RT_CLS:
        case RBIR_RT_PSET:
        case RBIR_RT_LINE:
        case RBIR_RT_CIRCLE:
        case RBIR_RT_PAINT:
        case RBIR_RT_VIEW:
        case RBIR_RT_GGET:
        case RBIR_RT_GPUT:
        case RBIR_RT_DRAW:
        case RBIR_RT_PCOPY:
            return true;
        default:
            return false;
    }
}

rbi_status rbi_run(rbi_machine *m, uint64_t steps)
{
    if(m->done) return m->done_status;
    uint64_t budget = steps;
    for(;;)
    {
        const rbir_insn *code = m->frame->proc->code;
        uint32_t         pc   = m->pc;
        const rbir_insn *in   = &code[pc];
        int              err  = RB_OK;
        m->pc                 = pc + 1;
        switch((rbir_opcode)in->op)
        {
            case RBIR_NOP:
                break;
            case RBIR_STMT:
                m->stmt        = (uint32_t)in->a;
                m->frame->stmt = m->stmt;
                if(m->resume_mark)
                    m->resume_mark = false;
                else
                {
                    if(steps && budget-- == 0)
                    {
                        m->pc          = pc;
                        m->resume_mark = false;
                        return RBI_STEPS;
                    }
                    if(m->brk || (m->hook && m->hook(m->hook_ctx, m->stmt)))
                    {
                        m->brk         = false;
                        m->pc          = pc;
                        m->resume_mark = true;
                        return RBI_BREAK;
                    }
                }
                if(m->trapping || m->snd.playing || m->snd.count)
                {
                    int trap = rbi_poll(m);
                    if(trap >= 0 && !m->returned) err = take_event(m, trap, pc);
                }
                m->returned = false;
                break;
            case RBIR_MOV:
                err = mov(m, in);
                break;
            case RBIR_LDK:
                err = ldk(m, in);
                break;
            case RBIR_ELEM:
                err = elem(m, in);
                break;
            case RBIR_FLD:
                ((rbi_cell *)rbi_addr(m, in->a))->p = (uint8_t *)rbi_obj(m, in->b) + in->c;
                break;
            case RBIR_BIN:
                if(in->t == RBIR_STR)
                {
                    rbrt_str *x = rbi_addr(m, in->b), *y = rbi_addr(m, in->c);
                    if(in->x == RBRT_ADD)
                    {
                        err = rbrt_concat(&m->heap, rbi_addr(m, in->a), x, y);
                        break;
                    }
                    int  cmp                       = rbrt_str_compare(x, y);
                    bool t                         = in->x == RBRT_EQ   ? cmp == 0
                                                     : in->x == RBRT_NE ? cmp != 0
                                                     : in->x == RBRT_LT ? cmp < 0
                                                     : in->x == RBRT_LE ? cmp <= 0
                                                     : in->x == RBRT_GT ? cmp > 0
                                                                        : cmp >= 0;
                    *(int16_t *)rbi_addr(m, in->a) = t ? -1 : 0;
                }
                else
                {
                    rbrt_num r;
                    err = rbrt_binary((rbrt_op)in->x, rbi_num(m, in->b, (rbir_type)in->t),
                                      rbi_num(m, in->c, (rbir_type)in->t), &r);
                    if(!err) err = rbi_set_num(m, in->a, (rbir_type)in->t2, r);
                }
                break;
            case RBIR_NEG:
            case RBIR_NOT:
            case RBIR_MATH:
            {
                rbrt_num a = rbi_num(m, in->b, (rbir_type)in->t), r;
                err        = in->op == RBIR_NEG   ? rbrt_negate(a, &r)
                             : in->op == RBIR_NOT ? rbrt_not(a, &r)
                                                  : rbrt_math((rbrt_fn)in->x, a, &r);
                if(!err) err = rbi_set_num(m, in->a, (rbir_type)in->t2, r);
                break;
            }
            case RBIR_JMP:
                m->pc = (uint32_t)in->a;
                break;
            case RBIR_JZ:
            case RBIR_JNZ:
            {
                bool zero = rbrt_value(rbi_num(m, in->a, (rbir_type)in->t)) == 0;
                if(zero == (in->op == RBIR_JZ)) m->pc = (uint32_t)in->b;
                break;
            }
            case RBIR_GOSUB:
                err = push_gosub(m, m->pc, 0);
                if(!err) m->pc = (uint32_t)in->a;
                break;
            case RBIR_RETURN:
                err = return_gosub(m, in);
                break;
            case RBIR_ON:
            {
                int16_t v = *(int16_t *)rbi_addr(m, in->a);
                m->pc     = pc + 1 + (uint32_t)in->b;
                if(v < 0 || v > 255)
                {
                    err = RB_ERR_ILLEGAL_FUNCTION_CALL;
                    break;
                }
                if(v == 0 || v > in->b) break;
                if(in->x) err = push_gosub(m, m->pc, 0);
                if(!err) m->pc = (uint32_t)code[pc + (uint32_t)v].a;
                break;
            }
            case RBIR_CALL:
                err = call(m, in, pc);
                if(!err) m->pc = 0;
                break;
            case RBIR_RET:
                err = ret(m);
                break;
            case RBIR_END:
                if(in->x == RBIR_END_STOP) return RBI_STOP;  // STOP can be continued: the machine stays where it is
                if(in->x == RBIR_END_MODULE && m->in_handler)
                {
                    m->pc = pc;
                    return fail(m, RB_ERR_NO_RESUME);
                }
                m->system = in->x == RBIR_END_SYSTEM;
                // QBasic's background music goes on after END, while "Press any key to continue" waits
                if(!m->system) rbi_music_finish(m);
                return finish(m, RBI_END);
            case RBIR_RT:
                err   = rbi_runtime(m, in, pc);
                m->pc = pc + 1 + (uint32_t)in->c;
                if(graphics_rt(in->b)) rbhw_graphics_used(m->hw);
                break;
            case RBIR_ARG:
                break;
            case RBIR_DIM:
                err = dim(m, in);
                break;
            case RBIR_ERASE:
            {
                rbir_array *a = rbi_obj(m, in->a);
                clear_array(m, a, a->dynamic);
                break;
            }
            case RBIR_BOUND:
            {
                rbir_array *a = rbi_obj(m, in->b);
                int16_t     d = *(int16_t *)rbi_addr(m, in->c);
                if(!a->data || d < 1 || d > a->ndims)
                {
                    err = RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
                    break;
                }
                *(int16_t *)rbi_addr(m, in->a) = (int16_t)(in->x ? a->upper[d - 1] : a->lower[d - 1]);
                break;
            }
            case RBIR_SWAP:
                err = swap(m, in);
                break;
            case RBIR_READ:
                err = read_data(m, in);
                break;
            case RBIR_RESTORE:
                m->data = (uint32_t)in->a;
                break;
            case RBIR_ONERROR:
                if(in->a == RBIR_NO_OP && m->in_handler)
                {
                    // ON ERROR GOTO 0 in the handler stops the program with its error, at this statement
                    m->pc = pc;
                    return fail(m, m->err);
                }
                m->on_error = in->a;
                break;
            case RBIR_RESUME:
                err = resume(m, in);
                break;
            case RBIR_ONEVENT:
                err = rbi_on_event(m, in);
                break;
            case RBIR_EVENT:
                err = rbi_event(m, in);
                break;
            default:
                err = RB_ERR_INTERNAL;
                break;
        }
        if(err)
        {
            m->pc = pc;
            if(take_error(m, err, pc)) continue;
            return fail(m, err);
        }
    }
}
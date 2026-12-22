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

#include <math.h>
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
    m->far_bytes += rbi_far_size(a);
    a->ndims = (uint8_t)nd;
    for(uint32_t i = 0; i < nd; i++)
    {
        a->lower[i] = bounds[2 * i];
        a->upper[i] = bounds[2 * i + 1];
    }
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
        m->far_bytes -= rbi_far_size(a);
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

/** A frame, from those kept or new, zeroed. NULL if out of memory. */
static rbi_frame *new_frame(rbi_machine *m)
{
    rbi_frame *f = m->spare_frames;
    if(!f) return calloc(1, sizeof *f);
    m->spare_frames = f->caller;
    m->nspare_frames--;
    memset(f, 0, sizeof *f);
    return f;
}

static void free_frame(rbi_machine *m, rbi_frame *f)
{
    if(f->kind == RBI_FRAME_PROC)
    {
        rbi_forget_fields(m, f->cells, f->cells + f->proc->nslots);
        size_t plain = m->plain ? m->plain[f->index] : 0;
        if(plain && !m->spare_cells[f->index])
        {
            // Nothing in the cells to free: they are kept for the procedure's next call
            rbi_hw_release(m, f->cells, (uint8_t *)f->cells + plain);
            m->spare_cells[f->index] = f->cells;
        }
        else
            free_cells(m, f->cells, f->proc->slots, f->proc->nslots);
    }
    if(m->nspare_frames < 64)
    {
        f->caller       = m->spare_frames;
        m->spare_frames = f;
        m->nspare_frames++;
    }
    else
        free(f);
}

/** The bytes of a procedure's cells when none of its slots owns anything (a string, a record, an array), else 0. */
static size_t plain_bytes(const rbir_proc *p)
{
    for(uint32_t i = 0; i < p->nslots; i++)
    {
        const rbir_slot *s = &p->slots[i];
        if(s->flags & RBIR_SF_PARAM) continue;
        if(s->type == RBIR_STR || s->type == RBIR_FIX || s->type == RBIR_REC || s->type == RBIR_ARR) return 0;
    }
    return (size_t)(p->nslots ? p->nslots : 1) * sizeof(rbi_cell);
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
    rbi_frame *f = new_frame(m);
    if(!f) return RB_ERR_OUT_OF_MEMORY;
    f->proc   = m->main->proc;
    f->forms  = m->main->forms;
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

/* ---- CLEAR, RUN and CHAIN -------------------------------------------------------------------------------------- */

/** Empties a list of cells in place, as CLEAR does: numbers 0, strings empty, fixed-length strings and records of
 *  zero bytes, $STATIC arrays of zeros, dynamic arrays erased. */
static void reset_cells(rbi_machine *m, rbi_cell *c, const rbir_slot *slots, uint32_t n)
{
    for(uint32_t i = 0; i < n; i++)
    {
        const rbir_slot *s = &slots[i];
        if(s->flags & RBIR_SF_PARAM) continue;
        switch((rbir_type)s->type)
        {
            case RBIR_STR:
                rbrt_str_free(&m->heap, &c[i].s);
                break;
            case RBIR_FIX:
            case RBIR_REC:
                memset(c[i].p, 0, s->size);
                break;
            case RBIR_ARR:
            {
                rbir_array *a = c[i].p;
                if(a->data) clear_array(m, a, a->dynamic);
                break;
            }
            default:
                memset(&c[i], 0, sizeof c[i]);
                break;
        }
    }
}

/** What QBasic forgets with the variables: the traps, ON ERROR's handler, the names VARPTR$ gave. */
static void forget_state(rbi_machine *m)
{
    for(int i = 0; i < RBI_TRAPS; i++) m->traps[i] = (rbi_trap){.handler = RBIR_NO_OP};
    m->trapping   = false;
    m->returned   = false;
    m->on_error   = RBIR_NO_OP;
    m->in_handler = false;
    m->err        = 0;
    m->erl        = 0;
    m->nrefs      = 0;
    m->using_to   = 0;
}

void rbi_clear(rbi_machine *m, bool close_files)
{
    if(close_files) rbio_close_all(&m->io);
    reset_cells(m, m->globals, m->prog->globals, m->prog->nglobals);
    reset_cells(m, m->main->cells, m->main->proc->slots, m->main->proc->nslots);
    forget_state(m);
}

/** A value of a COMMON variable, kept while CHAIN changes the program. */
typedef struct
{
    const rbir_slot *slot;
    rbi_cell         cell;
    void            *bytes;  ///< A fixed-length string's or a record's, from malloc()
    rbir_array       array;
} common_value;

/** Takes the values of the old program's COMMON variables out of its cells, for the new program's. */
static common_value *take_common(rbi_machine *m)
{
    const rbir_program *p = m->prog;
    common_value       *v = calloc(p->ncommon ? p->ncommon : 1, sizeof *v);
    if(!v) return NULL;
    for(uint32_t i = 0; i < p->ncommon; i++)
    {
        const rbir_slot *s = &p->globals[p->common[i]];
        rbi_cell        *c = &m->globals[p->common[i]];
        v[i].slot          = s;
        switch((rbir_type)s->type)
        {
            case RBIR_STR:
                rbrt_str_move(&m->heap, &v[i].cell.s, &c->s);
                break;
            case RBIR_FIX:
            case RBIR_REC:
                v[i].bytes = malloc(s->size ? s->size : 1);
                if(v[i].bytes) memcpy(v[i].bytes, c->p, s->size);
                break;
            case RBIR_ARR:
            {
                // The array goes over whole: its elements and its bounds
                rbir_array *a = c->p;
                v[i].array    = *a;
                a->data       = NULL;
                a->count      = 0;
                a->ndims      = 0;
                break;
            }
            default:
                v[i].cell = *c;
                break;
        }
    }
    return v;
}

/** Gives the new program's COMMON variables the old one's values, by their places, where their types agree. */
static void give_common(rbi_machine *m, common_value *v, uint32_t n)
{
    const rbir_program *p = m->prog;
    for(uint32_t i = 0; i < n; i++)
    {
        const rbir_slot *old = v[i].slot;
        if(i >= p->ncommon) break;
        const rbir_slot *s    = &p->globals[p->common[i]];
        rbi_cell        *c    = &m->globals[p->common[i]];
        bool             same = s->type == old->type && s->size == old->size && s->etype == old->etype;
        if(!same) continue;
        switch((rbir_type)s->type)
        {
            case RBIR_STR:
                rbrt_str_move(&m->heap, &c->s, &v[i].cell.s);
                break;
            case RBIR_FIX:
            case RBIR_REC:
                if(v[i].bytes) memcpy(c->p, v[i].bytes, s->size);
                break;
            case RBIR_ARR:
            {
                rbir_array *a = c->p;
                if(a->data) clear_array(m, a, true);
                uint8_t dynamic = a->dynamic;
                *a              = v[i].array;
                a->dynamic      = dynamic;
                v[i].array.data = NULL;
                break;
            }
            default:
                *c = v[i].cell;
                break;
        }
    }
}

/** Frees what give_common() did not hand on. */
static void free_common(rbi_machine *m, common_value *v, uint32_t n)
{
    for(uint32_t i = 0; i < n; i++)
    {
        if(v[i].slot->type == RBIR_STR) rbrt_str_free(&m->heap, &v[i].cell.s);
        if(v[i].array.data) clear_array(m, &v[i].array, true);
        free(v[i].bytes);
    }
    free(v);
}

/** Makes the machine's tables for its program: the fast forms and the procedures' plain cells. */
static int program_tables(rbi_machine *m)
{
    const rbir_program *prog = m->prog;
    m->forms                 = rbi_fast_forms(prog);
    m->plain                 = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *m->plain);
    m->spare_cells           = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *m->spare_cells);
    if(!m->forms || !m->plain || !m->spare_cells) return RB_ERR_OUT_OF_MEMORY;
    for(uint32_t p = 1; p < prog->nprocs; p++) m->plain[p] = plain_bytes(prog->procs[p]);
    return RB_OK;
}

static void free_program_tables(rbi_machine *m)
{
    for(uint32_t p = 0; p < m->prog->nprocs; p++)
        if(m->spare_cells) free(m->spare_cells[p]);
    rbi_fast_free(m->forms, m->prog->nprocs);
    free(m->plain);
    free(m->spare_cells);
    m->forms       = NULL;
    m->plain       = NULL;
    m->spare_cells = NULL;
}

int rbi_chain(rbi_machine *m, bool *swapped)
{
    const rbir_program *next = NULL;
    *swapped                 = false;
    if(!m->host.load) return RB_ERR_ADVANCED_FEATURE;
    int err = m->host.load(m->host.load_ctx, m->chain_name, &next);
    if(err) return err;
    if(!next) return RB_ERR_FILE_NOT_FOUND;
    // From here the old program is gone: its frames, its cells, and its variables but COMMON's
    while(m->frame != m->main) pop_frame(m);
    m->ngosub         = 0;
    uint32_t      n   = m->chain_keep ? m->prog->ncommon : 0;
    common_value *val = n ? take_common(m) : NULL;
    if(n && !val) return RB_ERR_OUT_OF_MEMORY;
    *swapped = true;
    if(!m->chain_keep) rbio_close_all(&m->io);
    rbi_forget_fields(m, m->globals, m->globals + m->prog->nglobals);
    free_cells(m, m->main->cells, m->main->proc->slots, m->main->proc->nslots);
    free_cells(m, m->globals, m->prog->globals, m->prog->nglobals);
    m->main->cells = NULL;
    m->globals     = NULL;
    free_program_tables(m);
    forget_state(m);
    m->prog = next;
    err     = program_tables(m);
    if(!err) m->globals = make_cells(m, next->globals, next->nglobals, &err);
    if(!err && m->globals)
    {
        m->main->proc  = next->procs[0];
        m->main->forms = m->forms[0];
        m->main->index = 0;
        m->main->cells = make_cells(m, next->procs[0]->slots, next->procs[0]->nslots, &err);
    }
    if(!err && (!m->globals || !m->main->cells)) err = RB_ERR_OUT_OF_MEMORY;
    if(val)
    {
        if(!err) give_common(m, val, n);
        free_common(m, val, n);
    }
    m->data = 0;
    m->pc   = 0;
    m->stmt = 0;
    return err;
}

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
    m->forms       = rbi_fast_forms(prog);
    m->plain       = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *m->plain);
    m->spare_cells = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *m->spare_cells);
    if(!m->forms || !m->plain || !m->spare_cells)
    {
        rbi_fast_free(m->forms, prog->nprocs);
        free(m->plain);
        free(m->spare_cells);
        free(m->heap_mem);
        free(m);
        return NULL;
    }
    for(uint32_t p = 1; p < prog->nprocs; p++) m->plain[p] = plain_bytes(prog->procs[p]);
    rbrt_rnd_init(&m->rnd);
    if(rbi_parts_init(m))
    {
        rbi_fast_free(m->forms, prog->nprocs);
        free(m->plain);
        free(m->spare_cells);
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
    f->forms    = m->forms[0];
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
    free(m->chain_name);
    free((void *)m->using.format);
    free(m->heap_mem);
    for(uint32_t p = 0; p < m->prog->nprocs; p++) free(m->spare_cells[p]);
    while(m->spare_frames)
    {
        rbi_frame *f    = m->spare_frames;
        m->spare_frames = f->caller;
        free(f);
    }
    rbi_fast_free(m->forms, m->prog->nprocs);
    free(m->plain);
    free(m->spare_cells);
    free(m);
}

int rbi_error(const rbi_machine *m) { return m->error; }

const char *rbi_error_text(int err)
{
    if(err == RBI_ERR_OUT_OF_STACK) return "Out of stack space";
    if(err == RBI_ERR_STRING_SPACE_CORRUPT) return "String space corrupt";
    return rb_error_message(err);
}

uint32_t rbi_stmt(const rbi_machine *m) { return m->stmt; }

uint32_t rbi_depth(const rbi_machine *m) { return m->depth; }

bool rbi_system(const rbi_machine *m) { return m->system; }

void rbi_break(rbi_machine *m) { m->brk = true; }

rbs_console *rbi_console(rbi_machine *m) { return &m->con; }

const rbir_program *rbi_program(const rbi_machine *m) { return m->prog; }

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
    rbi_frame       *f    = new_frame(m);
    if(!f) return RB_ERR_OUT_OF_MEMORY;
    int err  = RB_OK;
    f->proc  = proc;
    f->forms = m->forms[in->a];
    f->index = (uint32_t)in->a;
    if(m->spare_cells[in->a])
    {
        f->cells = m->spare_cells[in->a];
        memset(f->cells, 0, m->plain[in->a]);
        m->spare_cells[in->a] = NULL;
    }
    else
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
    // An Immediate window's line fails alone: the stopped program goes on after it (D336).
    if(m->immediate) return RBI_ERROR;
    return finish(m, RBI_ERROR);
}

/** An error the ON ERROR handler takes: the statement noted, the handler run in the module's code. */
static bool take_error(rbi_machine *m, int err, uint32_t pc)
{
    if(m->on_error == RBIR_NO_OP || m->in_handler || m->immediate || err == RBI_ERR_STRING_SPACE_CORRUPT) return false;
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

/* The fast forms' operands: a slot's cell, the storage an operand names, and the values in it. */
#define SLOT(op) (((op) & RBIR_GLOBAL ? globals : cells) + ((op) & RBIR_SLOT_MASK))
#define ADDR(op) ((op) & RBIR_INDIRECT ? SLOT(op)->p : (void *)SLOT(op))
#define OBJ(op)  (((rbi_cell *)ADDR(op))->p)
#define GET(T, v, op) \
    T v;              \
    memcpy(&v, ADDR(op), sizeof v)
#define PUT(T, op, x)                     \
    do                                    \
    {                                     \
        T v_ = (T)(x);                    \
        memcpy(ADDR(op), &v_, sizeof v_); \
    } while(0)

/** An INTEGER's or a LONG's result: Overflow beyond its type, as rbrt_binary gives. */
#define INT_RESULT(T, lo, hi, op, x) \
    do                               \
    {                                \
        long long r_ = (x);          \
        if(r_ < (lo) || r_ > (hi))   \
        {                            \
            err = RB_ERR_OVERFLOW;   \
            goto failed;             \
        }                            \
        PUT(T, op, r_);              \
    } while(0)

/** + - * / of SINGLEs and DOUBLEs being computed, as rbrt_binary's: Overflow, Division by zero, no negative zero. */
static inline int float_op(int f, double a, double b, double *out)
{
    double r;
    switch(f)
    {
        case RBI_F_ADDD:
            r = a + b;
            break;
        case RBI_F_SUBD:
            r = a - b;
            break;
        case RBI_F_MULD:
            r = a * b;
            break;
        default:
            if(b == 0) return a == 0 || isnan(a) ? RB_ERR_OVERFLOW : RB_ERR_DIVISION_BY_ZERO;
            r = a / b;
            break;
    }
    if(!isfinite(r))
    {
        if(isnan(r) && !isnan(a) && !isnan(b)) return RB_ERR_OVERFLOW;
        if(isinf(r) && isfinite(a) && isfinite(b)) return RB_ERR_OVERFLOW;
    }
    *out = r == 0 ? 0.0 : r;
    return RB_OK;
}

rbi_status rbi_run(rbi_machine *m, uint64_t steps)
{
    if(m->done) return m->done_status;
    uint64_t        budget  = steps;
    rbi_cell *const globals = m->globals;
    for(;;)
    {
        // The frame's code and cells, until an instruction of the general path changes the frame
        const rbir_insn *code  = m->frame->proc->code;
        const uint8_t   *forms = m->frame->forms;
        rbi_cell        *cells = m->frame->cells;
        uint32_t         pc    = m->pc;
        const rbir_insn *in;
        int              err = RB_OK;
        for(;;)
        {
            in = &code[pc];
            switch(forms[pc])
            {
                case RBI_F_NOP:
                    pc++;
                    continue;
                case RBI_F_STMT:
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
                    if(m->hw_polls && ++m->hw_ticks >= 256)
                    {
                        // The joystick's and the mouse's buttons, now and then, for STRIG and INT 33h's counts
                        m->hw_ticks = 0;
                        rbhw_poll(m->hw);
                    }
                    if(m->trapping || m->snd.playing || m->snd.count)
                    {
                        m->pc    = pc + 1;
                        int trap = rbi_poll(m);
                        if(trap >= 0 && !m->returned)
                        {
                            m->returned = false;
                            err         = take_event(m, trap, pc);
                            if(err) goto failed;
                            goto reload;
                        }
                    }
                    m->returned = false;
                    pc++;
                    continue;
                case RBI_F_JMP:
                    pc = (uint32_t)in->a;
                    continue;
                case RBI_F_JZ16:
                {
                    GET(int16_t, v, in->a);
                    pc = v == 0 ? (uint32_t)in->b : pc + 1;
                    continue;
                }
                case RBI_F_JNZ16:
                {
                    GET(int16_t, v, in->a);
                    pc = v != 0 ? (uint32_t)in->b : pc + 1;
                    continue;
                }
                case RBI_F_LDK2:
                    PUT(int16_t, in->a, m->prog->consts[in->b].i);
                    pc++;
                    continue;
                case RBI_F_LDK4:
                    PUT(int32_t, in->a, m->prog->consts[in->b].i);
                    pc++;
                    continue;
                case RBI_F_LDK8:
                    PUT(double, in->a, m->prog->consts[in->b].d);
                    pc++;
                    continue;
                case RBI_F_MOV2:
                    memcpy(ADDR(in->a), ADDR(in->b), 2);
                    pc++;
                    continue;
                case RBI_F_MOV4:
                    memcpy(ADDR(in->a), ADDR(in->b), 4);
                    pc++;
                    continue;
                case RBI_F_MOV8:
                    memcpy(ADDR(in->a), ADDR(in->b), 8);
                    pc++;
                    continue;
                case RBI_F_MOVF:
                {
                    GET(float, v, in->b);
                    PUT(float, in->a, v == 0 ? 0.0f : v);
                    pc++;
                    continue;
                }
                case RBI_F_MOVN:
                    err = rbi_set_num(m, in->a, (rbir_type)in->t, rbi_num(m, in->b, (rbir_type)in->t2));
                    if(err) goto failed;
                    pc++;
                    continue;
                case RBI_F_I16_I32:
                {
                    GET(int32_t, v, in->b);
                    INT_RESULT(int16_t, -32768, 32767, in->a, v);
                    pc++;
                    continue;
                }
                case RBI_F_I32_I16:
                {
                    GET(int16_t, v, in->b);
                    PUT(int32_t, in->a, v);
                    pc++;
                    continue;
                }
                case RBI_F_D_I16:
                {
                    GET(int16_t, v, in->b);
                    PUT(double, in->a, v);
                    pc++;
                    continue;
                }
                case RBI_F_D_I32:
                {
                    GET(int32_t, v, in->b);
                    PUT(double, in->a, v);
                    pc++;
                    continue;
                }
                case RBI_F_F32_D:
                {
                    GET(double, v, in->b);
                    float f;
                    err = rbrt_to_single(v, &f);
                    if(err) goto failed;
                    PUT(float, in->a, f);
                    pc++;
                    continue;
                }
                case RBI_F_S_F32:
                case RBI_F_D_F32:
                {
                    // A SINGLE widened; to DOUBLE as rbrt_convert makes it, without a negative zero
                    GET(float, v, in->b);
                    double d = v;
                    if(forms[pc] == RBI_F_D_F32 && d == 0) d = 0.0;
                    PUT(double, in->a, d);
                    pc++;
                    continue;
                }
                case RBI_F_LEN:
                {
                    const rbrt_str *str = ADDR(code[pc + 1].a);
                    PUT(int16_t, in->a, str->len);
                    pc += 1 + (uint32_t)in->c;
                    continue;
                }
                case RBI_F_ELEM1:
                {
                    rbir_array *a = OBJ(in->b);
                    GET(int16_t, i, in->c);
                    if(!a->data || a->ndims != 1 || i < a->lower[0] || i > a->upper[0])
                    {
                        err = RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
                        goto failed;
                    }
                    ((rbi_cell *)ADDR(in->a))->p = (uint8_t *)a->data + (size_t)(i - a->lower[0]) * a->esize;
                    pc++;
                    continue;
                }
                case RBI_F_FLD:
                    ((rbi_cell *)ADDR(in->a))->p = (uint8_t *)OBJ(in->b) + in->c;
                    pc++;
                    continue;

#define BIN16(F, expr)                                   \
    case F:                                              \
    {                                                    \
        GET(int16_t, x, in->b);                          \
        GET(int16_t, y, in->c);                          \
        INT_RESULT(int16_t, -32768, 32767, in->a, expr); \
        pc++;                                            \
        continue;                                        \
    }
#define BIN32(F, expr)                                          \
    case F:                                                     \
    {                                                           \
        GET(int32_t, x, in->b);                                 \
        GET(int32_t, y, in->c);                                 \
        INT_RESULT(int32_t, INT32_MIN, INT32_MAX, in->a, expr); \
        pc++;                                                   \
        continue;                                               \
    }
#define CMP(F, T, cmp)                           \
    case F:                                      \
    {                                            \
        GET(T, x, in->b);                        \
        GET(T, y, in->c);                        \
        PUT(int16_t, in->a, (x cmp y) ? -1 : 0); \
        pc++;                                    \
        continue;                                \
    }
                    BIN16(RBI_F_ADD16, (long long)x + y)
                    BIN16(RBI_F_SUB16, (long long)x - y)
                    BIN16(RBI_F_MUL16, (long long)x * y)
                    BIN16(RBI_F_AND16, x & y)
                    BIN16(RBI_F_OR16, x | y)
                    BIN16(RBI_F_XOR16, x ^ y)
                    BIN32(RBI_F_ADD32, (long long)x + y)
                    BIN32(RBI_F_SUB32, (long long)x - y)
                    BIN32(RBI_F_MUL32, (long long)x * y)
                    BIN32(RBI_F_AND32, x & y)
                    BIN32(RBI_F_OR32, x | y)
                    BIN32(RBI_F_XOR32, x ^ y)
                    CMP(RBI_F_EQ16, int16_t, ==)
                    CMP(RBI_F_NE16, int16_t, !=)
                    CMP(RBI_F_LT16, int16_t, <)
                    CMP(RBI_F_LE16, int16_t, <=)
                    CMP(RBI_F_GT16, int16_t, >)
                    CMP(RBI_F_GE16, int16_t, >=)
                    CMP(RBI_F_EQ32, int32_t, ==)
                    CMP(RBI_F_NE32, int32_t, !=)
                    CMP(RBI_F_LT32, int32_t, <)
                    CMP(RBI_F_LE32, int32_t, <=)
                    CMP(RBI_F_GT32, int32_t, >)
                    CMP(RBI_F_GE32, int32_t, >=)
                    CMP(RBI_F_EQD, double, ==)
                    CMP(RBI_F_NED, double, !=)
                    CMP(RBI_F_LTD, double, <)
                    CMP(RBI_F_LED, double, <=)
                    CMP(RBI_F_GTD, double, >)
                    CMP(RBI_F_GED, double, >=)
#undef BIN16
#undef BIN32
#undef CMP
                case RBI_F_ADDD:
                case RBI_F_SUBD:
                case RBI_F_MULD:
                case RBI_F_DIVD:
                {
                    GET(double, x, in->b);
                    GET(double, y, in->c);
                    double r;
                    err = float_op(forms[pc], x, y, &r);
                    if(err) goto failed;
                    PUT(double, in->a, r);
                    pc++;
                    continue;
                }
                default:
                    break;
            }
            break;
        }
        // The general path, which may change the frame
        m->pc = pc + 1;
        switch((rbir_opcode)in->op)
        {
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
        if(!err) continue;
        if(err == RBI_DO_BREAK)
        {
            m->pc          = m->prog->stmts[m->stmt].insn;
            m->resume_mark = true;
            return RBI_BREAK;
        }
        if(err == RBI_DO_BREAK_NEXT)
        {
            m->brk = true;
            continue;
        }
        if(err >= RBI_DO_CLEAR && err <= RBI_DO_CHAIN)
        {
            // CLEAR, RUN and CHAIN, which their runtime functions leave to the machine (D339)
            if(err == RBI_DO_CLEAR)
            {
                m->ngosub = 0;
                continue;
            }
            if(err == RBI_DO_RUN)
            {
                while(m->frame != m->main) pop_frame(m);
                m->ngosub = 0;
                rbi_clear(m, true);
                m->data = 0;
                m->pc   = m->run_pc;
                continue;
            }
            bool swapped;
            err = rbi_chain(m, &swapped);
            if(!err) return rbi_run(m, steps ? (budget ? budget : 1) : 0);
            if(swapped) return fail(m, err);
            if(err == RBI_LOAD_CANCELLED)
            {
                m->pc          = m->prog->stmts[m->stmt].insn;
                m->resume_mark = true;
                return RBI_BREAK;
            }
        }
    failed:
        m->pc = pc;
        if(take_error(m, err, pc)) continue;
        return fail(m, err);
    reload:;
    }
}

#undef SLOT
#undef ADDR
#undef OBJ
#undef GET
#undef PUT
#undef INT_RESULT

/* ---- The debugger (D336) ---------------------------------------------------------------------------------------- */

bool rbi_set_stmt(rbi_machine *m, uint32_t stmt)
{
    if(m->done || stmt >= m->prog->nstmts) return false;
    const rbir_stmt *s = &m->prog->stmts[stmt];
    if(s->irproc >= m->prog->nprocs || m->prog->procs[s->irproc] != m->frame->proc) return false;
    m->pc          = s->insn;
    m->stmt        = stmt;
    m->frame->stmt = stmt;
    m->resume_mark = true;
    return true;
}

/**
 * The statements an Immediate window's line runs: the hook stops the machine at any other of the frame it runs in,
 * and lets the procedures it calls run.
 */
typedef struct
{
    rbi_machine     *m;
    const rbi_frame *frame;
    uint32_t         first, last;
    bool (*hook)(void *ctx, uint32_t stmt);  ///< The machine's own hook, which may still break (Ctrl+Break)
    void *hook_ctx;
} imm_range;

static bool imm_hook(void *ctx, uint32_t stmt)
{
    const imm_range *r = ctx;
    if(r->m->frame == r->frame && (stmt < r->first || stmt > r->last)) return true;
    return r->hook && r->hook(r->hook_ctx, stmt);
}

/**
 * Cells for @p n slots of which the first @p had are @p old's: those taken over, the others new in @p *extra. NULL if
 * out of memory. Strings are moved with their owners, so that the string space still finds them.
 */
static rbi_cell *imm_cells(rbi_machine *m, rbi_cell *old, const rbir_slot *slots, uint32_t had, uint32_t n,
                           rbi_cell **extra)
{
    *extra = NULL;
    if(n == had) return old;
    int err;
    *extra = make_cells(m, slots + had, n - had, &err);
    if(!*extra || err)
    {
        if(*extra) free_cells(m, *extra, slots + had, n - had);
        *extra = NULL;
        return NULL;
    }
    rbi_cell *cells = calloc(n, sizeof *cells);
    if(!cells)
    {
        free_cells(m, *extra, slots + had, n - had);
        *extra = NULL;
        return NULL;
    }
    for(uint32_t i = 0; i < n; i++)
    {
        rbi_cell *from = i < had ? &old[i] : &(*extra)[i - had];
        if(slots[i].type == RBIR_STR && !(slots[i].flags & RBIR_SF_PARAM))
            rbrt_str_move(&m->heap, &cells[i].s, &from->s);
        else
            cells[i] = *from;
    }
    return cells;
}

/** Gives the cells back to @p old and frees the new ones. */
static void imm_cells_back(rbi_machine *m, rbi_cell *cells, rbi_cell *old, rbi_cell *extra, const rbir_slot *slots,
                           uint32_t had, uint32_t n)
{
    if(cells == old) return;
    for(uint32_t i = 0; i < n; i++)
    {
        rbi_cell *to = i < had ? &old[i] : &extra[i - had];
        if(slots[i].type == RBIR_STR && !(slots[i].flags & RBIR_SF_PARAM))
            rbrt_str_move(&m->heap, &to->s, &cells[i].s);
        else
            *to = cells[i];
    }
    rbi_forget_fields(m, cells, cells + n);
    free_cells(m, extra, slots + had, n - had);
    free(cells);
}

rbi_status rbi_immediate(rbi_machine *m, const rbir_program *prog, uint32_t first, uint32_t last)
{
    const rbir_program *own   = m->prog;
    rbi_frame          *frame = m->frame;
    if(m->done || first > last || last >= prog->nstmts) return RBI_END;
    uint32_t irproc = prog->stmts[first].irproc;
    if(irproc >= own->nprocs || irproc >= prog->nprocs || own->procs[irproc] != frame->proc ||
       prog->nglobals < own->nglobals || prog->procs[irproc]->nslots < frame->proc->nslots)
    {
        m->error = RB_ERR_INTERNAL;
        return RBI_ERROR;
    }

    // The line's program, with its own fast forms and its procedures' spare cells, of their sizes in it.
    uint8_t **forms = rbi_fast_forms(prog), **old_forms = m->forms;
    size_t   *plain = calloc(prog->nprocs, sizeof *plain), *old_plain = m->plain;
    void    **spare = calloc(prog->nprocs, sizeof *spare), **old_spare = m->spare_cells;
    if(!forms || !plain || !spare)
    {
        rbi_fast_free(forms, prog->nprocs);
        free(plain);
        free(spare);
        m->error = RB_ERR_OUT_OF_MEMORY;
        return RBI_ERROR;
    }
    for(uint32_t p = 1; p < prog->nprocs; p++) plain[p] = plain_bytes(prog->procs[p]);

    // The stopped program's slots where they were, with the line's own after them.
    const rbir_proc *old_proc = frame->proc, *new_proc = prog->procs[irproc];
    rbi_cell        *old_cells = frame->cells, *old_globals = m->globals, *extra = NULL, *gextra = NULL;
    m->prog           = prog;
    rbi_cell *cells   = imm_cells(m, old_cells, new_proc->slots, old_proc->nslots, new_proc->nslots, &extra);
    rbi_cell *globals = cells ? imm_cells(m, old_globals, prog->globals, own->nglobals, prog->nglobals, &gextra) : NULL;
    if(!globals)
    {
        if(cells) imm_cells_back(m, cells, old_cells, extra, new_proc->slots, old_proc->nslots, new_proc->nslots);
        m->prog  = own;
        m->error = RB_ERR_OUT_OF_MEMORY;
        rbi_fast_free(forms, prog->nprocs);
        free(plain);
        free(spare);
        return RBI_ERROR;
    }

    const uint8_t *old_frame_forms = frame->forms;
    uint32_t       pc = m->pc, stmt = m->stmt, depth = m->depth, ngosub = m->ngosub;
    bool           resume = m->resume_mark, brk = m->brk;
    bool (*hook)(void *, uint32_t) = m->hook;
    void     *hook_ctx             = m->hook_ctx;
    imm_range range                = {m, frame, first, last, m->hook, m->hook_ctx};

    m->forms       = forms;
    m->plain       = plain;
    m->spare_cells = spare;
    frame->forms   = forms[irproc];
    frame->proc    = new_proc;
    frame->cells   = cells;
    m->globals     = globals;
    m->pc          = prog->stmts[first].insn;
    m->resume_mark = false;
    m->brk         = false;
    m->hook        = imm_hook;
    m->hook_ctx    = &range;
    m->immediate   = true;

    rbi_status status = rbi_run(m, 0);

    // Back to where the program stopped: the frames and GOSUBs the line made go, the program and its cells come back.
    m->immediate = false;
    while(m->frame && m->frame != frame) pop_frame(m);
    if(m->ngosub > ngosub) m->ngosub = ngosub;
    for(uint32_t p = 0; p < prog->nprocs; p++) free(spare[p]);
    rbi_fast_free(forms, prog->nprocs);
    free(plain);
    free(spare);
    m->forms       = old_forms;
    m->plain       = old_plain;
    m->spare_cells = old_spare;
    frame->forms   = old_frame_forms;
    imm_cells_back(m, globals, old_globals, gextra, prog->globals, own->nglobals, prog->nglobals);
    imm_cells_back(m, cells, old_cells, extra, new_proc->slots, old_proc->nslots, new_proc->nslots);
    frame->proc    = old_proc;
    frame->cells   = old_cells;
    frame->stmt    = stmt;
    m->globals     = old_globals;
    m->prog        = own;
    m->pc          = pc;
    m->stmt        = stmt;
    m->depth       = depth;
    m->resume_mark = resume;
    m->brk         = brk;
    m->hook        = hook;
    m->hook_ctx    = hook_ctx;
    return status;
}

/* ---- Edit and continue (D340) ----------------------------------------------------------------------------------- */

#define REMAP_NONE UINT32_MAX

/** A list of cells of the stopped program, and the one made for it in the program checked again. */
typedef struct
{
    rbi_cell        *old;
    const rbir_slot *old_slots;
    uint32_t         old_n;
    rbi_cell        *cells;
    const rbir_slot *slots;
    uint32_t         n;
    const uint32_t  *map;   ///< The old slot of each new one
    uint32_t        *back;  ///< The new slot of each old one
} remap_block;

/** Where an address is in the old lists of cells: in a cell, or in what a slot owns beside it. False when in none. */
static bool remap_find(const remap_block *b, uint32_t nb, const void *p, uint32_t *block, uint32_t *slot,
                       size_t *offset, bool *owned)
{
    const uint8_t *q = p;
    if(!q) return false;
    for(uint32_t i = 0; i < nb; i++)
    {
        const uint8_t *lo = (const uint8_t *)b[i].old;
        if(q >= lo && q < lo + (size_t)b[i].old_n * sizeof(rbi_cell))
        {
            *block  = i;
            *slot   = (uint32_t)((size_t)(q - lo) / sizeof(rbi_cell));
            *offset = (size_t)(q - lo) % sizeof(rbi_cell);
            *owned  = false;
            return true;
        }
        for(uint32_t o = 0; o < b[i].old_n; o++)
        {
            size_t x = slot_extra(&b[i].old_slots[o]);
            if(!x) continue;
            const uint8_t *start = b[i].old[o].p;
            if(q >= start && q < start + x)
            {
                *block  = i;
                *slot   = o;
                *offset = (size_t)(q - start);
                *owned  = true;
                return true;
            }
        }
    }
    return false;
}

/** The address @p p had in the old cells, in the new ones; @p p when it is in none, NULL when its variable went. */
static void *remap_address(const remap_block *b, uint32_t nb, void *p)
{
    uint32_t block, slot;
    size_t   offset;
    bool     owned;
    if(!remap_find(b, nb, p, &block, &slot, &offset, &owned)) return p;
    uint32_t to = b[block].back[slot];
    if(to == REMAP_NONE) return NULL;
    return owned ? (uint8_t *)b[block].cells[to].p + offset : (uint8_t *)&b[block].cells[to] + offset;
}

/** Whether an address given by reference is still somewhere after the remap. */
static bool remap_keeps(const remap_block *b, uint32_t nb, const void *p)
{
    uint32_t block, slot;
    size_t   offset;
    bool     owned;
    return !remap_find(b, nb, p, &block, &slot, &offset, &owned) || b[block].back[slot] != REMAP_NONE;
}

/** Moves the values of the slots that stay into the new cells. */
static void remap_move(rbi_machine *m, remap_block *b)
{
    for(uint32_t j = 0; j < b->n; j++)
    {
        uint32_t o = b->map[j];
        if(o == REMAP_NONE) continue;
        const rbir_slot *s    = &b->slots[j];
        rbi_cell        *from = &b->old[o], *to = &b->cells[j];
        if(s->flags & RBIR_SF_PARAM)
        {
            *to = *from;
            continue;
        }
        switch((rbir_type)s->type)
        {
            case RBIR_STR:
                rbrt_str_move(&m->heap, &to->s, &from->s);
                break;
            case RBIR_FIX:
            case RBIR_REC:
                memcpy(to->p, from->p, s->size);
                break;
            case RBIR_ARR:
            {
                rbir_array *na = to->p, *oa = from->p;
                if(na->data) clear_array(m, na, true);
                uint8_t dynamic = na->dynamic;
                *na             = *oa;
                na->dynamic     = dynamic;
                oa->data        = NULL;
                oa->count       = 0;
                oa->ndims       = 0;
                break;
            }
            default:
                *to = *from;
                break;
        }
    }
}

/** The handler of an ONERROR or ONEVENT that names @p handler, in the new program. */
static bool remap_handler(const rbi_machine *m, const rbir_program *prog, const rbi_remap *r, uint8_t op,
                          int32_t handler, int32_t *out)
{
    for(uint32_t p = 0; p < m->prog->nprocs; p++)
    {
        const rbir_proc *proc = m->prog->procs[p];
        for(uint32_t i = 0; i < proc->ncode; i++)
        {
            if(proc->code[i].op != op || proc->code[i].a != handler) continue;
            uint32_t pc, stmt, np = r->procs[p];
            if(np == REMAP_NONE || !r->pc(r->ctx, p, i, REMAP_NONE, &pc, &stmt)) continue;
            if(pc < prog->procs[np]->ncode && prog->procs[np]->code[pc].op == op)
            {
                *out = prog->procs[np]->code[pc].a;
                return true;
            }
        }
    }
    return false;
}

/** The list of cells of a slot table, with the map from the new slots to the old; false when a slot changed kind. */
static bool remap_block_init(remap_block *b, rbi_cell *old, const rbir_slot *old_slots, uint32_t old_n,
                             const rbir_slot *slots, uint32_t n, const uint32_t *map)
{
    b->old       = old;
    b->old_slots = old_slots;
    b->old_n     = old_n;
    b->slots     = slots;
    b->n         = n;
    b->map       = map;
    b->cells     = NULL;
    b->back      = malloc((old_n ? old_n : 1) * sizeof *b->back);
    if(!b->back) return false;
    for(uint32_t o = 0; o < old_n; o++) b->back[o] = REMAP_NONE;
    for(uint32_t j = 0; j < n; j++)
    {
        uint32_t o = map ? map[j] : REMAP_NONE;
        if(o == REMAP_NONE) continue;
        const rbir_slot *a = &old_slots[o], *s = &slots[j];
        if(o >= old_n || a->type != s->type || a->size != s->size || a->etype != s->etype ||
           (a->flags & RBIR_SF_PARAM) != (s->flags & RBIR_SF_PARAM))
            return false;
        b->back[o] = j;
    }
    return true;
}

int rbi_remap_program(rbi_machine *m, const rbir_program *prog, const rbi_remap *r)
{
    if(m->done) return -1;
    const rbir_program *old = m->prog;

    // The frames, from the top down
    uint32_t nframes = 0;
    for(rbi_frame *f = m->frame; f; f = f->caller) nframes++;
    rbi_frame  **frames = calloc(nframes, sizeof *frames);
    uint32_t    *pos    = calloc(nframes * 5 + m->ngosub + 1, sizeof *pos);
    remap_block *blocks = calloc(nframes + 1, sizeof *blocks);
    uint8_t    **forms  = rbi_fast_forms(prog);
    size_t      *plain  = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *plain);
    void       **spare  = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *spare);
    int          result = RB_ERR_OUT_OF_MEMORY;
    uint32_t     nb = 0, cur_pc = 0, cur_stmt = 0, hi = m->ngosub, err_stmt = m->err_stmt;
    int32_t      on_error = RBIR_NO_OP, handlers[RBI_TRAPS];
    uint32_t    *index = NULL, *ret = NULL, *stmts = NULL, *gosubs = NULL, *own = NULL;
    int32_t     *dst = NULL;
    if(!frames || !pos || !blocks || !forms || !plain || !spare) goto out;
    for(uint32_t p = 1; p < prog->nprocs; p++) plain[p] = plain_bytes(prog->procs[p]);

    index   = pos;
    ret     = pos + nframes;
    stmts   = pos + 2 * nframes;
    own     = pos + 3 * nframes;
    dst     = (int32_t *)(pos + 4 * nframes);
    gosubs  = pos + 5 * nframes;
    nframes = 0;
    for(rbi_frame *f = m->frame; f; f = f->caller) frames[nframes++] = f;

    // Every place the machine comes back to, in the new program
    result = -1;
    for(uint32_t i = 0; i < nframes; i++)
    {
        rbi_frame *f = frames[i];
        index[i]     = f->index < old->nprocs ? r->procs[f->index] : REMAP_NONE;
        if(index[i] == REMAP_NONE || index[i] >= prog->nprocs) goto out;
        if(i == 0)
        {
            if(!r->pc(r->ctx, f->index, m->pc, m->stmt, &cur_pc, &cur_stmt)) goto out;
            stmts[i] = cur_stmt;
        }
        else if(!r->stmt(r->ctx, f->stmt, &stmts[i]))
            goto out;
        uint32_t how = f->kind == RBI_FRAME_PROC ? RBI_REMAP_AFTER : REMAP_NONE;
        if(f->caller && !r->pc(r->ctx, f->caller->index, f->ret_pc, how, &ret[i], &(uint32_t){0})) goto out;
        for(uint32_t g = f->gosub; g < hi; g++)
        {
            how = m->gosub[g].trap ? REMAP_NONE : RBI_REMAP_AFTER;
            if(!r->pc(r->ctx, f->index, m->gosub[g].pc, how, &gosubs[g], &(uint32_t){0})) goto out;
        }
        hi = f->gosub;
    }
    if(m->on_error != RBIR_NO_OP && !remap_handler(m, prog, r, RBIR_ONERROR, m->on_error, &on_error)) goto out;
    for(int t = 0; t < RBI_TRAPS; t++)
    {
        handlers[t] = RBIR_NO_OP;
        if(m->traps[t].handler != RBIR_NO_OP &&
           !remap_handler(m, prog, r, RBIR_ONEVENT, m->traps[t].handler, &handlers[t]))
            goto out;
    }
    if(m->in_handler && !r->stmt(r->ctx, m->err_stmt, &err_stmt)) goto out;
    if(m->data > prog->ndata) goto out;

    // The lists of cells: the globals, then each frame's own (a handler's frame borrows the main module's)
    if(!remap_block_init(&blocks[nb++], m->globals, old->globals, old->nglobals, prog->globals, prog->nglobals,
                         r->globals))
        goto out;
    for(uint32_t i = 0; i < nframes; i++)
    {
        rbi_frame *f = frames[i];
        if(f->kind != RBI_FRAME_PROC) continue;
        const rbir_proc *np = prog->procs[index[i]];
        if(!remap_block_init(&blocks[nb++], f->cells, f->proc->slots, f->proc->nslots, np->slots, np->nslots,
                             r->slots[index[i]]))
            goto out;
    }
    // Each frame's list of cells: its own, or the main module's that a handler's frame borrows
    for(uint32_t i = 0, k = 1; i < nframes; i++) own[i] = frames[i]->kind == RBI_FRAME_PROC ? k++ : 0;
    for(uint32_t i = 0; i < nframes; i++)
        if(frames[i]->kind != RBI_FRAME_PROC) own[i] = own[nframes - 1];
    // A function's result goes to its caller's slot, which must still be there
    for(uint32_t i = 0; i < nframes; i++)
    {
        int32_t d = frames[i]->dst;
        dst[i]    = d;
        if(d == RBIR_NO_OP || !frames[i]->caller) continue;
        const remap_block *cb   = &blocks[(d & RBIR_GLOBAL) ? 0 : own[i + 1]];
        uint32_t           slot = (uint32_t)d & RBIR_SLOT_MASK;
        if(slot >= cb->old_n || cb->back[slot] == REMAP_NONE) goto out;
        dst[i] = (int32_t)((uint32_t)d & ~(uint32_t)RBIR_SLOT_MASK) | (int32_t)cb->back[slot];
    }
    // What a procedure was given by reference must still be there
    for(uint32_t i = 1; i < nb; i++)
        for(uint32_t o = 0; o < blocks[i].old_n; o++)
            if((blocks[i].old_slots[o].flags & RBIR_SF_PARAM) && !remap_keeps(blocks, nb, blocks[i].old[o].p)) goto out;

    // The new cells, made as the new program makes them: its $STATIC arrays from its bounds
    result  = RB_ERR_OUT_OF_MEMORY;
    m->prog = prog;
    for(uint32_t i = 0; i < nb; i++)
    {
        int err;
        blocks[i].cells = make_cells(m, blocks[i].slots, blocks[i].n, &err);
        if(!blocks[i].cells || err)
        {
            m->prog = old;
            goto out;
        }
    }

    // From here nothing fails: the values move, the addresses given by reference with them
    for(uint32_t i = 0; i < nb; i++) remap_move(m, &blocks[i]);
    for(uint32_t i = 0; i < nb; i++)
        for(uint32_t j = 0; j < blocks[i].n; j++)
        {
            const rbir_slot *s = &blocks[i].slots[j];
            if((s->flags & RBIR_SF_PARAM) || s->type == RBIR_PTR)
                blocks[i].cells[j].p = remap_address(blocks, nb, blocks[i].cells[j].p);
        }
    uint32_t kept = 0, b = 1;
    for(uint32_t i = 0; i < m->nrefs; i++)
    {
        void *p = remap_address(blocks, nb, m->refs[i].p);
        if(!p) continue;
        m->refs[kept]     = m->refs[i];
        m->refs[kept++].p = p;
    }
    m->nrefs = kept;

    // The old cells go, and the old program's tables
    m->prog = old;
    for(uint32_t i = 0; i < nb; i++)
    {
        rbi_forget_fields(m, blocks[i].old, blocks[i].old + blocks[i].old_n);
        free_cells(m, blocks[i].old, blocks[i].old_slots, blocks[i].old_n);
        blocks[i].old = NULL;
    }
    for(uint32_t p = 0; p < old->nprocs; p++) free(m->spare_cells[p]);
    rbi_fast_free(m->forms, old->nprocs);
    free(m->plain);
    free(m->spare_cells);
    m->prog        = prog;
    m->forms       = forms;
    m->plain       = plain;
    m->spare_cells = spare;
    forms          = NULL;
    plain          = NULL;
    spare          = NULL;
    m->globals     = blocks[0].cells;

    // The frames on the new program, and every place on its code
    for(uint32_t i = nframes; i-- > 0;)
    {
        rbi_frame *f = frames[i];
        f->index     = index[i];
        f->proc      = prog->procs[index[i]];
        f->forms     = m->forms[index[i]];
        f->stmt      = stmts[i];
        f->dst       = dst[i];
        if(f->caller) f->ret_pc = ret[i];
    }
    // The blocks were made from the top frame down, the main module's last
    for(uint32_t i = 0; i < nframes; i++)
        if(frames[i]->kind == RBI_FRAME_PROC) frames[i]->cells = blocks[b++].cells;
    for(uint32_t i = 0; i < nframes; i++)
        if(frames[i]->kind != RBI_FRAME_PROC) frames[i]->cells = m->main->cells;
    for(uint32_t g = 0; g < m->ngosub; g++) m->gosub[g].pc = gosubs[g];
    m->on_error = on_error;
    for(int t = 0; t < RBI_TRAPS; t++) m->traps[t].handler = handlers[t];
    m->err_stmt    = err_stmt;
    // At the start of a statement, which the machine runs without stopping there again
    m->resume_mark = m->resume_mark || cur_pc == prog->stmts[cur_stmt].insn;
    m->pc          = cur_pc;
    m->stmt        = cur_stmt;
    result         = RB_OK;

out:
    for(uint32_t i = 0; i < nb; i++)
    {
        if(result != RB_OK && blocks[i].cells) free_cells(m, blocks[i].cells, blocks[i].slots, blocks[i].n);
        free(blocks[i].back);
    }
    if(forms) rbi_fast_free(forms, prog->nprocs);
    free(plain);
    free(spare);
    free(blocks);
    free(pos);
    free(frames);
    return result;
}
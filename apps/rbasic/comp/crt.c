// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file crt.c
 * @brief The runtime of a compiled program: the functions of the table its code calls, on the interpreter's machine
 *        (D331).
 *
 * A compiled program runs on an interpreter's machine (interp/interp.h), which owns its global cells, its main
 * module's cells, its string space and the runtime's parts: its console, files and sound. The code's procedures keep
 * their cells in their own stack frames, and the runtime keeps a record of each frame where the interpreter keeps its
 * frames, so that the interpreter's runtime functions, which read their arguments from the running procedure's cells
 * by its instructions' ARGs, run unchanged for compiled code. Errors, ON ERROR's handler, RESUME, GOSUB and events
 * follow the interpreter's rules (D323, D326); where the interpreter moves its program counter, these functions give
 * the code an address to jump to, with the stack and the cells to jump with.
 */

#include "comp/internal.h"

#include "common/errors.h"

#include <stdlib.h>
#include <string.h>

_Static_assert(offsetof(rbx_table, stmt) == RBX_T_STMT, "the table's layout");
_Static_assert(offsetof(rbx_table, jump_sp) == RBX_T_JUMP_SP, "the table's layout");
_Static_assert(offsetof(rbx_table, entry_sp) == RBX_T_ENTRY_SP, "the table's layout");
_Static_assert(offsetof(rbx_table, main_bp) == RBX_T_MAIN_BP, "the table's layout");
_Static_assert(offsetof(rbx_table, fn) == RBX_T_FN, "the table's layout");
_Static_assert(sizeof(rbi_cell) == 16, "a cell is 16 bytes, as the code addresses them");

/* ---- Frames ----------------------------------------------------------------------------------------------------- */

static rbx_frame *record(rbi_frame *f) { return (rbx_frame *)f; }

static bool in_module(const rbi_machine *m) { return m->frame == m->main || m->frame->kind != RBI_FRAME_PROC; }

static uint32_t proc_of(const rbi_machine *m, rbi_frame *f)
{ return f == m->main || f->kind != RBI_FRAME_PROC ? 0 : record(f)->index; }

/** The address of instruction @p insn of procedure @p proc. */
static uintptr_t address(const rbx_ctx *x, uint32_t proc, uint32_t insn)
{ return (uintptr_t)(x->img->code + x->img->offsets[proc][insn]); }

/** Where the code goes on in a frame: its stack, its frame pointer and its cells. */
static void jump_with(rbx_ctx *x, rbi_frame *f)
{
    rbi_machine *m = x->m;
    if(f == m->main)
    {
        x->table.jump_sp = x->table.main_sp;
        x->table.jump_bp = x->table.main_bp;
    }
    else
    {
        x->table.jump_sp = record(f)->sp;
        x->table.jump_bp = record(f)->bp;
    }
    x->table.jump_cells = f->cells;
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

/** Frees an array's strings and zeroes it (ERASE of a $STATIC array), or frees it all. */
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

/** Frees what a procedure's cells own; the cells are in its stack frame. */
static void release_cells(rbi_machine *m, rbi_cell *c, const rbir_proc *proc)
{
    rbi_forget_fields(m, c, c + proc->nslots);
    size_t extra = 0;
    for(uint32_t i = 0; i < proc->nslots; i++)
    {
        const rbir_slot *s = &proc->slots[i];
        extra += rbx_slot_extra(s);
        if(s->flags & RBIR_SF_PARAM) continue;
        if(s->type == RBIR_STR)
            rbrt_str_free(&m->heap, &c[i].s);
        else if(s->type == RBIR_ARR && c[i].p)
            clear_array(m, c[i].p, true);
    }
    // The variables, records and fixed-length strings the model of the PC knew go with them, as the interpreter's
    rbi_hw_release(m, c, (uint8_t *)(c + proc->nslots) + extra);
}

/** Takes the top frame away: a procedure's, or a handler's. */
static void pop_frame(rbx_ctx *x)
{
    rbi_machine *m = x->m;
    rbi_frame   *f = m->frame;
    rbx_frame   *r = record(f);
    m->frame       = f->caller;
    x->ngosub      = f->gosub;
    m->depth--;
    x->table.stmt = r->saved_stmt;
    if(r->borrowed)
        free(r);
    else
        release_cells(m, f->cells, f->proc);
}

/** Puts on top a frame that runs the main module's code with its cells: a handler's, from a procedure. */
static int push_borrowed(rbx_ctx *x, uint8_t kind, uint8_t trap, uint32_t ret_pc)
{
    rbi_machine *m = x->m;
    rbx_frame   *r = calloc(1, sizeof *r);
    if(!r) return RB_ERR_OUT_OF_MEMORY;
    rbx_frame *under = record(m->frame);
    r->borrowed      = true;
    r->f.proc        = m->main->proc;
    r->f.cells       = m->main->cells;
    r->f.kind        = kind;
    r->f.trap        = trap;
    r->f.dst         = RBIR_NO_OP;
    r->f.ret_pc      = ret_pc;
    r->f.gosub       = x->ngosub;
    r->f.stmt        = x->table.stmt;
    r->f.caller      = m->frame;
    // The handler's code takes the main module's argument area below the procedure's statements
    r->sp            = under->sp - x->img->header->main_out;
    r->bp            = under->bp;
    r->saved_stmt    = x->table.stmt;
    m->frame         = &r->f;
    m->depth++;
    return RB_OK;
}

/** The program ends: its frames freed while their stack is still there, then the exit. */
static uintptr_t exit_with(rbx_ctx *x, rbi_status status)
{
    rbi_machine *m = x->m;
    x->status      = status;
    x->end_stmt    = x->table.stmt;
    while(m->frame != m->main) pop_frame(x);
    x->table.jump_sp    = x->table.entry_sp;
    x->table.jump_bp    = 0;
    x->table.jump_cells = NULL;
    return (uintptr_t)(x->img->code + x->img->header->exit);
}

static uintptr_t fail(rbx_ctx *x, int err)
{
    x->error     = err;
    x->m->error  = err;
    uintptr_t to = exit_with(x, RBI_ERROR);
    return to;
}

static int push_gosub(rbx_ctx *x, uint32_t pc, uint8_t trap)
{
    if(x->ngosub == x->cgosub)
    {
        uint32_t cap = x->cgosub ? x->cgosub * 2 : 16;
        if(cap > 65536) return RBI_ERR_OUT_OF_STACK;
        rbi_gosub *n = realloc(x->gosub, cap * sizeof *n);
        if(!n) return RB_ERR_OUT_OF_MEMORY;
        x->gosub  = n;
        x->cgosub = cap;
    }
    x->gosub[x->ngosub].pc     = pc;
    x->gosub[x->ngosub++].trap = trap;
    return RB_OK;
}

/** Stores a number at an address, converted to a type as rbi_set_num() does. */
static int set_number(void *a, rbir_type t, rbrt_num n)
{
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

/**
 * The host's turn, at a statement mark or a call of the runtime: once every 16, the host's poll, which shows the
 * screen now and then and looks at the clock, a system call, once every 64 of its own; once every 64, Ctrl+Break.
 * Compiled statements are fast enough that this still comes many times a second.
 */
static bool host_break(rbx_ctx *x)
{
    uint32_t turn = ++x->turns;
    if(x->rt.poll && (turn & 15) == 0) x->rt.poll(x->rt.ctx);
    return x->rt.brk && (turn & 63) == 0 && x->rt.brk(x->rt.ctx);
}

/* ---- The table's functions -------------------------------------------------------------------------------------- */

static RBX_ABI int fn_enter(rbx_ctx *x, uint32_t index, uint8_t *cells, void **args, uintptr_t sp, uintptr_t bp)
{
    rbi_machine     *m    = x->m;
    const rbir_proc *proc = m->prog->procs[index];
    const rbx_layout l    = x->layouts[index];
    if(m->depth >= RBI_MAX_DEPTH || sp < x->rt.stack_limit) return RBI_ERR_OUT_OF_STACK;
    memset(cells, 0, l.record + sizeof(rbx_frame));
    rbi_cell *c    = (rbi_cell *)cells;
    uint8_t  *more = cells + l.cells;
    for(uint32_t i = 0; i < proc->nslots; i++)
    {
        const rbir_slot *s = &proc->slots[i];
        size_t           e = rbx_slot_extra(s);
        if(!e) continue;
        c[i].p = more;
        more += e;
        if(s->type != RBIR_ARR) continue;
        rbir_array *a = c[i].p;
        a->etype      = s->etype;
        a->esize      = s->size;
        a->dynamic    = !(s->flags & RBIR_SF_STATIC);
        if(s->flags & RBIR_SF_STATIC)
        {
            int err = alloc_array(m, a, m->prog->bounds + s->bounds, s->ndims);
            if(err)
            {
                release_cells(m, c, proc);
                return err;
            }
        }
    }
    for(uint32_t i = 0; i < proc->nparams; i++) c[i].p = args[2 + i];
    rbx_frame *r  = (rbx_frame *)(cells + l.record);
    r->f.proc     = proc;
    r->f.cells    = c;
    r->f.caller   = m->frame;
    r->f.dst      = RBIR_NO_OP;
    r->f.dst_type = (uint8_t)(uintptr_t)args[1];
    r->f.kind     = RBI_FRAME_PROC;
    r->f.gosub    = x->ngosub;
    r->f.stmt     = x->table.stmt;
    r->dst        = args[0];
    r->sp         = sp;
    r->bp         = bp;
    r->saved_stmt = x->table.stmt;
    r->index      = index;
    m->frame      = &r->f;
    m->depth++;
    return RB_OK;
}

static RBX_ABI int fn_leave(rbx_ctx *x)
{
    rbi_machine     *m    = x->m;
    rbi_frame       *f    = m->frame;
    rbx_frame       *r    = record(f);
    const rbir_proc *proc = f->proc;
    int              err  = RB_OK;
    m->frame              = f->caller;
    m->depth--;
    x->ngosub     = f->gosub;
    x->table.stmt = r->saved_stmt;
    if(r->dst && proc->result != UINT32_MAX)
    {
        rbi_cell *res = &f->cells[proc->result];
        if(proc->rtype == RBIR_STR)
            rbrt_str_move(&m->heap, r->dst, &res->s);
        else
        {
            rbrt_num n;
            switch(proc->rtype)
            {
                case RBIR_I16:
                    n = rbrt_integer(res->i);
                    break;
                case RBIR_I32:
                    n = rbrt_long(res->l);
                    break;
                case RBIR_F32:
                    n = rbrt_single(res->f);
                    break;
                default:
                    n = rbrt_double(res->d);
                    break;
            }
            err = set_number(r->dst, (rbir_type)f->dst_type, n);
        }
    }
    release_cells(m, f->cells, proc);
    return err;
}

static RBX_ABI uintptr_t fn_raise(rbx_ctx *x, int err)
{
    rbi_machine *m = x->m;
    if(err == RBX_ERR_BREAK || err == RBI_DO_BREAK || err == RBI_DO_BREAK_NEXT) return exit_with(x, RBI_BREAK);
    if(err == RBI_DO_RUN)
    {
        // RUN: the procedures left, everything cleared, and the main module started again at its line (D339)
        while(m->frame != m->main) pop_frame(x);
        x->ngosub = 0;
        rbi_clear(m, true);
        m->data = 0;
        jump_with(x, m->main);
        return address(x, 0, m->run_pc);
    }
    // A compiled program cannot load another: CHAIN and RUN file$ are the interpreter's
    if(err == RBI_DO_CHAIN) err = RB_ERR_ADVANCED_FEATURE;
    m->stmt = x->table.stmt;
    if(m->on_error == RBIR_NO_OP || m->in_handler || err == RBI_ERR_STRING_SPACE_CORRUPT) return fail(x, err);
    m->err       = err;
    m->erl       = m->prog->stmts[m->stmt].erl;
    m->err_stmt  = m->stmt;
    m->err_frame = m->frame;
    m->err_gosub = x->ngosub;
    if(!in_module(m) && push_borrowed(x, RBI_FRAME_ERROR, 0, 0)) return fail(x, err);
    m->in_handler = true;
    jump_with(x, m->frame);
    return address(x, 0, (uint32_t)m->on_error);
}

/** A trapped event: a GOSUB of its handler that comes back to the mark at @p pc. */
static uintptr_t take_event(rbx_ctx *x, int trap, uint32_t pc)
{
    rbi_machine *m = x->m;
    rbi_trap    *t = &m->traps[trap];
    int          err;
    if(in_module(m))
        err = push_gosub(x, pc, (uint8_t)(trap + 1));
    else
        err = push_borrowed(x, RBI_FRAME_EVENT, (uint8_t)trap, pc);
    if(err) return fn_raise(x, err);
    t->pending = false;
    t->held    = true;
    jump_with(x, m->frame);
    return address(x, 0, (uint32_t)t->handler);
}

static RBX_ABI uintptr_t fn_mark(rbx_ctx *x, uint32_t stmt, uint32_t pc)
{
    rbi_machine *m = x->m;
    if(x->rt.steps && x->budget-- == 0) return exit_with(x, RBI_STEPS);
    if(host_break(x)) return exit_with(x, RBI_BREAK);
    m->stmt        = stmt;
    m->frame->stmt = stmt;
    uintptr_t to   = 0;
    if(m->hw_polls && ++m->hw_ticks >= 256)
    {
        // The joystick's and the mouse's buttons, now and then, as the interpreter's marks look at them
        m->hw_ticks = 0;
        rbhw_poll(m->hw);
    }
    if(m->trapping || m->snd.playing || m->snd.count)
    {
        int trap = rbi_poll(m);
        if(trap >= 0 && !m->returned) to = take_event(x, trap, pc);
    }
    m->returned = false;
    return to;
}

static RBX_ABI int fn_gosub(rbx_ctx *x, uint32_t pc) { return push_gosub(x, pc, 0); }

static RBX_ABI uintptr_t fn_return(rbx_ctx *x, int32_t label)
{
    rbi_machine *m = x->m;
    if(x->ngosub <= m->frame->gosub)
    {
        if(m->frame->kind != RBI_FRAME_EVENT) return fn_raise(x, RB_ERR_RETURN_WITHOUT_GOSUB);
        rbi_frame *f           = m->frame;
        m->traps[f->trap].held = false;
        if(label != RBIR_NO_OP)
        {
            // RETURN label from an event's handler: on in the module's code, the procedures left as they were
            f->kind = RBI_FRAME_ERROR;
            jump_with(x, f);
            return address(x, 0, (uint32_t)label);
        }
        uint32_t ret_pc = f->ret_pc;
        m->returned     = true;
        pop_frame(x);
        jump_with(x, m->frame);
        return address(x, proc_of(m, m->frame), ret_pc);
    }
    rbi_gosub g = x->gosub[--x->ngosub];
    if(g.trap)
    {
        m->traps[g.trap - 1].held = false;
        m->returned               = label == RBIR_NO_OP;
    }
    jump_with(x, m->frame);
    return address(x, proc_of(m, m->frame), label != RBIR_NO_OP ? (uint32_t)label : g.pc);
}

static RBX_ABI uintptr_t fn_resume(rbx_ctx *x, uint32_t kind, int32_t label)
{
    rbi_machine *m = x->m;
    if(!m->in_handler) return fn_raise(x, RB_ERR_RESUME_WITHOUT_ERROR);
    rbi_frame *target = kind == RBIR_RESUME_LABEL ? m->main : m->err_frame;
    while(m->frame != target && m->frame->caller) pop_frame(x);
    if(m->frame == m->err_frame) x->ngosub = m->err_gosub;
    m->in_handler = false;
    m->err        = 0;
    if(kind == RBIR_RESUME_LABEL)
    {
        jump_with(x, m->main);
        return address(x, 0, (uint32_t)label);
    }
    const rbir_stmt *st = &m->prog->stmts[m->err_stmt];
    x->table.stmt       = m->err_stmt;
    m->stmt             = m->err_stmt;
    m->frame->stmt      = m->err_stmt;
    jump_with(x, m->frame);
    return address(x, st->irproc, kind == RBIR_RESUME_NEXT ? st->next : st->insn);
}

static RBX_ABI uintptr_t fn_onerror(rbx_ctx *x, int32_t label)
{
    rbi_machine *m = x->m;
    // ON ERROR GOTO 0 in the handler stops the program with its error, at this statement
    if(label == RBIR_NO_OP && m->in_handler) return fail(x, m->err);
    m->on_error = label;
    return 0;
}

static RBX_ABI uintptr_t fn_end(rbx_ctx *x, uint32_t kind)
{
    rbi_machine *m = x->m;
    if(kind == RBIR_END_STOP) return exit_with(x, RBI_STOP);
    if(kind == RBIR_END_MODULE && m->in_handler) return fail(x, RB_ERR_NO_RESUME);
    x->system = kind == RBIR_END_SYSTEM;
    m->system = x->system;
    // QBasic's background music goes on after END, as the interpreter plays it
    if(!m->system) rbi_music_finish(m);
    return exit_with(x, RBI_END);
}

/* ---- EXEC: the instructions the code leaves to the runtime, as the interpreter runs them --------------------------
 */

static int mov(rbi_machine *m, const rbir_insn *in)
{
    rbir_type t = (rbir_type)in->t, s = (rbir_type)in->t2;
    bool      tn = t == RBIR_I16 || t == RBIR_I32 || t == RBIR_SNG || t == RBIR_DBL || t == RBIR_F32;
    bool      sn = s == RBIR_I16 || s == RBIR_I32 || s == RBIR_SNG || s == RBIR_DBL || s == RBIR_F32;
    if(tn && sn) return rbi_set_num(m, in->a, t, rbi_num(m, in->b, s));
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

static int bin(rbi_machine *m, const rbir_insn *in)
{
    if(in->t == RBIR_STR)
    {
        rbrt_str *x = rbi_addr(m, in->b), *y = rbi_addr(m, in->c);
        if(in->x == RBRT_ADD) return rbrt_concat(&m->heap, rbi_addr(m, in->a), x, y);
        int  cmp                       = rbrt_str_compare(x, y);
        bool t                         = in->x == RBRT_EQ   ? cmp == 0
                                         : in->x == RBRT_NE ? cmp != 0
                                         : in->x == RBRT_LT ? cmp < 0
                                         : in->x == RBRT_LE ? cmp <= 0
                                         : in->x == RBRT_GT ? cmp > 0
                                                            : cmp >= 0;
        *(int16_t *)rbi_addr(m, in->a) = t ? -1 : 0;
        return RB_OK;
    }
    rbrt_num r;
    int err = rbrt_binary((rbrt_op)in->x, rbi_num(m, in->b, (rbir_type)in->t), rbi_num(m, in->c, (rbir_type)in->t), &r);
    if(!err) err = rbi_set_num(m, in->a, (rbir_type)in->t2, r);
    return err;
}

static int exec_insn(rbi_machine *m, const rbir_insn *in, uint32_t pc)
{
    switch((rbir_opcode)in->op)
    {
        case RBIR_MOV:
            return mov(m, in);
        case RBIR_LDK:
            return ldk(m, in);
        case RBIR_ELEM:
            return elem(m, in);
        case RBIR_FLD:
            ((rbi_cell *)rbi_addr(m, in->a))->p = (uint8_t *)rbi_obj(m, in->b) + in->c;
            return RB_OK;
        case RBIR_BIN:
            return bin(m, in);
        case RBIR_NEG:
        case RBIR_NOT:
        case RBIR_MATH:
        {
            rbrt_num a   = rbi_num(m, in->b, (rbir_type)in->t), r;
            int      err = in->op == RBIR_NEG   ? rbrt_negate(a, &r)
                           : in->op == RBIR_NOT ? rbrt_not(a, &r)
                                                : rbrt_math((rbrt_fn)in->x, a, &r);
            if(!err) err = rbi_set_num(m, in->a, (rbir_type)in->t2, r);
            return err;
        }
        case RBIR_RT:
            return rbi_runtime(m, in, pc);
        case RBIR_DIM:
            return dim(m, in);
        case RBIR_ERASE:
        {
            rbir_array *a = rbi_obj(m, in->a);
            clear_array(m, a, a->dynamic);
            return RB_OK;
        }
        case RBIR_BOUND:
        {
            rbir_array *a = rbi_obj(m, in->b);
            int16_t     d = *(int16_t *)rbi_addr(m, in->c);
            if(!a->data || d < 1 || d > a->ndims) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
            *(int16_t *)rbi_addr(m, in->a) = (int16_t)(in->x ? a->upper[d - 1] : a->lower[d - 1]);
            return RB_OK;
        }
        case RBIR_SWAP:
            return swap(m, in);
        case RBIR_READ:
            return read_data(m, in);
        case RBIR_RESTORE:
            m->data = (uint32_t)in->a;
            return RB_OK;
        case RBIR_ONEVENT:
            return rbi_on_event(m, in);
        case RBIR_EVENT:
            return rbi_event(m, in);
        default:
            return RB_ERR_INTERNAL;
    }
}

static RBX_ABI int fn_exec(rbx_ctx *x, uint32_t pc)
{
    rbi_machine *m = x->m;
    x->calls++;
    if(host_break(x)) return RBX_ERR_BREAK;
    m->stmt        = x->table.stmt;
    m->frame->stmt = m->stmt;
    int err        = exec_insn(m, &m->frame->proc->code[pc], pc);
    if(err == RBI_DO_CLEAR)
    {
        // CLEAR forgets the GOSUBs, which the compiled program keeps here (D339)
        x->ngosub = 0;
        return RB_OK;
    }
    return err;
}

/* ---- Running ---------------------------------------------------------------------------------------------------- */

rbx_ctx *rbx_new(const rbx_image *img, const rbi_host *host, const rbx_host *rt)
{
    rbx_ctx *x = calloc(1, sizeof *x);
    if(!x) return NULL;
    x->img     = img;
    x->layouts = malloc(img->ir->nprocs * sizeof *x->layouts);
    x->m       = rbi_new(img->ir, host, 0);
    if(!x->layouts || !x->m)
    {
        rbx_free(x);
        return NULL;
    }
    for(uint32_t i = 0; i < img->ir->nprocs; i++) x->layouts[i] = rbx_frame_layout(img->ir->procs[i]);
    if(rt) x->rt = *rt;
    x->budget           = x->rt.steps;
    x->table.ctx        = x;
    x->table.globals    = x->m->globals;
    x->table.main_cells = x->m->main->cells;
    void *const fns[]   = {
        [RBX_FN_EXEC] = (void *)fn_exec,     [RBX_FN_ENTER] = (void *)fn_enter,   [RBX_FN_LEAVE] = (void *)fn_leave,
        [RBX_FN_RAISE] = (void *)fn_raise,   [RBX_FN_MARK] = (void *)fn_mark,     [RBX_FN_GOSUB] = (void *)fn_gosub,
        [RBX_FN_RETURN] = (void *)fn_return, [RBX_FN_RESUME] = (void *)fn_resume, [RBX_FN_ONERROR] = (void *)fn_onerror,
        [RBX_FN_END] = (void *)fn_end,
    };
    memcpy(x->table.fn, fns, sizeof fns);
    x->status = RBI_END;
    return x;
}

rbi_status rbx_run(rbx_ctx *x)
{
    int(RBX_ABI * entry)(rbx_table *) = (int(RBX_ABI *)(rbx_table *))(uintptr_t)x->img->code;
    entry(&x->table);
    rbi_parts_end(x->m);
    return x->status;
}

void rbx_free(rbx_ctx *x)
{
    if(!x) return;
    rbi_free(x->m);
    free(x->gosub);
    free(x->layouts);
    free(x);
}

int rbx_error(const rbx_ctx *x) { return x->error; }

uint32_t rbx_stmt(const rbx_ctx *x) { return x->end_stmt; }

bool rbx_system(const rbx_ctx *x) { return x->system; }

rbi_machine *rbx_machine(rbx_ctx *x) { return x->m; }

uint64_t rbx_calls(const rbx_ctx *x) { return x->calls; }
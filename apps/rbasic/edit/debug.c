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
 * @file debug.c
 * @brief Breakpoints, where stepping stops, and the Immediate window's lines in a stopped program (D336).
 */

#include "edit/debug.h"

#include <stdlib.h>
#include <string.h>

void rbe_debug_init(rbe_debug *d) { memset(d, 0, sizeof(*d)); }

void rbe_debug_free(rbe_debug *d)
{
    free(d->lines);
    rbe_debug_init(d);
}

static int find(const rbe_debug *d, const rbf_line *line)
{
    for(uint32_t i = 0; i < d->count; i++)
        if(d->lines[i] == line) return (int)i;

    return -1;
}

bool rbe_debug_has(const rbe_debug *d, const rbf_line *line) { return line && find(d, line) >= 0; }

bool rbe_debug_toggle(rbe_debug *d, const rbf_line *line)
{
    int at = find(d, line);

    if(!line) return false;

    if(at >= 0)
    {
        d->lines[at] = d->lines[--d->count];
        return false;
    }

    if(d->count == d->cap)
    {
        uint32_t         cap   = d->cap ? d->cap * 2 : 16;
        const rbf_line **lines = realloc(d->lines, cap * sizeof(*lines));

        if(!lines) return false;

        d->lines = lines;
        d->cap   = cap;
    }

    d->lines[d->count++] = line;
    return true;
}

void rbe_debug_clear(rbe_debug *d) { d->count = 0; }

void rbe_debug_prune(rbe_debug *d, const rbf_program *prog)
{
    for(uint32_t i = 0; i < d->count;)
    {
        bool found = false;

        for(uint32_t p = 0; p < prog->nprocs && !found; p++)
            for(uint32_t l = 0; l < prog->procs[p]->nlines && !found; l++)
                found = prog->procs[p]->lines[l] == d->lines[i];

        if(found)
            i++;
        else
            d->lines[i] = d->lines[--d->count];
    }
}

void rbe_debug_go(rbe_debug *d, rbe_run_mode mode, const rbf_line *at, uint32_t depth)
{
    d->mode  = mode;
    d->depth = depth;
    d->last  = at;
}

bool rbe_debug_stop(rbe_debug *d, const rbf_line *line, uint32_t depth)
{
    // A breakpoint stops the program as it comes to its line, not again at each statement of the line.
    bool breakpoint = line != d->last && rbe_debug_has(d, line);

    d->last = line;

    switch(d->mode)
    {
        case RBE_STEP:
            return true;
        case RBE_PROCEDURE_STEP:
            return depth <= d->depth || breakpoint;
        default:
            return breakpoint;
    }
}

const rbf_line *rbe_debug_line(const rbf_program *prog, const rbir_program *ir, uint32_t stmt)
{
    if(!ir || stmt >= ir->nstmts) return NULL;

    const rbir_stmt *s = &ir->stmts[stmt];

    if(s->proc >= prog->nprocs || s->line >= prog->procs[s->proc]->nlines) return NULL;

    return prog->procs[s->proc]->lines[s->line];
}

/** Whether two slots are the same variable or temporary, with the same storage. */
static bool same_slot(const rbir_slot *a, const rbir_slot *b)
{
    return a->type == b->type && a->etype == b->etype && a->flags == b->flags && a->size == b->size &&
           a->name == b->name && a->utype == b->utype;
}

/** Whether the program checked again keeps every slot of the old one where it was. */
static bool same_layout(const rbir_program *old, const rbir_program *new, uint32_t irproc)
{
    if(new->nprocs != old->nprocs || new->nglobals < old->nglobals) return false;

    for(uint32_t i = 0; i < old->nglobals; i++)
        if(!same_slot(&old->globals[i], &new->globals[i])) return false;

    for(uint32_t p = 0; p < old->nprocs; p++)
    {
        const rbir_proc *a = old->procs[p], *b = new->procs[p];

        if(b->nslots < a->nslots || (p != irproc && b->nslots != a->nslots)) return false;

        for(uint32_t i = 0; i < a->nslots; i++)
            if(!same_slot(&a->slots[i], &b->slots[i])) return false;
    }

    return true;
}

/** Where the line goes in a procedure: before its END SUB or END FUNCTION, at the end of the module. */
static uint32_t insertion_point(const rbf_program *prog, const rbf_proc *proc)
{
    if(proc == prog->procs[0]) return proc->nlines;

    for(uint32_t l = proc->nlines; l > 0; l--)
    {
        char text[64];

        rbf_line_list(proc->lines[l - 1], prog->names, text, sizeof(text));

        const char *p = text;

        while(*p == ' ') p++;

        if(!strncmp(p, "END SUB", 7) || !strncmp(p, "END FUNCTION", 12)) return l - 1;
    }

    return proc->nlines;
}

rbe_imm_status rbe_debug_immediate(rbf_program *prog, const rbir_program *old, uint32_t proc, uint32_t irproc,
                                   const char *text, size_t len, rbir_program **out, uint32_t *first, uint32_t *last,
                                   rbc_error *err)
{
    *out = NULL;

    if(proc >= prog->nprocs) return RBE_IMM_ERROR;

    rbf_proc *p  = prog->procs[proc];
    uint32_t  at = insertion_point(prog, p);

    if(!rbf_program_insert_line(prog, p, at, text, len)) return RBE_IMM_NO_MEMORY;

    if(!rbf_program_insert_line(prog, p, at + 1, "STOP", 4))
    {
        rbf_program_delete_line(p, at);
        return RBE_IMM_NO_MEMORY;
    }

    rbir_program  *ir     = NULL;
    rbe_imm_status status = RBE_IMM_OK;

    if(!rbc_check(prog, &ir, err))
        status = err->msg == RBC_MSG_OUT_OF_MEMORY ? RBE_IMM_NO_MEMORY : RBE_IMM_ERROR;
    else if(!same_layout(old, ir, irproc))
        status = RBE_IMM_NEW_SLOTS;
    else
    {
        bool found = false;

        for(uint32_t i = 0; i < ir->nstmts; i++)
            if(ir->stmts[i].proc == proc && ir->stmts[i].line == at && ir->stmts[i].irproc == irproc)
            {
                if(!found) *first = i;

                *last = i;
                found = true;
            }

        if(!found) status = RBE_IMM_EMPTY;
    }

    rbf_program_delete_line(p, at + 1);
    rbf_program_delete_line(p, at);

    if(status != RBE_IMM_OK)
    {
        rbir_program_free(ir);
        return status;
    }

    *out = ir;
    return RBE_IMM_OK;
}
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
 * @file image.c
 * @brief The program section: the IR written into it and read back, the section opened, and the frames' layout.
 *
 * The IR is written as it is in memory: counts, then the arrays of instructions, slots, constants, statements, DATA
 * items, bounds and user types, which are plain structures of fixed-size fields. RBASIC.EXE writes it and RBRT.EXE
 * reads it, both built for DOS64 from the same sources, and the section's version tells a mismatch.
 */

#include "comp/internal.h"

#include <stdlib.h>
#include <string.h>

/* ---- Frames ----------------------------------------------------------------------------------------------------- */

size_t rbx_slot_extra(const rbir_slot *s)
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

rbx_layout rbx_frame_layout(const rbir_proc *proc)
{
    rbx_layout l     = {0};
    uint32_t   nargs = 0;
    for(uint32_t i = 0; i < proc->ncode; i++)
        if(proc->code[i].op == RBIR_CALL && (uint32_t)proc->code[i].b > nargs) nargs = (uint32_t)proc->code[i].b;
    l.out   = (16 + 8 * nargs + 15) & ~15u;
    l.cells = (proc->nslots ? proc->nslots : 1) * 16;
    for(uint32_t i = 0; i < proc->nslots; i++) l.extra += (uint32_t)rbx_slot_extra(&proc->slots[i]);
    l.extra  = (l.extra + 15) & ~15u;
    l.record = l.cells + l.extra;
    l.frame  = l.out + l.record + (((uint32_t)sizeof(rbx_frame) + 15) & ~15u);
    // RSP is 8 bytes off 16 after the call, RBP's push and R13's: the frame leaves it aligned
    l.frame += 8;
    return l;
}

/* ---- The IR ----------------------------------------------------------------------------------------------------- */

typedef struct
{
    uint8_t *p;
    size_t   len, cap;
    bool     oom;
} writer;

static void put(writer *w, const void *data, size_t n)
{
    if(w->oom || !n) return;
    if(w->len + n > w->cap)
    {
        size_t cap = w->cap ? w->cap : 4096;
        while(cap < w->len + n) cap *= 2;
        uint8_t *p = realloc(w->p, cap);
        if(!p)
        {
            w->oom = true;
            return;
        }
        w->p   = p;
        w->cap = cap;
    }
    memcpy(w->p + w->len, data, n);
    w->len += n;
}

static void put32(writer *w, uint32_t v) { put(w, &v, sizeof v); }

uint8_t *rbx_ir_save(const rbir_program *p, size_t *size)
{
    writer w = {0};
    put32(&w, p->nprocs);
    for(uint32_t i = 0; i < p->nprocs; i++)
    {
        const rbir_proc *r = p->procs[i];
        put32(&w, r->name);
        put32(&w, r->kind | (uint32_t)r->rtype << 8);
        put32(&w, r->nparams);
        put32(&w, r->result);
        put32(&w, r->source);
        put32(&w, r->nslots);
        put32(&w, r->ncode);
        put(&w, r->slots, (size_t)r->nslots * sizeof *r->slots);
        put(&w, r->code, (size_t)r->ncode * sizeof *r->code);
    }
    put32(&w, p->nglobals);
    put(&w, p->globals, (size_t)p->nglobals * sizeof *p->globals);
    put32(&w, p->nconsts);
    put(&w, p->consts, (size_t)p->nconsts * sizeof *p->consts);
    put32(&w, p->npool);
    put(&w, p->pool, p->npool);
    put32(&w, p->nstmts);
    put(&w, p->stmts, (size_t)p->nstmts * sizeof *p->stmts);
    put32(&w, p->ndata);
    put(&w, p->data, (size_t)p->ndata * sizeof *p->data);
    put32(&w, p->nbounds);
    put(&w, p->bounds, (size_t)p->nbounds * sizeof *p->bounds);
    put32(&w, p->nutypes);
    for(uint32_t i = 0; i < p->nutypes; i++)
    {
        const rbir_utype *u = &p->utypes[i];
        put32(&w, u->name);
        put32(&w, u->size);
        put32(&w, u->nelements);
        put(&w, u->elements, (size_t)u->nelements * sizeof *u->elements);
    }
    if(w.oom)
    {
        free(w.p);
        return NULL;
    }
    *size = w.len;
    return w.p;
}

typedef struct
{
    const uint8_t *p;
    size_t         len, at;
    bool           bad;
} reader;

static bool get(reader *r, void *out, size_t n)
{
    if(r->bad || n > r->len - r->at)
    {
        r->bad = true;
        return false;
    }
    if(n) memcpy(out, r->p + r->at, n);
    r->at += n;
    return true;
}

static uint32_t get32(reader *r)
{
    uint32_t v = 0;
    get(r, &v, sizeof v);
    return v;
}

/** An array of @p n items of @p size bytes from the reader, from malloc(); its capacity n. */
static void *get_array(reader *r, uint32_t n, size_t size, uint32_t *cap)
{
    if(r->bad || (n && (size_t)n > (r->len - r->at) / size))
    {
        r->bad = true;
        return NULL;
    }
    void *a = malloc(n ? (size_t)n * size : 1);
    if(!a)
    {
        r->bad = true;
        return NULL;
    }
    get(r, a, (size_t)n * size);
    if(cap) *cap = n;
    return a;
}

rbir_program *rbx_ir_load(const uint8_t *data, size_t size)
{
    reader        r = {data, size, 0, false};
    rbir_program *p = rbir_program_new();
    if(!p) return NULL;
    uint32_t nprocs = get32(&r);
    for(uint32_t i = 0; i < nprocs && !r.bad; i++)
    {
        uint32_t name = get32(&r), kind = get32(&r);
        uint32_t idx = rbir_add_proc(p, (uint8_t)kind, name);
        if(idx == UINT32_MAX)
        {
            r.bad = true;
            break;
        }
        rbir_proc *proc = p->procs[idx];
        proc->rtype     = (uint8_t)(kind >> 8);
        proc->nparams   = get32(&r);
        proc->result    = get32(&r);
        proc->source    = get32(&r);
        proc->nslots    = get32(&r);
        proc->ncode     = get32(&r);
        proc->slots     = get_array(&r, proc->nslots, sizeof *proc->slots, &proc->cslots);
        proc->code      = get_array(&r, proc->ncode, sizeof *proc->code, &proc->ccode);
        if(r.bad) { proc->nslots = proc->ncode = 0; }
    }
    p->nglobals = get32(&r);
    p->globals  = get_array(&r, p->nglobals, sizeof *p->globals, &p->cglobals);
    p->nconsts  = get32(&r);
    p->consts   = get_array(&r, p->nconsts, sizeof *p->consts, &p->cconsts);
    p->npool    = get32(&r);
    p->pool     = get_array(&r, p->npool, 1, &p->cpool);
    p->nstmts   = get32(&r);
    p->stmts    = get_array(&r, p->nstmts, sizeof *p->stmts, &p->cstmts);
    p->ndata    = get32(&r);
    p->data     = get_array(&r, p->ndata, sizeof *p->data, &p->cdata);
    p->nbounds  = get32(&r);
    p->bounds   = get_array(&r, p->nbounds, sizeof *p->bounds, &p->cbounds);
    uint32_t nu = get32(&r);
    for(uint32_t i = 0; i < nu && !r.bad; i++)
    {
        uint32_t idx = rbir_add_utype(p, get32(&r));
        if(idx == UINT32_MAX)
        {
            r.bad = true;
            break;
        }
        rbir_utype *u = &p->utypes[idx];
        u->size       = get32(&r);
        u->nelements  = get32(&r);
        u->elements   = get_array(&r, u->nelements, sizeof *u->elements, NULL);
        if(r.bad) u->nelements = 0;
    }
    if(r.bad || p->nprocs == 0)
    {
        rbir_program_free(p);
        return NULL;
    }
    return p;
}

/* ---- The section ------------------------------------------------------------------------------------------------ */

bool rbx_image_open(rbx_image *img, const uint8_t *section, size_t size)
{
    memset(img, 0, sizeof *img);
    rbx_header h;
    if(size < sizeof h) return false;
    memcpy(&h, section, sizeof h);
    if(memcmp(h.magic, RBX_MAGIC, sizeof h.magic) || h.version != RBX_VERSION || h.size > size) return false;
    if(h.frame_record != sizeof(rbx_frame) || h.array_size != sizeof(rbir_array)) return false;
    if(h.code > h.size || h.code_size > h.size - h.code || h.exit >= h.code_size || h.ir > h.size ||
       h.ir_size > h.size - h.ir || h.names > h.size || h.names_size > h.size - h.names || h.offsets > h.size)
        return false;
    img->header = (const rbx_header *)section;
    img->code   = section + h.code;
    img->ir     = rbx_ir_load(section + h.ir, h.ir_size);
    if(!img->ir) return false;
    // The offsets: each procedure's instructions, and one past its last
    size_t need = 0;
    for(uint32_t i = 0; i < img->ir->nprocs; i++) need += (size_t)img->ir->procs[i]->ncode + 1;
    img->offsets = malloc(img->ir->nprocs * sizeof *img->offsets);
    if(!img->offsets || need > (h.size - h.offsets) / sizeof(uint32_t))
    {
        rbx_image_close(img);
        return false;
    }
    const uint32_t *o = (const uint32_t *)(section + h.offsets);
    for(uint32_t i = 0; i < img->ir->nprocs; i++)
    {
        img->offsets[i] = o;
        o += img->ir->procs[i]->ncode + 1;
    }
    // The names: the source's, then the program's procedures'
    const char *n = (const char *)section + h.names, *end = n + h.names_size;
    if(h.names_size == 0 || end[-1] != 0)
    {
        rbx_image_close(img);
        return false;
    }
    img->name = n;
    n += strlen(n) + 1;
    uint32_t count = 0;
    for(const char *q = n; q < end; q += strlen(q) + 1) count++;
    img->procs = malloc((count ? count : 1) * sizeof *img->procs);
    if(!img->procs)
    {
        rbx_image_close(img);
        return false;
    }
    for(; n < end; n += strlen(n) + 1) img->procs[img->nprocs++] = n;
    return true;
}

void rbx_image_close(rbx_image *img)
{
    rbir_program_free(img->ir);
    free(img->offsets);
    free(img->procs);
    memset(img, 0, sizeof *img);
}
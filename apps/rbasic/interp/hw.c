// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file hw.c
 * @brief The interpreter's hardware functions: PEEK, POKE, DEF SEG, VARPTR, VARSEG, SADD, BLOAD, BSAVE, INP, OUT,
 *        WAIT, STICK, STRIG, PEN and CALL ABSOLUTE on the model of the PC (hw/hw.h, D327).
 *
 * The model reaches a program's variables through blocks the machine gives it: a variable's storage, which is already
 * in QBasic's layout (an INTEGER's 2 bytes, a LONG's 4, IEEE 754 SINGLE and DOUBLE, a fixed-length string's or a
 * record's bytes), or a string's descriptor, which the model shows as QBasic's 4 bytes. An array is one block, its
 * elements one after another, which the model puts in a segment of its own unless it holds strings, as QBasic does;
 * VARPTR of an element is then its offset in its array's block. The block goes when its storage does (ERASE, REDIM, a
 * procedure's return), which rbi_hw_release tells the model. VARPTR, VARSEG and SADD are INTEGERs, as QBasic's are:
 * an offset from 8000h on is negative.
 */

#include "interp/internal.h"

#include "common/errors.h"

#include <stdlib.h>
#include <string.h>

/** The bytes a value of a slot's type takes in QBasic's layout; @p width is a FIX's width or a REC's size. */
static size_t layout_size(rbir_type t, uint32_t width)
{
    switch(t)
    {
        case RBIR_I16:
            return 2;
        case RBIR_I32:
        case RBIR_F32:
        case RBIR_STR:
            return 4;
        case RBIR_FIX:
        case RBIR_REC:
            return width;
        default:
            return 8;
    }
}

/** The storage an ARG by reference names: a slot's cell, or the bytes a FIX's, REC's or ARR's slot points to. */
static void *ref_addr(rbi_machine *m, const rbir_insn *a)
{
    rbir_type t = (rbir_type)a->t;
    return t == RBIR_FIX || t == RBIR_REC || t == RBIR_ARR ? rbi_obj(m, a->a) : rbi_addr(m, a->a);
}

/**
 * The block of a variable or an array (@p holder) and where in it the value @p value names is: the bytes of a
 * variable or a record, or an array's elements.
 */
static int block_of(rbi_machine *m, const rbir_insn *holder, const rbir_insn *value, rbhw_block *b, size_t *offset)
{
    uint8_t *at = ref_addr(m, value);
    if(holder->t == RBIR_ARR)
    {
        const rbir_array *a = rbi_obj(m, holder->a);
        if(!a->data) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
        bool strings = a->etype == RBIR_STR;
        b->host      = a->data;
        b->kind      = strings ? RBHW_STRINGS : RBHW_BYTES;
        b->size      = (size_t)a->count * (strings ? 4 : a->esize);
        b->far       = !strings;
        *offset      = (size_t)(at - (uint8_t *)a->data);
        if(strings) *offset = *offset / sizeof(rbrt_str) * 4;
        return RB_OK;
    }
    b->host = ref_addr(m, holder);
    b->kind = holder->t == RBIR_STR ? RBHW_STRINGS : RBHW_BYTES;
    b->size = layout_size((rbir_type)holder->t, (uint32_t)holder->c);
    b->far  = false;
    *offset = holder->t == RBIR_STR ? 0 : (size_t)(at - (uint8_t *)b->host);
    return RB_OK;
}

static int where(rbi_machine *m, uint32_t pc, bool segment, void *dst)
{
    rbhw_block b;
    size_t     offset;
    int        err = block_of(m, rbi_arg(m, pc, 0), rbi_arg(m, pc, 1), &b, &offset);
    if(err) return err;
    uint16_t seg, ptr;
    err = rbhw_varptr(m->hw, &b, offset, &seg, &ptr);
    if(err) return err;
    *(int16_t *)dst = (int16_t)(segment ? seg : ptr);
    return RB_OK;
}

/** A file's name, as a C string from malloc(); NULL if out of memory. */
static char *path_of(const rbrt_str *s)
{
    char *p = malloc((size_t)s->len + 1);
    if(!p) return NULL;
    if(s->len) memcpy(p, s->data, s->len);
    p[s->len] = 0;
    return p;
}

static int call_absolute(rbi_machine *m, const rbir_insn *in, uint32_t pc)
{
    size_t      argc = (size_t)(in->c - 1) / 2;
    rbhw_block  lb[8];
    rbhw_arg    la[8];
    rbhw_block *blocks = argc <= 8 ? lb : malloc(argc * sizeof *blocks);
    rbhw_arg   *args   = argc <= 8 ? la : malloc(argc * sizeof *args);
    int         err    = blocks && args ? RB_OK : RB_ERR_OUT_OF_MEMORY;
    for(size_t i = 0; i < argc && !err; i++)
    {
        const rbir_insn *value = rbi_arg(m, pc, 2 + 2 * (uint32_t)i);
        err                    = block_of(m, rbi_arg(m, pc, 1 + 2 * (uint32_t)i), value, &blocks[i], &args[i].offset);
        args[i].block          = &blocks[i];
        args[i].size           = layout_size((rbir_type)value->t, (uint32_t)value->c);
    }
    if(!err) err = rbhw_call_absolute(m->hw, rbi_num_arg(m, pc, 0).l, argc, args);
    if(blocks != lb) free(blocks);
    if(args != la) free(args);
    return err;
}

static long long_arg(rbi_machine *m, uint32_t pc, uint32_t i) { return rbi_num_arg(m, pc, i).l; }

static int int_result(int err, rb_integer v, void *dst)
{
    if(!err) *(int16_t *)dst = v;
    return err;
}

/** Ctrl+Break in WAIT or CALL ABSOLUTE's code: the program stops at the next statement, as at any other. */
static int taken_break(rbi_machine *m, int err)
{
    if(err != RBHW_BREAK) return err;
    m->brk = true;
    return RB_OK;
}

int rbi_runtime_hw(rbi_machine *m, const rbir_insn *in, uint32_t pc, void *dst)
{
    rb_integer v = 0;
    switch((rbir_rt)in->b)
    {
        case RBIR_RT_PEEK:
            return int_result(rbhw_peek(m->hw, long_arg(m, pc, 0), &v), v, dst);
        case RBIR_RT_POKE:
            return rbhw_poke(m->hw, long_arg(m, pc, 0), long_arg(m, pc, 1));
        case RBIR_RT_DEF_SEG:
            return rbhw_def_seg(m->hw, rbi_int_arg(m, pc, 0) != 0, long_arg(m, pc, 1));
        case RBIR_RT_VARPTR:
        case RBIR_RT_VARSEG:
            return where(m, pc, in->b == RBIR_RT_VARSEG, dst);
        case RBIR_RT_SADD:
            *(int16_t *)dst = (int16_t)rbrt_sadd(&m->heap, rbi_addr(m, rbi_arg(m, pc, 0)->a));
            return RB_OK;
        case RBIR_RT_BLOAD:
        case RBIR_RT_BSAVE:
        {
            char *path = path_of(rbi_str_arg(m, pc, 0));
            if(!path) return RB_ERR_OUT_OF_MEMORY;
            int err =
                in->b == RBIR_RT_BLOAD
                    ? rbhw_bload(m->hw, m->io.host, m->io.ctx, path, rbi_int_arg(m, pc, 1) != 0, long_arg(m, pc, 2))
                    : rbhw_bsave(m->hw, m->io.host, m->io.ctx, path, long_arg(m, pc, 1), long_arg(m, pc, 2));
            free(path);
            return err;
        }
        case RBIR_RT_INP:
            return int_result(rbhw_inp(m->hw, long_arg(m, pc, 0), &v), v, dst);
        case RBIR_RT_OUT:
            return rbhw_out(m->hw, long_arg(m, pc, 0), long_arg(m, pc, 1));
        case RBIR_RT_WAIT:
            return taken_break(m, rbhw_wait(m->hw, long_arg(m, pc, 0), long_arg(m, pc, 1), long_arg(m, pc, 2)));
        case RBIR_RT_STICK:
            return int_result(rbhw_stick(m->hw, rbi_int_arg(m, pc, 0), &v), v, dst);
        case RBIR_RT_STRIG:
            return int_result(rbhw_strig(m->hw, rbi_int_arg(m, pc, 0), &v), v, dst);
        case RBIR_RT_PEN:
            return int_result(rbhw_pen(rbi_int_arg(m, pc, 0), &v), v, dst);
        case RBIR_RT_CALL_ABSOLUTE:
            return taken_break(m, call_absolute(m, in, pc));
        default:
            return RB_ERR_INTERNAL;
    }
}

int rbi_hw_varptr(rbi_machine *m, const rbir_insn *a, uint16_t *offset)
{
    rbhw_block b;
    size_t     at;
    uint16_t   seg;
    int        err = block_of(m, a, a, &b, &at);
    return err ? err : rbhw_varptr(m->hw, &b, at, &seg, offset);
}

void rbi_hw_release(rbi_machine *m, const void *low, const void *high)
{
    if(m->hw) rbhw_release_range(m->hw, low, high);
}

rbhw *rbi_hw(rbi_machine *m) { return m->hw; }
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file runtime.c
 * @brief The interpreter's runtime functions: PRINT and INPUT on the console, and the string and number functions.
 *
 * PRINT formats each item (a number is STR$'s text and a space) and hands it to the console (screen/text.h), which
 * places it as QBasic 1.1 does: items that do not fit, commas' zones, TAB and SPC (D324). INPUT and LINE INPUT read
 * with the console's line editor, which asks again with "Redo from start" when what is typed does not fit the
 * variables. The functions of the other parts are in parts.c.
 */

#include "interp/internal.h"

#include "common/errors.h"
#include "screen/text.h"

#include <stdlib.h>
#include <string.h>

/* ---- Arguments -------------------------------------------------------------------------------------------------- */

const rbir_insn *rbi_arg(rbi_machine *m, uint32_t pc, uint32_t i) { return &m->frame->proc->code[pc + 1 + i]; }

rbrt_num rbi_num_arg(rbi_machine *m, uint32_t pc, uint32_t i)
{
    const rbir_insn *a = rbi_arg(m, pc, i);
    return rbi_num(m, a->a, (rbir_type)a->t);
}

int rbi_int_arg(rbi_machine *m, uint32_t pc, uint32_t i)
{
    rbrt_num n = rbi_num_arg(m, pc, i);
    return n.type == RB_INTEGER ? n.i : n.type == RB_LONG ? n.l : (int)rbrt_value(n);
}

double rbi_dbl_arg(rbi_machine *m, uint32_t pc, uint32_t i) { return rbrt_value(rbi_num_arg(m, pc, i)); }

rbrt_str *rbi_str_arg(rbi_machine *m, uint32_t pc, uint32_t i) { return rbi_addr(m, rbi_arg(m, pc, i)->a); }

rb_type rbi_basic_type(rbir_type t)
{
    switch(t)
    {
        case RBIR_I16:
            return RB_INTEGER;
        case RBIR_I32:
            return RB_LONG;
        case RBIR_DBL:
            return RB_DOUBLE;
        case RBIR_STR:
        case RBIR_FIX:
            return RB_STRING;
        default:
            return RB_SINGLE;
    }
}

/* ---- The far heap: FRE(-1) and SETMEM ------------------------------------------------------------------------- */

int32_t rbi_far_free(const rbi_machine *m)
{
    size_t used = m->far_bytes + m->far_given + m->far_lost;
    return used >= RBI_FAR_MEMORY ? 0 : (int32_t)(RBI_FAR_MEMORY - used);
}

int32_t rbi_setmem(rbi_machine *m, int32_t change)
{
    // QBasic moves the heap's top by whole paragraphs, never above where it started, and never so low that less than
    // RBI_FAR_LEAST bytes are left for arrays: the top then stops at the paragraph above, and what that rounding
    // takes stays lost to the arrays until the program ends
    int64_t step = ((int64_t)(change < 0 ? -(int64_t)change : change) + 15) & ~(int64_t)15;
    if(change > 0)
        m->far_given = (int64_t)m->far_given > step ? m->far_given - (size_t)step : 0;
    else if(change < 0)
    {
        if(step > (int64_t)rbi_far_free(m) - RBI_FAR_LEAST)
        {
            size_t least = RBI_FAR_LEAST + RBI_FAR_OVERHEAD + m->far_bytes + m->far_lost;
            m->far_lost += ((least + 15) & ~(size_t)15) - least;
            size_t used  = m->far_bytes + m->far_lost + RBI_FAR_LEAST;
            m->far_given = used >= RBI_FAR_MEMORY ? 0 : RBI_FAR_MEMORY - used;
        }
        else
            m->far_given += (size_t)step;
    }
    return (int32_t)(RBI_FAR_MEMORY + RBI_FAR_OVERHEAD - m->far_given);
}

static void sink_screen(void *ctx, const uint8_t *data, size_t len)
{
    rbi_machine *m = ctx;
    rbs_write(&m->con, data, len);
}

/* ---- INPUT ------------------------------------------------------------------------------------------------------ */

int rbi_assign_text(rbi_machine *m, const rbir_insn *a, const uint8_t *text, size_t len)
{
    switch((rbir_type)a->t)
    {
        case RBIR_STR:
            return rbrt_str_set(&m->heap, rbi_addr(m, a->a), text, len);
        case RBIR_FIX:
        {
            rbrt_str v = rbrt_str_view(text, len);
            rbrt_fixed_assign(rbi_obj(m, a->a), (size_t)a->c, &v);
            return RB_OK;
        }
        default:
        {
            rbrt_num n;
            int      err = rbrt_input_number(text, len, rbi_basic_type((rbir_type)a->t), &n);
            if(err) return err;
            return rbi_set_num(m, a->a, (rbir_type)a->t, n);
        }
    }
}

int rbi_assign_number(rbi_machine *m, const rbir_insn *a, rbrt_num n)
{ return rbi_set_num(m, a->a, (rbir_type)a->t, n); }

static int input(rbi_machine *m, const rbir_insn *in, uint32_t pc, bool line)
{
    // The prompt is copied first: the editor does not allocate, but the descriptor may be a temporary's
    rbrt_str *prompt = rbi_str_arg(m, pc, 0);
    int       flags  = rbi_int_arg(m, pc, 1);
    uint8_t   p[RBS_LINE_MAX + 1];
    size_t    plen = prompt->len < sizeof p ? prompt->len : sizeof p;
    if(plen) memcpy(p, prompt->data, plen);
    bool same = (flags & RBIR_INPUT_SEMI) != 0;
    if(line)
    {
        const uint8_t *text;
        size_t         len;
        int            err = rbs_line_input(&m->con, plen ? p : NULL, plen, same, &text, &len);
        if(err == RBS_BREAK) return RBI_DO_BREAK_NEXT;
        if(err) return err;
        return rbi_assign_text(m, rbi_arg(m, pc, 2), text, len);
    }
    uint32_t        nvars = (uint32_t)in->c - 2;
    rb_type         types[RBS_FIELDS_MAX];
    rbs_input_value values[RBS_FIELDS_MAX];
    if(nvars > RBS_FIELDS_MAX) return RB_ERR_INTERNAL;
    for(uint32_t i = 0; i < nvars; i++) types[i] = rbi_basic_type((rbir_type)rbi_arg(m, pc, 2 + i)->t);
    int err = rbs_input(&m->con, plen ? p : NULL, plen, !(flags & RBIR_INPUT_NOQUESTION), same, nvars, types, values);
    if(err == RBS_BREAK) return RBI_DO_BREAK;
    if(err) return err;
    for(uint32_t i = 0; i < nvars; i++)
    {
        const rbir_insn *a = rbi_arg(m, pc, 2 + i);
        err                = types[i] == RB_STRING ? rbi_assign_text(m, a, values[i].text, values[i].length)
                                                   : rbi_assign_number(m, a, values[i].number);
        if(err) return err;
    }
    return RB_OK;
}

/* ---- The functions ---------------------------------------------------------------------------------------------- */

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

static int runtime(rbi_machine *m, const rbir_insn *in, uint32_t pc);

int rbi_runtime(rbi_machine *m, const rbir_insn *in, uint32_t pc)
{
    int err = runtime(m, in, pc);
    if(graphics_rt(in->b)) rbhw_graphics_used(m->hw);
    return err;
}

static int runtime(rbi_machine *m, const rbir_insn *in, uint32_t pc)
{
    void *dst = in->a != RBIR_NO_OP ? rbi_addr(m, in->a) : NULL;
    switch((rbir_rt)in->b)
    {
        case RBIR_RT_UNSUPPORTED:
            return RB_ERR_ADVANCED_FEATURE;
        case RBIR_RT_PRINT_NUM:
        {
            char   text[RBRT_NUMBER_TEXT_MAX + 1];
            size_t len;
            int    err = rbrt_number_text(rbi_num_arg(m, pc, 0), text, &len);
            if(err) return err;
            text[len++] = ' ';
            rbs_print_item(&m->con, (const uint8_t *)text, len);
            return RB_OK;
        }
        case RBIR_RT_PRINT_STR:
        {
            rbrt_str *s = rbi_str_arg(m, pc, 0);
            rbs_print_item(&m->con, s->data, s->len);
            return RB_OK;
        }
        case RBIR_RT_PRINT_COMMA:
            rbs_print_comma(&m->con);
            return RB_OK;
        case RBIR_RT_PRINT_TAB:
            rbs_print_tab(&m->con, rbi_int_arg(m, pc, 0));
            return RB_OK;
        case RBIR_RT_PRINT_SPC:
            rbs_print_spc(&m->con, rbi_int_arg(m, pc, 0));
            return RB_OK;
        case RBIR_RT_PRINT_END:
            rbs_print_end(&m->con);
            return RB_OK;
        case RBIR_RT_USING_BEGIN:
        {
            rbrt_str *f    = rbi_str_arg(m, pc, 0);
            uint8_t  *copy = malloc(f->len ? f->len : 1);
            if(!copy) return RB_ERR_OUT_OF_MEMORY;
            if(f->len) memcpy(copy, f->data, f->len);
            free((void *)m->using.format);
            m->using.format = NULL;
            int err         = rbrt_using_begin(&m->using, copy, f->len);
            if(err)
            {
                // A format that fails is not kept: the machine would free it again
                free(copy);
                m->using.format = NULL;
            }
            return err;
        }
        case RBIR_RT_USING_NUM:
        case RBIR_RT_USING_STR:
        case RBIR_RT_USING_END:
        {
            rbrt_sink sink = {sink_screen, m};
            int       err  = RB_OK;
            if(m->using_to > 0)
                err = rbio_sink_begin(&m->io, m->using_to, &sink);
            else if(m->using_to < 0)
                sink = (rbrt_sink){rbi_lprint_sink, m};
            if(err) return err;
            if(in->b == RBIR_RT_USING_NUM)
                err = rbrt_using_number(&m->using, rbi_num_arg(m, pc, 0), &sink);
            else if(in->b == RBIR_RT_USING_STR)
            {
                rbrt_str *s = rbi_str_arg(m, pc, 0);
                err         = rbrt_using_string(&m->using, s->data, s->len, &sink);
            }
            else
            {
                rbrt_using_end(&m->using, &sink);
                free((void *)m->using.format);
                m->using.format = NULL;
            }
            if(m->using_to > 0)
            {
                int e2 = rbio_sink_end(&m->io, m->using_to);
                if(!err) err = e2;
            }
            if(in->b == RBIR_RT_USING_END)
            {
                if(!err && rbi_int_arg(m, pc, 0))
                {
                    if(m->using_to > 0)
                        err = rbio_print_newline(&m->io, m->using_to);
                    else if(m->using_to < 0)
                        err = rbi_lprint(m, (const uint8_t *)"\r\n", 2);
                    else
                        rbs_print_end(&m->con);
                }
                m->using_to = 0;
            }
            return err;
        }
        case RBIR_RT_INPUT:
            return input(m, in, pc, false);
        case RBIR_RT_LINE_INPUT:
            return input(m, in, pc, true);
        case RBIR_RT_LEFT:
            return rbrt_left(&m->heap, dst, rbi_str_arg(m, pc, 0), rbi_int_arg(m, pc, 1));
        case RBIR_RT_RIGHT:
            return rbrt_right(&m->heap, dst, rbi_str_arg(m, pc, 0), rbi_int_arg(m, pc, 1));
        case RBIR_RT_MID:
            return rbrt_mid(&m->heap, dst, rbi_str_arg(m, pc, 0), rbi_int_arg(m, pc, 1), rbi_int_arg(m, pc, 2));
        case RBIR_RT_INSTR:
            return rbrt_instr(rbi_str_arg(m, pc, 1), rbi_str_arg(m, pc, 2), rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_LCASE:
            return rbrt_lcase(&m->heap, dst, rbi_str_arg(m, pc, 0));
        case RBIR_RT_UCASE:
            return rbrt_ucase(&m->heap, dst, rbi_str_arg(m, pc, 0));
        case RBIR_RT_LTRIM:
            return rbrt_ltrim(&m->heap, dst, rbi_str_arg(m, pc, 0));
        case RBIR_RT_RTRIM:
            return rbrt_rtrim(&m->heap, dst, rbi_str_arg(m, pc, 0));
        case RBIR_RT_SPACE:
            return rbrt_space(&m->heap, dst, rbi_int_arg(m, pc, 0));
        case RBIR_RT_STRING_CODE:
            return rbrt_string_code(&m->heap, dst, rbi_int_arg(m, pc, 0), rbi_int_arg(m, pc, 1));
        case RBIR_RT_STRING_CHAR:
            return rbrt_string_char(&m->heap, dst, rbi_int_arg(m, pc, 0), rbi_str_arg(m, pc, 1));
        case RBIR_RT_CHR:
            return rbrt_chr(&m->heap, dst, rbi_int_arg(m, pc, 0));
        case RBIR_RT_ASC:
            return rbrt_asc(rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_LEN:
            *(int16_t *)dst = (int16_t)rbi_str_arg(m, pc, 0)->len;
            return RB_OK;
        case RBIR_RT_STR:
            return rbrt_str_number(&m->heap, dst, rbi_num_arg(m, pc, 0));
        case RBIR_RT_VAL:
            return rbrt_val_string(rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_HEX:
            return rbrt_hex_string(&m->heap, dst, rbi_num_arg(m, pc, 0));
        case RBIR_RT_OCT:
            return rbrt_oct_string(&m->heap, dst, rbi_num_arg(m, pc, 0));
        case RBIR_RT_MKI:
            return rbrt_mki(&m->heap, dst, (rb_integer)rbi_int_arg(m, pc, 0));
        case RBIR_RT_MKL:
            return rbrt_mkl(&m->heap, dst, rbi_num_arg(m, pc, 0).l);
        case RBIR_RT_MKS:
        case RBIR_RT_MKSMBF:
        {
            rb_single f;
            int       err = rbrt_to_single(rbrt_value(rbi_num_arg(m, pc, 0)), &f);
            if(err) return err;
            return in->b == RBIR_RT_MKS ? rbrt_mks(&m->heap, dst, f) : rbrt_mksmbf(&m->heap, dst, f);
        }
        case RBIR_RT_MKD:
            return rbrt_mkd(&m->heap, dst, rbi_num_arg(m, pc, 0).d);
        case RBIR_RT_MKDMBF:
            return rbrt_mkdmbf(&m->heap, dst, rbi_num_arg(m, pc, 0).d);
        case RBIR_RT_CVI:
            return rbrt_cvi(rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_CVL:
            return rbrt_cvl(rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_CVS:
        case RBIR_RT_CVSMBF:
        {
            rb_single f;
            int       err =
                in->b == RBIR_RT_CVS ? rbrt_cvs(rbi_str_arg(m, pc, 0), &f) : rbrt_cvsmbf(rbi_str_arg(m, pc, 0), &f);
            if(!err) *(double *)dst = f;
            return err;
        }
        case RBIR_RT_CVD:
            return rbrt_cvd(rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_CVDMBF:
            return rbrt_cvdmbf(rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_MID_ASSIGN:
        case RBIR_RT_LSET:
        case RBIR_RT_RSET:
        {
            const rbir_insn *t = rbi_arg(m, pc, 0);
            rbrt_str         target;
            if(t->t == RBIR_FIX)
                target = rbrt_str_view(rbi_obj(m, t->a), (size_t)t->c);
            else
                target = *(rbrt_str *)rbi_addr(m, t->a);
            if(in->b == RBIR_RT_MID_ASSIGN)
                return rbrt_mid_assign(&target, rbi_int_arg(m, pc, 1), rbi_int_arg(m, pc, 2), rbi_str_arg(m, pc, 3));
            if(in->b == RBIR_RT_LSET)
                rbrt_lset(&target, rbi_str_arg(m, pc, 1));
            else
                rbrt_rset(&target, rbi_str_arg(m, pc, 1));
            return RB_OK;
        }
        case RBIR_RT_RND:
            *(double *)dst = rbrt_rnd(&m->rnd);
            return RB_OK;
        case RBIR_RT_RND_ARG:
            *(double *)dst = rbrt_rnd_arg(&m->rnd, (rb_single)rbrt_value(rbi_num_arg(m, pc, 0)));
            return RB_OK;
        case RBIR_RT_RANDOMIZE:
            rbrt_randomize(&m->rnd, rbrt_value(rbi_num_arg(m, pc, 0)));
            return RB_OK;
        case RBIR_RT_TIMER:
        {
            rb_single f;
            rbrt_to_single(rbs_timer(&m->con), &f);
            *(double *)dst = f;
            return RB_OK;
        }
        case RBIR_RT_POS:
            *(int16_t *)dst = (int16_t)rbs_pos(&m->con);
            return RB_OK;
        case RBIR_RT_INKEY:
        {
            uint8_t key[2];
            size_t  n;
            rbs_inkey(&m->con, key, &n);
            return rbrt_str_set(&m->heap, dst, key, n);
        }
        case RBIR_RT_FRE:
        {
            // FRE(-1) is the memory left for arrays, FRE(-2) the stack left, any other number the string space's
            double n = rbi_dbl_arg(m, pc, 0);
            if(n == -1)
                *(int32_t *)dst = rbi_far_free(m);
            else if(n == -2)
                *(int32_t *)dst = m->stack_size ? m->stack_size - RBI_STACK_USED : RBI_STACK_FREE;
            else
            {
                if(rbhw_strings_corrupt(m->hw)) return RBI_ERR_STRING_SPACE_CORRUPT;
                *(int32_t *)dst = (int32_t)rbrt_heap_collect(&m->heap);
            }
            return RB_OK;
        }
        case RBIR_RT_CLEAR:
        {
            // Not in a procedure, nor in a handler run from one; the stack's size is read before the cells go
            for(const rbi_frame *f = m->frame; f && f != m->main; f = f->caller)
                if(f->kind == RBI_FRAME_PROC) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            bool    sized = rbi_int_arg(m, pc, 0) != 0;
            int32_t size  = rbi_num_arg(m, pc, 1).l;
            rbi_clear(m, true);
            if(sized)
            {
                if(size < 0) return RBI_ERR_OUT_OF_STACK;
                if(size > 32767) return RB_ERR_OVERFLOW;
                m->stack_size = size;
            }
            return RBI_DO_CLEAR;
        }
        case RBIR_RT_RUN:
            m->run_pc = (uint32_t)rbi_arg(m, pc, 0)->a;
            return RBI_DO_RUN;
        case RBIR_RT_RUN_FILE:
        case RBIR_RT_CHAIN:
        {
            rbrt_str *name = rbi_str_arg(m, pc, 0);
            char     *copy = malloc((size_t)name->len + 1);
            if(!copy) return RB_ERR_OUT_OF_MEMORY;
            if(name->len) memcpy(copy, name->data, name->len);
            copy[name->len] = 0;
            if(memchr(copy, 0, name->len) != NULL || name->len == 0)
            {
                free(copy);
                return RB_ERR_BAD_FILE_NAME;
            }
            free(m->chain_name);
            m->chain_name = copy;
            m->chain_keep = in->b == RBIR_RT_CHAIN;
            return RBI_DO_CHAIN;
        }
        case RBIR_RT_SETMEM:
            *(int32_t *)dst = rbi_setmem(m, rbi_num_arg(m, pc, 0).l);
            return RB_OK;
        case RBIR_RT_FRE_STR:
            if(rbhw_strings_corrupt(m->hw)) return RBI_ERR_STRING_SPACE_CORRUPT;
            *(int32_t *)dst = (int32_t)rbrt_heap_collect(&m->heap);
            return RB_OK;
        default:
            return rbi_runtime_parts(m, in, pc, dst);
    }
}
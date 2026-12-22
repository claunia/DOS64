// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fast.c
 * @brief The interpreter's fast forms of instructions: each instruction of the IR classified once, when the machine is
 *        made, so that the loop runs the common ones on their types without the runtime's general numbers (D332).
 *
 * The IR stays what the checker made and the compiler reads; the machine keeps beside each procedure's code a byte an
 * instruction, its fast form (RBI_F_*), or RBI_F_SLOW for the instructions the loop runs as before. A fast form is
 * chosen only where its result is the general path's in every case: the same overflow, the same rounding, the same
 * zero without a sign.
 */

#include "interp/internal.h"

#include <stdlib.h>

static bool is_float(uint8_t t) { return t == RBIR_SNG || t == RBIR_DBL; }

/** The fast form of BIN: an operator on INTEGERs, LONGs, or SINGLEs and DOUBLEs being computed. */
static uint8_t bin_form(const rbir_insn *in)
{
    rbrt_op op = (rbrt_op)in->x;
    if(in->t == RBIR_I16 || in->t == RBIR_I32)
    {
        bool l = in->t == RBIR_I32;
        if(op >= RBRT_EQ && op <= RBRT_GE && in->t2 == RBIR_I16)
            return (uint8_t)((l ? RBI_F_EQ32 : RBI_F_EQ16) + (op - RBRT_EQ));
        if(in->t2 != in->t) return RBI_F_SLOW;
        switch(op)
        {
            case RBRT_ADD:
                return l ? RBI_F_ADD32 : RBI_F_ADD16;
            case RBRT_SUB:
                return l ? RBI_F_SUB32 : RBI_F_SUB16;
            case RBRT_MUL:
                return l ? RBI_F_MUL32 : RBI_F_MUL16;
            case RBRT_AND:
                return l ? RBI_F_AND32 : RBI_F_AND16;
            case RBRT_OR:
                return l ? RBI_F_OR32 : RBI_F_OR16;
            case RBRT_XOR:
                return l ? RBI_F_XOR32 : RBI_F_XOR16;
            default:
                return RBI_F_SLOW;
        }
    }
    if(!is_float(in->t)) return RBI_F_SLOW;
    if(op >= RBRT_EQ && op <= RBRT_GE && in->t2 == RBIR_I16) return (uint8_t)(RBI_F_EQD + (op - RBRT_EQ));
    if(in->t2 != in->t) return RBI_F_SLOW;
    switch(op)
    {
        case RBRT_ADD:
            return RBI_F_ADDD;
        case RBRT_SUB:
            return RBI_F_SUBD;
        case RBRT_MUL:
            return RBI_F_MULD;
        case RBRT_DIV:
            return RBI_F_DIVD;
        default:
            return RBI_F_SLOW;
    }
}

static bool is_number(uint8_t t)
{ return t == RBIR_I16 || t == RBIR_I32 || t == RBIR_SNG || t == RBIR_DBL || t == RBIR_F32; }

static uint8_t mov_form(const rbir_insn *in)
{
    if(!is_number(in->t) || !is_number(in->t2)) return RBI_F_SLOW;
    if(in->t == in->t2)
    {
        switch(in->t)
        {
            case RBIR_I16:
                return RBI_F_MOV2;
            case RBIR_I32:
                return RBI_F_MOV4;
            case RBIR_F32:
                return RBI_F_MOVF;
            default:
                return RBI_F_MOV8;
        }
    }
    uint8_t t = in->t, f = in->t2;
    if(t == RBIR_I16 && f == RBIR_I32) return RBI_F_I16_I32;
    if(t == RBIR_I32 && f == RBIR_I16) return RBI_F_I32_I16;
    if(is_float(t) && f == RBIR_I16) return RBI_F_D_I16;
    if(is_float(t) && f == RBIR_I32) return RBI_F_D_I32;
    if(t == RBIR_F32 && is_float(f)) return RBI_F_F32_D;
    if(t == RBIR_SNG && f == RBIR_F32) return RBI_F_S_F32;
    if(t == RBIR_DBL && f == RBIR_F32) return RBI_F_D_F32;
    return RBI_F_MOVN;
}

static uint8_t form(const rbir_insn *in)
{
    switch((rbir_opcode)in->op)
    {
        case RBIR_STMT:
            return RBI_F_STMT;
        case RBIR_NOP:
        case RBIR_ARG:
            return RBI_F_NOP;
        case RBIR_JMP:
            return RBI_F_JMP;
        case RBIR_JZ:
        case RBIR_JNZ:
            if(in->t != RBIR_I16) return RBI_F_SLOW;
            return in->op == RBIR_JZ ? RBI_F_JZ16 : RBI_F_JNZ16;
        case RBIR_LDK:
            return in->t == RBIR_I16   ? RBI_F_LDK2
                   : in->t == RBIR_I32 ? RBI_F_LDK4
                   : is_float(in->t)   ? RBI_F_LDK8
                                       : RBI_F_SLOW;
        case RBIR_MOV:
            return mov_form(in);
        case RBIR_BIN:
            return bin_form(in);
        case RBIR_ELEM:
            return in->x == 1 ? RBI_F_ELEM1 : RBI_F_SLOW;
        case RBIR_FLD:
            return RBI_F_FLD;
        case RBIR_RT:
            return in->b == RBIR_RT_LEN && in->a != RBIR_NO_OP ? RBI_F_LEN : RBI_F_SLOW;
        default:
            return RBI_F_SLOW;
    }
}

uint8_t **rbi_fast_forms(const rbir_program *prog)
{
    uint8_t **forms = calloc(prog->nprocs ? prog->nprocs : 1, sizeof *forms);
    if(!forms) return NULL;
    for(uint32_t p = 0; p < prog->nprocs; p++)
    {
        const rbir_proc *proc = prog->procs[p];
        forms[p]              = malloc(proc->ncode ? proc->ncode : 1);
        if(!forms[p])
        {
            rbi_fast_free(forms, prog->nprocs);
            return NULL;
        }
        for(uint32_t i = 0; i < proc->ncode; i++) forms[p][i] = form(&proc->code[i]);
    }
    return forms;
}

void rbi_fast_free(uint8_t **forms, uint32_t n)
{
    if(!forms) return;
    for(uint32_t p = 0; p < n; p++) free(forms[p]);
    free(forms);
}
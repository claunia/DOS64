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
 * @file x64.h
 * @brief The x86-64 instructions RBASIC's compiler writes: a buffer of code and an encoder of the few forms it uses.
 *
 * Memory operands are a base register and a displacement; registers are numbered as the processor numbers them, RAX 0
 * to R15 15, and XMM0 to XMM15 the same. Jumps and calls are rel32, their target filled in when it is known.
 */

#ifndef RBASIC_COMP_X64_H
#define RBASIC_COMP_X64_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum
{
    RBX_RAX,
    RBX_RCX,
    RBX_RDX,
    RBX_RBX,
    RBX_RSP,
    RBX_RBP,
    RBX_RSI,
    RBX_RDI,
    RBX_R8,
    RBX_R9,
    RBX_R10,
    RBX_R11,
    RBX_R12,
    RBX_R13,
    RBX_R14,
    RBX_R15,
};

/** The conditions of Jcc and SETcc. */
enum
{
    RBX_CC_O,
    RBX_CC_NO,
    RBX_CC_B,
    RBX_CC_AE,
    RBX_CC_E,
    RBX_CC_NE,
    RBX_CC_BE,
    RBX_CC_A,
    RBX_CC_S,
    RBX_CC_NS,
    RBX_CC_P,
    RBX_CC_NP,
    RBX_CC_L,
    RBX_CC_GE,
    RBX_CC_LE,
    RBX_CC_G,
};

/** A buffer of code that grows; oom once memory ran out, after which nothing more is written. */
typedef struct
{
    uint8_t *p;
    size_t   len;
    size_t   cap;
    bool     oom;
} rbx_code;

void rbx_byte(rbx_code *c, uint8_t b);
void rbx_u32(rbx_code *c, uint32_t v);
void rbx_u64(rbx_code *c, uint64_t v);
/** Writes a rel32 at @p at that reaches @p target, both offsets in the buffer. */
void rbx_patch(rbx_code *c, size_t at, size_t target);

/* The general forms. @p pfx is a mandatory prefix (0x66, 0xF2, 0xF3) or 0; @p op one or two opcode bytes (0x0F
 * first). */
void rbx_rm(rbx_code *c, uint8_t pfx, bool w, uint16_t op, int reg, int base, int32_t disp);
void rbx_rr(rbx_code *c, uint8_t pfx, bool w, uint16_t op, int reg, int rm);

/* Moves */
void   rbx_load32(rbx_code *c, int reg, int base, int32_t disp);   ///< mov r32, [m]
void   rbx_load64(rbx_code *c, int reg, int base, int32_t disp);   ///< mov r64, [m]
void   rbx_loads16(rbx_code *c, int reg, int base, int32_t disp);  ///< movsx r32, word [m]
void   rbx_loads32(rbx_code *c, int reg, int base, int32_t disp);  ///< movsxd r64, dword [m]
void   rbx_store16(rbx_code *c, int reg, int base, int32_t disp);  ///< mov [m], r16
void   rbx_store32(rbx_code *c, int reg, int base, int32_t disp);  ///< mov [m], r32
void   rbx_store64(rbx_code *c, int reg, int base, int32_t disp);  ///< mov [m], r64
void   rbx_store_imm16(rbx_code *c, int base, int32_t disp, int16_t v);
void   rbx_store_imm32(rbx_code *c, int base, int32_t disp, int32_t v);
void   rbx_mov_imm32(rbx_code *c, int reg, uint32_t v);  ///< mov r32, imm32
void   rbx_mov_imm64(rbx_code *c, int reg, uint64_t v);  ///< mov r64, imm64
void   rbx_mov64(rbx_code *c, int dst, int src);         ///< mov r64, r64
void   rbx_lea(rbx_code *c, int reg, int base, int32_t disp);
/** lea r64, [rip + rel32]: returns where the rel32 is, for rbx_patch(). */
size_t rbx_lea_rip(rbx_code *c, int reg);

/* Arithmetic on registers, 32 bits or 64 with @p w */
void rbx_alu(rbx_code *c, uint8_t op, bool w, int dst, int src);  ///< op 0x01 add, 0x29 sub, 0x21 and, 0x09 or, 0x31
                                                                  ///< xor, 0x39 cmp, 0x85 test: dst op= src
void rbx_imul(rbx_code *c, bool w, int dst, int src);
void rbx_cmp_imm(rbx_code *c, bool w, int reg, int32_t v);
void rbx_add_imm(rbx_code *c, bool w, int reg, int32_t v);
void rbx_unary(rbx_code *c, bool w, int ext, int reg);    ///< F7 /ext: 2 not, 3 neg, 7 idiv
void rbx_movsx16(rbx_code *c, int dst, int src);          ///< movsx r32, r16
void rbx_movsxd(rbx_code *c, int dst, int src);           ///< movsxd r64, r32
void rbx_setcc(rbx_code *c, int cc, int reg8);            ///< setcc r8 (AL, CL, DL, BL)
void rbx_movzx8(rbx_code *c, int dst, int src8);          ///< movzx r32, r8
void rbx_bt(rbx_code *c, int ext, int reg, uint8_t bit);  ///< 0F BA /ext ib, 64 bits: 5 bts, 6 btr, 7 btc

/* SSE2 */
void rbx_sse_rm(rbx_code *c, uint8_t pfx, uint8_t op, bool w, int xmm, int base, int32_t disp);
void rbx_sse_rr(rbx_code *c, uint8_t pfx, uint8_t op, bool w, int xmm, int rm);

/* Control */
size_t rbx_jmp(rbx_code *c);          ///< jmp rel32: returns where the rel32 is
size_t rbx_jcc(rbx_code *c, int cc);  ///< jcc rel32
size_t rbx_call(rbx_code *c);         ///< call rel32
void   rbx_call_mem(rbx_code *c, int base, int32_t disp);
void   rbx_jmp_reg(rbx_code *c, int reg);
void   rbx_push(rbx_code *c, int reg);
void   rbx_pop(rbx_code *c, int reg);

#endif
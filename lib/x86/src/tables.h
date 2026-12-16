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
 * @file tables.h
 * @brief The x86 opcode tables that decoding and assembling share.
 *
 * Each entry is "MNEMONIC|OPERANDS|FLAGS". Operands are the Intel manuals' notation: a letter for how the operand is
 * encoded (E r/m, G reg, I immediate, J relative, M memory, O offset, S segment, C control, D debug, R register from
 * r/m, Z register in the opcode, V/W/U XMM, P/Q/N MMX) and the size (b, w, d, q, v, z, y, x, t, p); fixed operands are
 * named (AL, rAX, eAX, DX, 1, ST, STi, ES...). Flags: i64 invalid in 64-bit code, o64 only there, d64 64-bit operands
 * by default there, f64 always 64-bit there, w1 VEX.W set, w0 VEX.W clear, l0 VEX.L clear, sw the last two operands
 * swapped by VEX.W. A mnemonic "A/B/C" is chosen by the operand size (16, 32, 64), "@A/B/C" by the address size, "A~B"
 * A for memory and B for registers, "A^B" A without W (REX.W or VEX.W) and B with it.
 *
 * VEX operands: H the register in VEX.vvvv (Hm only in the register form), B a general register there, L the register
 * in the immediate's high four bits, K memory with a vector of dword (Kd) or qword (Kq) indices (VSIB), T an AMX tile
 * in ModRM.reg (Tr), ModRM.rm (Tm) or VEX.vvvv (Th), Y memory that takes a SIB byte; x is 16 or 32 bytes by VEX.L, xq
 * that with VEX.W and 16 without it, qq always 32 and dq always 16. "#n" sends to group n (by ModRM.reg), "$n" to SSE
 * entry n (by the 66, F3 or F2 prefix), "!n" to the special table n (by ModRM.rm, for register forms).
 */

#ifndef DOS64_X86_TABLES_H
#define DOS64_X86_TABLES_H

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
    const char *memory[8];     ///< By ModRM.reg when ModRM.mod is not 3.
    const char *registers[8];  ///< When it is; NULL entries take the memory form's.
} x86_group;

/** An SSE opcode's forms: no prefix, 66, F3, F2. */
typedef struct
{
    const char *forms[4];
} x86_sse;

extern const char *const x86_one_byte[256];
extern const char *const x86_two_byte[256];
extern const x86_group   x86_groups[];
extern const x86_sse     x86_sse_forms[];
extern const char *const x86_special[][8];
extern const char *const x86_fpu_memory[8][8];     ///< D8 to DF, ModRM.reg, memory forms.
extern const char *const x86_fpu_register[8][64];  ///< D8 to DF, ModRM 0C0h to 0FFh.
extern const char *const x86_three_byte_38[256];
extern const char *const x86_three_byte_3a[256];
extern const char *const x86_vex_only[3][256];  ///< VEX maps 1 (0F), 2 (0F 38) and 3 (0F 3A).
extern const char *const x86_xop[3][256];       ///< AMD's XOP maps 8, 9 and 10.

/**
 * The VEX form of a legacy SSE entry: V before the name and, where the instruction takes one, VEX.vvvv's register
 * (H) after the destination. False when the entry has none: MMX, XMM0 implied, general registers only, SHA.
 */
bool x86_vexify(const char *entry, char *out, size_t size);

extern const unsigned x86_group_count, x86_sse_count, x86_special_count;

#endif  // DOS64_X86_TABLES_H
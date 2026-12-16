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
 * by default there, f64 always 64-bit there. A mnemonic "A/B/C" is chosen by the operand size (16, 32, 64), "@A/B/C" by
 * the address size. "#n" sends to group n (by ModRM.reg), "$n" to SSE entry n (by the 66, F3 or F2 prefix), "!n"
 * to the special table n (by ModRM.rm, for register forms).
 */

#ifndef DOS64_X86_TABLES_H
#define DOS64_X86_TABLES_H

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

extern const unsigned x86_group_count, x86_sse_count, x86_special_count;

#endif  // DOS64_X86_TABLES_H
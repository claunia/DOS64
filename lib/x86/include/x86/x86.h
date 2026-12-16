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
 * @file x86.h
 * @brief x86 instructions for DEBUG: decoding them to text, and assembling text to them.
 *
 * One table of opcodes serves both ways. It holds the general-purpose instructions of the 8086 to x86-64, the
 * system ones, the x87 and the MMX, SSE and SSE2 ones, in 16-, 32- and 64-bit code. Text is in DEBUG's style: Intel
 * order, capitals, hexadecimal numbers without a suffix, a mnemonic padded to eight columns.
 */

#ifndef DOS64_X86_X86_H
#define DOS64_X86_X86_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define X86_MAX_LENGTH 15

    /** What an instruction does to the flow of the program, for DEBUG's P and T. */
    typedef enum
    {
        X86_FLOW_NONE,
        X86_FLOW_JUMP,       ///< JMP: goes to its target.
        X86_FLOW_BRANCH,     ///< Jcc, LOOP, JCXZ: goes to its target or on.
        X86_FLOW_CALL,       ///< CALL: P steps over it.
        X86_FLOW_RETURN,     ///< RET, IRET.
        X86_FLOW_INTERRUPT,  ///< INT, INT3, INTO, SYSCALL: P steps over it.
        X86_FLOW_REPEAT,     ///< A string instruction with REP: P steps over it.
    } x86_flow;

    /** A memory operand, for DEBUG to show what it holds. */
    typedef struct
    {
        bool     present;
        uint8_t  size;     ///< Bytes, 0 when the instruction does not say.
        int8_t   base;     ///< Register number (0 RAX ... 15 R15), -1 for none.
        int8_t   index;    ///< Register number, -1 for none.
        uint8_t  scale;    ///< 1, 2, 4 or 8.
        int8_t   segment;  ///< 0 ES ... 5 GS, -1 for the default.
        bool     rip;      ///< RIP-relative: address is the address itself.
        int64_t  displacement;
        uint64_t address;  ///< RIP-relative operands' address.
    } x86_memory;

    typedef struct
    {
        uint8_t    length;  ///< Bytes, 1 to 15.
        bool       valid;   ///< False for bytes that are no instruction: the text is a DB.
        char       text[128];
        x86_flow   flow;
        bool       has_target;
        uint64_t   target;  ///< Of a direct jump, branch or call.
        x86_memory memory;
    } x86_instruction;

    /**
     * Decodes one instruction at @p address from at most @p size bytes of @p code, in @p mode 16, 32 or 64 bits. Bytes
     * that are no instruction, or one cut short, decode as one byte, a DB.
     */
    void x86_decode(const uint8_t *code, size_t size, uint64_t address, int mode, x86_instruction *out);

    /**
     * Assembles one instruction of @p text, as DEBUG's A command takes it, to be placed at @p address: its bytes go to
     * @p out, at most X86_MAX_LENGTH. DB and DW lists, which may be longer, take up to @p capacity bytes.
     * @return The length, or 0 with why in @p error.
     */
    size_t x86_assemble(const char *text, uint64_t address, int mode, uint8_t *out, size_t capacity,
                        const char **error);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_X86_X86_H
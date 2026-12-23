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
 * @file cfi.h
 * @brief Call frame information (.eh_frame and .debug_frame) and walking the stack with it, for DEBUG.
 *
 * A cfi_table is one section of one module, given as bytes with where they are in the running program, so that the
 * reader depends on no model of the program: the caller says how its addresses moved (bias) and gives a memory
 * reader for indirect pointers. Its CIEs and FDEs are read, the FDE of an address found (through .eh_frame_hdr's
 * table, an index sorted once, or a scan), and the FDE's CFA program run up to the address to give the row of rules
 * that holds there (cfi_row_at()).
 *
 * The unwinder (cfi_step()) takes a frame's registers and gives its caller's: through the CFI of whichever module
 * holds the address, as a callback finds it (a program's, a DLL's, the C library linked into either), or, where no
 * module has CFI for it, through the frame pointer chain, which the frame says. The end of the stack is recognised: a
 * return address the CFI makes undefined (crt1's entry), a return address of 0 (the slot the kernel leaves above the
 * entry), or a frame pointer of 0.
 *
 * Registers are DWARF's numbers (dwexpr.h): 0 to 15 the general registers, 16 the return address (a frame's RIP) and
 * 17 to 32 XMM0 to XMM15, which the Windows x64 convention DOS64 programs follow preserves from XMM6 up.
 */

#ifndef DOS64_DEBUG_CFI_H
#define DOS64_DEBUG_CFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dwexpr.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define CFI_REGS 33  ///< The registers unwound: DWARF 0 to 32.

/** Registers preserved across a call by DOS64's convention (Windows x64): RBX, RBP, RSI, RDI, RSP, R12-R15, XMM6-15. */
#define CFI_PRESERVED_DOS64 (0xF0F8ull | (0x3FFull << 23))
/** And by System V's, for the host's tests: RBX, RBP, RSP, R12-R15. */
#define CFI_PRESERVED_SYSV  0xF0C8ull

    typedef enum
    {
        CFI_OK = 0,
        CFI_END,          ///< The stack ends here: the frame has no caller.
        CFI_NOT_FOUND,    ///< No FDE covers the address; no frame pointer chain goes on.
        CFI_MALFORMED,    ///< The section, an entry or a program is not valid.
        CFI_UNSUPPORTED,  ///< An augmentation, an encoding or an operation DEBUG does not know.
        CFI_MEMORY,       ///< Memory the rules need could not be read.
        CFI_REGISTER,     ///< A register the rules need is not known in this frame.
        CFI_NO_MEMORY,    ///< Allocating the index failed.
    } cfi_status;

    /** A frame's registers: each little-endian, 8 bytes for general registers, 16 for XMM ones, and whether known. */
    typedef struct cfi_regs
    {
        uint8_t  value[CFI_REGS][16];
        uint64_t known;  ///< Bit n: register n is known.
    } cfi_regs;

    void cfi_regs_set(cfi_regs *regs, unsigned reg, uint64_t value);
    bool cfi_regs_get(const cfi_regs *regs, unsigned reg, uint64_t *value);

    typedef bool (*cfi_read_memory_fn)(void *user, uint64_t address, void *buffer, size_t size);

    typedef struct cfi_index_entry
    {
        uint64_t begin;
        uint64_t end;
        uint64_t offset;  ///< The FDE's offset in the section.
    } cfi_index_entry;

    /** One section of call frame information, of one module. */
    typedef struct cfi_table
    {
        const uint8_t     *data;
        size_t             size;
        bool               eh;       ///< .eh_frame (GCC's format, pointer encodings) rather than .debug_frame.
        uint64_t           address;  ///< Where data[0] is in the running program, for pc-relative pointers.
        /**
         * Added to absolute addresses read from the section (.debug_frame's, and .eh_frame's absptr ones, which DOS64's
         * images use): where the module is less where it was linked, when the bytes are the file's. Bytes read from the
         * running program have been relocated by the loader already: 0 then for .eh_frame (but not for .debug_frame,
         * which is not loaded).
         */
        uint64_t           bias;
        uint64_t           text_base;  ///< For DW_EH_PE_textrel.
        uint64_t           data_base;  ///< For DW_EH_PE_datarel (the .eh_frame_hdr's address on ELF).
        const uint8_t     *hdr;        ///< Optional .eh_frame_hdr, with its binary search table.
        size_t             hdr_size;
        uint64_t           hdr_address;
        void              *user;
        cfi_read_memory_fn read_memory;  ///< Optional: for DW_EH_PE_indirect pointers.
        cfi_index_entry   *index;        ///< Built by cfi_table_index(), sorted by begin.
        size_t             index_count;
    } cfi_table;

    typedef struct cfi_cie
    {
        uint64_t       offset;
        uint8_t        version;
        const char    *augmentation;
        uint8_t        address_size;
        uint8_t        segment_size;
        uint64_t       code_align;
        int64_t        data_align;
        uint32_t       ra_reg;
        uint8_t        fde_encoding;           ///< 'R', or absptr.
        uint8_t        lsda_encoding;          ///< 'L', or DW_EH_PE_omit.
        bool           has_augmentation_data;  ///< 'z'.
        bool           signal_frame;           ///< 'S'.
        bool           has_personality;
        uint64_t       personality;           ///< 'P': the personality routine (its address, after indirection).
        bool           personality_indirect;  ///< personality is the address of its pointer, which could not be read.
        const uint8_t *instructions;
        size_t         instructions_size;
    } cfi_cie;

    typedef struct cfi_fde
    {
        uint64_t       offset;
        cfi_cie        cie;
        uint64_t       pc_begin;
        uint64_t       pc_end;
        bool           has_lsda;
        uint64_t       lsda;
        const uint8_t *instructions;
        size_t         instructions_size;
    } cfi_fde;

    /** Reads the CIE or FDE at offset; *is_cie says which, and *next is where the next entry starts. */
    cfi_status cfi_read_entry(const cfi_table *table, uint64_t offset, bool *is_cie, cfi_cie *cie, cfi_fde *fde,
                              uint64_t *next);

    /** Builds the table's index of FDEs, sorted by address, for cfi_find_fde(). Not needed with a .eh_frame_hdr. */
    cfi_status cfi_table_index(cfi_table *table);
    void       cfi_table_free(cfi_table *table);

    /** Finds the FDE that covers pc: through the index, the .eh_frame_hdr, or else by reading every entry. */
    cfi_status cfi_find_fde(const cfi_table *table, uint64_t pc, cfi_fde *fde);

    typedef enum
    {
        CFI_RULE_UNSPECIFIED,     ///< Not mentioned: kept if the convention preserves it.
        CFI_RULE_UNDEFINED,       ///< Not recoverable; for the return address, the end of the stack.
        CFI_RULE_SAME,            ///< Unchanged.
        CFI_RULE_OFFSET,          ///< Saved at CFA + offset.
        CFI_RULE_VAL_OFFSET,      ///< Is CFA + offset.
        CFI_RULE_REGISTER,        ///< In register reg (for the CFA: reg + offset).
        CFI_RULE_EXPRESSION,      ///< Saved at the address the expression gives, with the CFA pushed first.
        CFI_RULE_VAL_EXPRESSION,  ///< Is the value the expression gives (for the CFA: the CFA itself).
    } cfi_rule_kind;

    typedef struct cfi_rule
    {
        cfi_rule_kind  kind;
        uint32_t       reg;
        int64_t        offset;
        const uint8_t *expr;
        size_t         size;
    } cfi_rule;

    /** The rules that hold from begin to end: the CFA (REGISTER or VAL_EXPRESSION) and each register's. */
    typedef struct cfi_row
    {
        uint64_t begin;
        uint64_t end;
        cfi_rule cfa;
        cfi_rule regs[CFI_REGS];
        uint32_t ra_reg;
        uint64_t args_size;  ///< DW_CFA_GNU_args_size.
    } cfi_row;

    /** Runs the CIE's and the FDE's programs up to pc and gives the row that holds at pc. */
    cfi_status cfi_row_at(const cfi_table *table, const cfi_fde *fde, uint64_t pc, cfi_row *row);

    /** How a frame was found. */
    typedef enum
    {
        CFI_FRAME_START,          ///< The registers given: the stopped program's.
        CFI_FRAME_CFI,            ///< Unwound with call frame information.
        CFI_FRAME_FRAME_POINTER,  ///< Unwound through RBP, as no CFI covered its callee: it may be wrong.
    } cfi_frame_kind;

    typedef struct cfi_frame
    {
        cfi_regs       regs;  ///< regs[16] is the frame's RIP.
        uint64_t       pc;
        cfi_frame_kind kind;
        bool           exact;      ///< pc is where it stopped (frame 0, the caller of a signal frame), not a return.
        bool           cfa_known;  ///< Set by cfi_step() or cfi_frame_cfa().
        uint64_t       cfa;
    } cfi_frame;

    /** What the unwinder needs of the program. */
    typedef struct cfi_unwinder
    {
        void *user;
        bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size);
        /**
         * Finds the FDE for pc in whichever module holds it, and its table; false when none has one. cfi_find_fde() on
         * each table of the module whose image holds pc does it.
         */
        bool (*find_fde)(void *user, uint64_t pc, const cfi_table **table, cfi_fde *fde);
        uint64_t preserved;  ///< Registers a call preserves; CFI_PRESERVED_DOS64.
        uint64_t stack_low;  ///< Optional bounds of the stack (both 0: none): a frame outside them ends it.
        uint64_t stack_high;
    } cfi_unwinder;

    /** Starts a walk at the stopped program's registers (RIP in regs[16]). */
    void cfi_frame_start(cfi_frame *frame, const cfi_regs *regs);

    /** Gives the frame's CFA, for DW_OP_call_frame_cfa; with CFI only. */
    cfi_status cfi_frame_cfa(const cfi_unwinder *unwinder, cfi_frame *frame, uint64_t *cfa);

    /** Gives the frame's caller: CFI_OK, CFI_END at the end of the stack, or why the walk cannot go on. */
    cfi_status cfi_step(const cfi_unwinder *unwinder, cfi_frame *frame, cfi_frame *caller);

#ifdef __cplusplus
}
#endif

#endif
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
 * @file dwexpr.h
 * @brief DWARF expressions, locations and location lists, for DEBUG.
 *
 * An expression is evaluated to a location: an address in memory, a register, a value that is nowhere
 * (DW_OP_stack_value), bytes held in the expression (DW_OP_implicit_value), a pointer to an object that is nowhere
 * (DW_OP_implicit_pointer), nothing (an empty expression: optimized out), or something that cannot be known (an entry
 * value), and any of these in pieces. Everything the expression needs from the program comes through the callbacks
 * of a dwexpr_context, so the evaluator depends on no model of the program: memory, registers (by their DWARF
 * numbers), the frame base, the call frame's CFA, .debug_addr's entries, thread-local addresses, base types and
 * other DIEs' locations. A callback left NULL makes the operations that need it fail with DWEXPR_UNSUPPORTED.
 *
 * Location lists, DWARF 4's .debug_loc and DWARF 5's .debug_loclists, are walked through a dwloclist_context and give
 * the expression that holds at an address. The byte reader at the top is shared with the call frame reader (cfi.h).
 */

#ifndef DOS64_DEBUG_DWEXPR_H
#define DOS64_DEBUG_DWEXPR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Reads DWARF's little-endian data; a read past the end sets error and gives 0. */
    typedef struct dwreader
    {
        const uint8_t *start;  ///< Where the data starts, for offsets.
        const uint8_t *p;      ///< The next byte.
        const uint8_t *end;    ///< One past the last byte.
        bool           error;  ///< Set by the first read that does not fit.
    } dwreader;

    void        dwreader_init(dwreader *r, const uint8_t *data, size_t size);
    uint8_t     dwreader_u8(dwreader *r);
    uint16_t    dwreader_u16(dwreader *r);
    uint32_t    dwreader_u32(dwreader *r);
    uint64_t    dwreader_u64(dwreader *r);
    uint64_t    dwreader_unsigned(dwreader *r, unsigned size);  ///< 1, 2, 4 or 8 bytes.
    int64_t     dwreader_signed(dwreader *r, unsigned size);    ///< 1, 2, 4 or 8 bytes, sign extended.
    uint64_t    dwreader_uleb(dwreader *r);
    int64_t     dwreader_sleb(dwreader *r);
    const void *dwreader_skip(dwreader *r, uint64_t size);  ///< Gives where the bytes skipped start, or NULL.
    size_t      dwreader_offset(const dwreader *r);

    /** DWARF's register numbers on x86-64 (System V psABI, which DOS64's DWARF follows too). */
    enum
    {
        DW_X86_RAX    = 0,
        DW_X86_RDX    = 1,
        DW_X86_RCX    = 2,
        DW_X86_RBX    = 3,
        DW_X86_RSI    = 4,
        DW_X86_RDI    = 5,
        DW_X86_RBP    = 6,
        DW_X86_RSP    = 7,
        DW_X86_R8     = 8,
        DW_X86_R15    = 15,
        DW_X86_RA     = 16,  ///< The return address, the RIP of the frame.
        DW_X86_XMM0   = 17,
        DW_X86_XMM15  = 32,
        DW_X86_ST0    = 33,
        DW_X86_MM0    = 41,
        DW_X86_RFLAGS = 49,
        DW_X86_ES     = 50,  ///< Then CS, SS, DS, FS and GS.
        DW_X86_FSBASE = 58,
        DW_X86_GSBASE = 59,
        DW_X86_MXCSR  = 64,
    };

    typedef enum
    {
        DWEXPR_OK = 0,
        DWEXPR_MALFORMED,    ///< Truncated, an unknown operation or a branch out of the expression.
        DWEXPR_STACK,        ///< The stack under- or overflowed.
        DWEXPR_MEMORY,       ///< Memory could not be read or written.
        DWEXPR_REGISTER,     ///< A register is not known in this frame.
        DWEXPR_UNSUPPORTED,  ///< An operation DEBUG does not do, or whose callback is missing.
        DWEXPR_DIVIDE,       ///< Division by zero.
        DWEXPR_LIMIT,        ///< Too many operations (a loop) or pieces, or calls nested too deep.
        DWEXPR_UNAVAILABLE,  ///< The value is not there: optimized out, an entry value, no range of a list covers it.
    } dwexpr_status;

    /** What DW_OP_const_type, regval_type, deref_type and convert know of a base type. */
    typedef struct dwexpr_type
    {
        uint8_t encoding;  ///< DW_ATE_*.
        uint8_t size;      ///< In bytes, 1 to 8.
    } dwexpr_type;

#define DW_ATE_ADDRESS       0x01
#define DW_ATE_BOOLEAN       0x02
#define DW_ATE_FLOAT         0x04
#define DW_ATE_SIGNED        0x05
#define DW_ATE_SIGNED_CHAR   0x06
#define DW_ATE_UNSIGNED      0x07
#define DW_ATE_UNSIGNED_CHAR 0x08
// DW_ATE_UTF (0x10) is dbginfo.h's DW_ATE_UTF: a macro of that name here would break its enumeration where both are
// included, as DEBUG's expressions include them.

    /** What an expression asks of the program. Every callback gets user first and returns false when it cannot answer.
     */
    typedef struct dwexpr_context
    {
        void    *user;
        uint8_t  address_size;  ///< 8, or 4: the generic type's size and DW_OP_addr's.
        uint8_t  offset_size;   ///< 4 or 8: DWARF 32 or 64, for DW_OP_call_ref and DW_OP_implicit_pointer.
        uint8_t  version;       ///< The unit's DWARF version: 2 to 5 (DW_OP_implicit_pointer's reference size in 2).
        /** Added to the addresses DW_OP_addr and DW_OP_addrx give: where the image is less where it was linked. */
        uint64_t bias;
        bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size);
        /** Reads size bytes, little-endian, of a register by its DWARF number; 8 for general registers, up to 16. */
        bool (*read_register)(void *user, unsigned reg, void *buffer, size_t size);
        bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size);
        bool (*write_register)(void *user, unsigned reg, const void *buffer, size_t size);
        /** The function's frame base, for DW_OP_fbreg (see dwexpr_frame_base()). */
        bool (*frame_base)(void *user, uint64_t *value);
        /** The frame's canonical frame address, for DW_OP_call_frame_cfa (see cfi_frame's cfa). */
        bool (*call_frame_cfa)(void *user, uint64_t *value);
        /** .debug_addr's entry index of the unit, unbiased, for DW_OP_addrx, constx and the GNU forms. */
        bool (*debug_addr)(void *user, uint64_t index, uint64_t *value);
        /** The address of a thread-local variable at offset of the module's block, for DW_OP_form_tls_address. */
        bool (*tls_address)(void *user, uint64_t offset, uint64_t *address);
        /** The object DW_OP_push_object_address stands for. */
        bool (*object_address)(void *user, uint64_t *address);
        /** The base type DIE at a unit-relative offset, for the DWARF 5 typed operations. */
        bool (*base_type)(void *user, uint64_t die, dwexpr_type *type);
        /**
         * The DW_AT_location expression of a DIE, for DW_OP_call2, call4 (unit_relative) and call_ref; a DIE without
         * one gives size 0.
         */
        bool (*die_location)(void *user, uint64_t die, bool unit_relative, const uint8_t **expr, size_t *size);
    } dwexpr_context;

    typedef enum
    {
        DWLOC_EMPTY,             ///< No location: optimized out.
        DWLOC_MEMORY,            ///< At an address: value.
        DWLOC_REGISTER,          ///< In a register: value is its DWARF number.
        DWLOC_VALUE,             ///< The value itself, DW_OP_stack_value: value, size bytes of it.
        DWLOC_IMPLICIT,          ///< DW_OP_implicit_value's bytes: bytes, size.
        DWLOC_IMPLICIT_POINTER,  ///< A pointer to the object of DIE value (section offset), at byte offset.
        DWLOC_UNAVAILABLE,       ///< Not known here: an entry value.
    } dwloc_kind;

    typedef struct dwloc_piece
    {
        dwloc_kind     kind;
        uint64_t       value;
        int64_t        offset;
        const uint8_t *bytes;
        uint64_t       size;        ///< DWLOC_IMPLICIT's and DWLOC_VALUE's bytes.
        uint64_t       bit_size;    ///< The piece's size in bits; 0 when the location is not in pieces.
        uint64_t       bit_offset;  ///< DW_OP_bit_piece's offset into the register, value or memory.
    } dwloc_piece;

#define DWEXPR_STACK_MAX  64
#define DWEXPR_PIECES_MAX 16

    /** Where an object is: one location (count 1, bit_size 0), or count pieces in order from its first bit. */
    typedef struct dwloc
    {
        size_t      count;
        dwloc_piece pieces[DWEXPR_PIECES_MAX];
    } dwloc;

    /**
     * Evaluates an expression as a location description. initial are pushed first, the first at the bottom: the CFA for
     * the call frame information's expressions, an object's address for DW_AT_data_member_location.
     */
    dwexpr_status dwexpr_evaluate(const dwexpr_context *ctx, const uint8_t *expr, size_t size, const uint64_t *initial,
                                  size_t initial_count, dwloc *result);

    /** Evaluates an expression for its value: the top of the stack at its end (a memory location's address). */
    dwexpr_status dwexpr_value(const dwexpr_context *ctx, const uint8_t *expr, size_t size, const uint64_t *initial,
                               size_t initial_count, uint64_t *value);

    /**
     * Evaluates a DW_AT_frame_base: a register location gives the register's content (DW_OP_reg6 is RBP's value), a
     * memory location its address (DW_OP_call_frame_cfa is the CFA).
     */
    dwexpr_status dwexpr_frame_base(const dwexpr_context *ctx, const uint8_t *expr, size_t size, uint64_t *base);

    /** Reads size bytes of the object at a location, gathering its pieces. */
    dwexpr_status dwloc_read(const dwexpr_context *ctx, const dwloc *loc, void *buffer, size_t size);

    /** Writes size bytes of the object at a location, to memory and registers; values that are nowhere cannot be. */
    dwexpr_status dwloc_write(const dwexpr_context *ctx, const dwloc *loc, const void *buffer, size_t size);

    /** A location list: .debug_loc for units of DWARF 2 to 4, .debug_loclists for DWARF 5. */
    typedef struct dwloclist_context
    {
        const uint8_t *data;
        size_t         size;
        uint8_t        version;       ///< The unit's version.
        uint8_t        address_size;  ///< The unit's address size.
        uint64_t       base;          ///< The unit's base address, its DW_AT_low_pc, unbiased.
        uint64_t       bias;          ///< Added to every address the list gives.
        void          *user;
        bool (*debug_addr)(void *user, uint64_t index, uint64_t *value);  ///< As dwexpr_context's.
    } dwloclist_context;

    /** One entry of a location list: the expression for [begin, end), biased, or the default location. */
    typedef struct dwloclist_entry
    {
        uint64_t       begin;
        uint64_t       end;
        bool           is_default;  ///< DW_LLE_default_location: everywhere no other entry covers.
        const uint8_t *expr;
        size_t         size;
    } dwloclist_entry;

    /**
     * Reads the entry of the list at *offset and moves it to the next; base address entries are followed and not given.
     * Sets *done at the end of the list (DWEXPR_OK, no entry).
     */
    dwexpr_status dwloclist_next(dwloclist_context *ctx, uint64_t *offset, dwloclist_entry *entry, bool *done);

    /** Finds the expression of the list at offset that holds at pc (biased); DWEXPR_UNAVAILABLE when none does. */
    dwexpr_status dwloclist_find(const dwloclist_context *ctx, uint64_t offset, uint64_t pc, const uint8_t **expr,
                                 size_t *size);

    /**
     * Turns DW_FORM_loclistx's index into the list's offset in .debug_loclists, through the offsets table at the unit's
     * DW_AT_loclists_base; offset_size is 4 or 8 (DWARF 32 or 64).
     */
    dwexpr_status dwloclists_offset(const uint8_t *data, size_t size, uint64_t loclists_base, uint64_t index,
                                    uint8_t offset_size, uint64_t *offset);

#ifdef __cplusplus
}
#endif

#endif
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
 * @file crt.h
 * @brief What compiled code and RBASIC's runtime agree on: the program section, the table the code is given, the
 *        frames, and the runtime that runs a compiled program (D331).
 *
 * **The program section** starts with an rbx_header: the code, whose first bytes are the program's entry, the IR the
 * compiler read (serialized), the offset of every IR instruction's code in each procedure, and the names a run-time
 * error's message gives. The code is position-independent within the section and holds no absolute address.
 *
 * **The table.** The entry is called as `int entry(rbx_table *t)` by the System V convention. The code keeps the
 * table in R15, the global slots' cells in R14 and the running procedure's cells in R13; a slot is a 16-byte cell, as
 * in the interpreter, so that the runtime reads and writes the same cells. It calls the runtime's functions through
 * the table, `call [r15 + offset]`, with the table's rbx_ctx first. Each statement mark stores its statement's number
 * in the table. Functions that may change where the code goes on (errors, RESUME, RETURN, events, END) return an
 * address to jump to, 0 for none, and leave the stack pointer, the frame pointer and the cells to jump with in the
 * table.
 *
 * **Frames.** A procedure's frame, below its return address, its caller's RBP and R13, is: the arguments of the calls
 * it makes (the result's address, its type, then each argument's address), its cells, the memory its fixed-length
 * strings, records and array descriptors need, and the runtime's record of the call. rbx_frame_layout() gives it to
 * both the compiler and the runtime. The main module's cells are the interpreter's machine's.
 */

#ifndef RBASIC_COMP_CRT_H
#define RBASIC_COMP_CRT_H

#include "interp/interp.h"
#include "ir/ir.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * The calling convention of the code and of the runtime's functions it calls: System V's, as D319 says, whatever the
 * C compiler's own is (DOS64's programs are built with Microsoft's, as PE32+ images are).
 */
#define RBX_ABI __attribute__((sysv_abi))

#define RBX_MAGIC   "RBXPROG"  ///< The section's first 8 bytes, with its NUL
#define RBX_VERSION 1
#define RBX_SECTION ".rbprog"  ///< The section's name in the executable

    /** The program section's header. Offsets are from the section's start. */
    typedef struct
    {
        char     magic[8];
        uint32_t version;
        uint32_t size;   ///< The whole section's
        uint32_t flags;  ///< RBX_HF_*
        uint32_t code;   ///< The code: the entry is its first byte
        uint32_t code_size;
        uint32_t exit;  ///< The exit's offset in the code: where the program returns to the runtime
        uint32_t ir;    ///< The serialized IR
        uint32_t ir_size;
        uint32_t offsets;  ///< Each procedure's instructions' code offsets, uint32_t each, procedure after procedure
        uint32_t names;    ///< The source's name, then each procedure's of the program (rbf_program's), NUL-ended
        uint32_t names_size;
        uint32_t frame_record;  ///< sizeof(rbx_frame), which the compiler laid the frames out with
        uint32_t array_size;    ///< sizeof(rbir_array)
        uint32_t main_out;      ///< The main module's argument area: a handler run from a procedure takes it below
    } rbx_header;

#define RBX_HF_CHECKS 0x01  ///< Compiled with /D
#define RBX_HF_MARKS  0x02  ///< Its statement marks call the runtime

    /** The table the code is given in R15. Its offsets are the code's. */
    typedef struct rbx_table
    {
        void     *ctx;         ///< 0: the rbx_ctx, the runtime functions' first argument
        void     *globals;     ///< 8: the global slots' cells
        void     *main_cells;  ///< 16: the main module's cells
        uint32_t  stmt;        ///< 24: the statement the program is at, which its mark stores
        uint32_t  pad;
        uintptr_t jump_sp;     ///< 32: where a jump the runtime asks for puts RSP, RBP and R13
        uintptr_t jump_bp;     ///< 40
        void     *jump_cells;  ///< 48
        uintptr_t entry_sp;    ///< 56: RSP in the entry, where the exit returns from
        uintptr_t main_sp;     ///< 64: the main module's RSP and RBP at its statements
        uintptr_t main_bp;     ///< 72
        void     *fn[16];      ///< 80: the runtime's functions, RBX_FN_*
    } rbx_table;

#define RBX_T_CTX        0
#define RBX_T_GLOBALS    8
#define RBX_T_MAIN_CELLS 16
#define RBX_T_STMT       24
#define RBX_T_JUMP_SP    32
#define RBX_T_JUMP_BP    40
#define RBX_T_JUMP_CELLS 48
#define RBX_T_ENTRY_SP   56
#define RBX_T_MAIN_SP    64
#define RBX_T_MAIN_BP    72
#define RBX_T_FN         80

    /*
     * The runtime's functions in the table. Each takes the rbx_ctx first.
     *
     * EXEC (pc): runs instruction pc of the running procedure as the interpreter does: RT and the instructions the
     * code does not do itself. Returns QBasic's error number, 0 for none.
     * ENTER (proc, cells, args, sp, bp): sets up a procedure's frame: its cells zeroed, its parameters, its arrays.
     * Returns an error (Out of stack space, Out of memory) and then has made nothing.
     * LEAVE (): ends the running procedure's frame, its result moved to its caller's slot. Returns an error.
     * RAISE (err): the error of the statement the program is at. Returns where to go: the ON ERROR handler, or the
     * exit. MARK (stmt, pc): a statement mark: Ctrl+Break, the music, events. Returns where to go, 0 to go on. GOSUB
     * (pc): pushes the return to instruction pc. Returns an error. RETURN (label): RETURN, to the IR instruction label
     * of the running procedure, or -1. Returns where to go. RESUME (kind, label), ONERROR (label), END (kind): as the
     * IR's instructions. Return where to go, 0 to go on.
     */
#define RBX_FN_EXEC    0
#define RBX_FN_ENTER   1
#define RBX_FN_LEAVE   2
#define RBX_FN_RAISE   3
#define RBX_FN_MARK    4
#define RBX_FN_GOSUB   5
#define RBX_FN_RETURN  6
#define RBX_FN_RESUME  7
#define RBX_FN_ONERROR 8
#define RBX_FN_END     9
#define RBX_FN_COUNT   10

/** The error RAISE takes for Ctrl+Break: the program ends where it is. */
#define RBX_ERR_BREAK (-1)

    /** A procedure's frame, as both the compiler and the runtime lay it out. Sizes in bytes. */
    typedef struct
    {
        uint32_t out;     ///< The argument area at RSP: 16 bytes, then 8 for each argument of its largest call
        uint32_t cells;   ///< Its cells, 16 bytes a slot, at RSP + out
        uint32_t extra;   ///< What its fixed-length strings, records and array descriptors take, after the cells
        uint32_t record;  ///< The runtime's record, after them: from the cells' start
        uint32_t frame;   ///< What the procedure takes from RSP after pushing RBP and R13
    } rbx_layout;

    rbx_layout rbx_frame_layout(const rbir_proc *proc);
    /** What a slot needs beside its cell: a fixed-length string's, a record's, an array descriptor's bytes. */
    size_t     rbx_slot_extra(const rbir_slot *s);

    /** Writes @p p's IR into a buffer from malloc(), as the section holds it. NULL if out of memory. */
    uint8_t      *rbx_ir_save(const rbir_program *p, size_t *size);
    /** Reads it back into a new program. NULL if it is damaged or out of memory. */
    rbir_program *rbx_ir_load(const uint8_t *data, size_t size);

    /* ---- The runtime ----------------------------------------------------------------------------------------------
     */

    /** A program section opened: its IR read back and its code's addresses. */
    typedef struct
    {
        const rbx_header *header;
        const uint8_t    *code;     ///< Where the code is; it must be executable
        rbir_program     *ir;       ///< Read from the section, from malloc()
        const uint32_t  **offsets;  ///< Each procedure's instructions' code offsets
        const char       *name;     ///< The source's name
        const char      **procs;    ///< The names of the program's procedures, "" for the main module
        uint32_t          nprocs;
    } rbx_image;

    /** Opens the section at @p section, @p size bytes, as the runtime runs it. False if it is not one, or no memory. */
    bool rbx_image_open(rbx_image *img, const uint8_t *section, size_t size);
    void rbx_image_close(rbx_image *img);

    /** Why rbx_run() returned: as rbi_run(). */
    typedef struct rbx_ctx rbx_ctx;

    /** What the runtime needs besides the machine's host. */
    typedef struct
    {
        void *ctx;
        /** Called at every runtime call and statement mark: the host shows the screen now and then. NULL: none. */
        void (*poll)(void *ctx);
        /** Whether Ctrl+Break was pressed. NULL: never. */
        bool (*brk)(void *ctx);
        /** The lowest address frames may reach, with room left below for the runtime's own calls. */
        uintptr_t stack_limit;
        /** With RBX_HF_MARKS: the statements to run before stopping with RBI_STEPS, 0 for no limit. */
        uint64_t  steps;
    } rbx_host;

    /** A compiled program ready to run, on a machine made with @p host (copied). NULL if out of memory. */
    rbx_ctx     *rbx_new(const rbx_image *img, const rbi_host *host, const rbx_host *rt);
    /** Runs the program to its end, its STOP, its error, Ctrl+Break or its steps; files closed and music stopped. */
    rbi_status   rbx_run(rbx_ctx *x);
    void         rbx_free(rbx_ctx *x);
    int          rbx_error(const rbx_ctx *x);
    uint32_t     rbx_stmt(const rbx_ctx *x);
    bool         rbx_system(const rbx_ctx *x);
    /** The machine the program runs on: its console, files and sound. */
    rbi_machine *rbx_machine(rbx_ctx *x);
    /** How many instructions the code left to the runtime's EXEC: for the tests and to measure. */
    uint64_t     rbx_calls(const rbx_ctx *x);

#ifdef __cplusplus
}
#endif

#endif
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
 * @file process.h
 * @brief Processes: what the kernel keeps of each program, and its Process Info Block.
 *
 * One process runs at a time. A process that starts another waits inside EXEC until the child ends, so the processes
 * form a chain from the first program to the running one. Each has a PIB in its own memory, which the program reads.
 */

#ifndef DOS64_KERNEL_PROC_PROCESS_H
#define DOS64_KERNEL_PROC_PROCESS_H

#include <stdint.h>

#include <dos64/syscalls.h>

#include "arch/user.h"
#include "proc/handles.h"

typedef struct process
{
    uint64_t        id;
    struct process *parent;
    dos64_pib      *pib;  ///< In the program's memory.
    user_context    context;

    uint64_t image;  ///< Where the program image starts, 0 before it is loaded.
    uint64_t stack;  ///< The lowest byte of the stack.

    uint16_t    child_code;   ///< Of the last child that ended: its code, and its dos64_ending in the high byte.
    dos64_fault child_fault;  ///< The exception that ended the last child, when one did.
    char       *environment_changes;  ///< What children set with DOS64_SYS_PARENT_SETENV, NAME=value strings.
    uint32_t    changes_length;       ///< Bytes of environment_changes, its strings' zero bytes included.

    uint64_t        ctrl_c_handler;    ///< DOS64_HANDLER_CTRL_C, or 0 for ending the program.
    uint64_t        critical_handler;  ///< DOS64_HANDLER_CRITICAL_ERROR, or 0 for the prompt.
    uint64_t        hook_stack;        ///< Where callbacks into the program run, made when first needed.
    bool            in_callback;
    bool            console_codepage;  ///< Reads and writes CON in the code page rather than UTF-8 (D053).
    bool            resident;          ///< Ended with KEEP_RESIDENT: stays, with its memory, handles and hooks.
    uint64_t        keep_bytes;        ///< Of its image, 0 for all of it.
    struct process *next_resident;
    bool            releasing;  ///< Asked to be unloaded: freed once its callback returns.

    struct module *modules;       ///< The program image and its DLLs, most recently loaded first.
    struct module *init_order;    ///< The same, in the order they start.
    uint32_t       tls_modules;   ///< TLS indexes given out.
    uint64_t       thread_block;  ///< What GS points to while the process runs, 0 before it starts.

    open_file *handles[PROCESS_HANDLES];
    uint8_t    handle_flags[PROCESS_HANDLES];
} process;

/** Registers the process syscalls. */
void process_init(void);

/** The process running, or NULL before the first one. */
process *process_current(void);

/**
 * SET in CONFIG.SYS: sets a variable of the first program's environment, its name in upper case as DOS has it, or
 * removes it when @p value_length is 0. False when the environment is full.
 */
bool process_set_initial_variable(const char *name, size_t name_length, const char *value, size_t value_length);

/**
 * Makes a process and its PIB. @p environment is a block of NAME=value strings ending with an empty one, or NULL for a
 * copy of the parent's, or the default environment for the first program.
 * @return The process, or NULL without memory.
 */
process *process_create(process *parent, const char *program, const char *command_line, const char *environment);

/** Frees a process that has ended, and the memory it owns. */
void process_destroy(process *p);

/** The process of an id: the running one, one waiting for a child, or a resident one. NULL when there is none. */
process *process_find(uint64_t id);

/** Keeps an ended process resident. */
void process_keep(process *p);

/** Unloads resident process @p p, which asked for it and is not running: it leaves the residents and is freed. */
void process_release(process *p);

/**
 * Process @p index of those in memory: the resident ones in the order they stayed, then those running, from the first
 * program to the current one. NULL past the last.
 */
process *process_at(uint64_t index);

/** Makes @p p the running process; NULL when none runs. */
void process_set_current(process *p);

#endif  // DOS64_KERNEL_PROC_PROCESS_H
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
 * @file modules.h
 * @brief Program images and the DLLs they import: loading, binding, TLS, starting and stopping.
 *
 * Used by EXEC. Each process has its own copy of every DLL it uses, freed with the process.
 */

#ifndef DOS64_KERNEL_PROC_MODULES_H
#define DOS64_KERNEL_PROC_MODULES_H

#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>
#include <pe/pe.h>

struct process;

/** A program image or a DLL loaded for a process. */
typedef struct module
{
    struct module *next;       ///< In the order they were loaded.
    struct module *init_next;  ///< In the order they start: each after the DLLs it imports from.
    char           name[64];   ///< The file name, without its directory.
    char           path[260];  ///< The file it was loaded from, which a debugger reads its debugging information from.
    uint64_t       base;
    uint64_t       pages;
    pe_image       image;  ///< Its directories and size; the file it came from is gone.
    uint64_t       entry;  ///< A DLL's entry point, or 0.
    uint64_t       tls_callbacks;
    uint64_t       tls_block;      ///< This module's TLS block, or 0.
    uint64_t       tls_template;   ///< Where the template of its TLS blocks starts, in the image.
    uint64_t       tls_data;       ///< The template's bytes.
    uint32_t       tls_zero_fill;  ///< Zero bytes after them.
    uint32_t       tls_alignment;  ///< Of a block: a power of two, a page at most.
    int32_t        tls_index;      ///< -1 without TLS.
    bool           dll;
    bool           ready;    ///< Imports bound and sections protected.
    bool           started;  ///< Its entry point said yes.
    uint32_t       refcount; ///< References from DOS64_SYS_LOAD_MODULE (D403); 1 for program images and DLLs.
} module;

/**
 * Module @p index of @p p, for a debugger: the program image first, then its DLLs in the order they were loaded. False
 * past the last.
 */
bool modules_describe(struct process *p, uint64_t index, dos64_module_info *info);

/**
 * Lays out the program image in @p file for @p p, loading and binding the DLLs it imports. Gives the program's entry
 * point and the stack size it asks for. On failure the caller destroys the process, which frees what was loaded.
 */
int64_t modules_load_program(struct process *p, const uint8_t *file, size_t size, uint64_t *entry,
                             uint64_t *stack_bytes);

/**
 * Makes the process's thread block and TLS, then runs the DLLs' entry points and the TLS callbacks, each module after
 * those it imports from, on the stack ending at @p stack_top. @p p must be the current process.
 */
int64_t modules_start(struct process *p, uint64_t stack_top);

/** After the program ended normally: the TLS callbacks and DLL entry points again, for detaching, in reverse order. */
void modules_stop(struct process *p, uint64_t stack_top);

/** Registers DOS64_SYS_FIND_MODULE. */
void modules_init(void);

/** Frees the module list of a process whose memory is being freed. */
void modules_free(struct process *p);

#endif  // DOS64_KERNEL_PROC_MODULES_H
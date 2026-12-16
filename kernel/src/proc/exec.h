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
 * @file exec.h
 * @brief EXEC: loading a program and running it to its end.
 */

#ifndef DOS64_KERNEL_PROC_EXEC_H
#define DOS64_KERNEL_PROC_EXEC_H

#include <stddef.h>
#include <stdint.h>

/** What a file holds, as EXEC sees it. */
typedef enum
{
    EXEC_NATIVE,   ///< A DOS64 program: PE32+ for AMD64 with the .dos64 header.
    EXEC_DPMI,     ///< An MZ program with a protected-mode payload or DOS extender.
    EXEC_DOS16,    ///< A plain MZ program or a .COM file.
    EXEC_WINDOWS,  ///< A PE program for Windows.
    EXEC_UNKNOWN,
} exec_type;

/** Tells what a file holds from its first bytes, which must include its headers when it is a PE file. */
exec_type exec_detect(const uint8_t *file, size_t size, const char *path);

#define PATH_MAX_BYTES 512    ///< Of a program's path.
#define LINE_MAX_BYTES 32768  ///< Of its command line.

/** A program loaded and ready to start, as exec_load() leaves it. */
typedef struct
{
    struct process *parent, *child;
    uint64_t        entry;
    uint64_t        stack_top;  ///< Where its stack pointer starts.
    uint64_t        stack_end;  ///< The end of its stack, where its DLLs' callbacks run.
} exec_program;

/**
 * Loads a program for the current one, its DLLs started, without running it: what EXEC does before it runs it. 0,
 * or a negated DOS64_E_* code; the child is then the current process.
 */
int64_t exec_load(const char *path, const char *command_line, const char *environment, exec_program *program);

/**
 * Ends a program that ran, its run having returned @p code: what EXEC does after. The code with its dos64_ending,
 * or a negated DOS64_E_* code.
 */
int64_t exec_finish(exec_program *program, uint64_t code);

/**
 * Loads the program at @p path and runs it until it ends, as a child of the running process (or as the first program).
 * @param environment NAME=value strings ending with an empty one, or NULL for a copy of the parent's.
 * @return The program's code in the low byte and its dos64_ending in the next, or a negated DOS64_E_* code when it
 * could not start.
 */
int64_t exec_run(const char *path, const char *command_line, const char *environment);

/** Reads a whole file into a fresh system region of the program space owned by @p owner, which the caller frees. */
int64_t exec_read_file(const char *path, uint64_t owner, uint64_t *region, size_t *size);

/** Registers EXEC. */
void exec_init(void);

#endif  // DOS64_KERNEL_PROC_EXEC_H
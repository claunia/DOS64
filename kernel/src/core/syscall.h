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
 * @file syscall.h
 * @brief The syscall table, and safe access to the memory of programs.
 *
 * Each part of the kernel registers the functions it provides at start-up. Handlers get the program's registers and
 * return the value for RAX: a result, or a negated DOS64_E_* code. Programs pass pointers the kernel must not trust, so
 * every access to their memory goes through the user_* functions here, which check the page tables first.
 */

#ifndef DOS64_KERNEL_CORE_SYSCALL_H
#define DOS64_KERNEL_CORE_SYSCALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>
#include <fs/fs.h>

#include "arch/user.h"

/// The arguments of a syscall, in the order of the ABI.
#define SYSCALL_ARG0(frame) ((frame)->rdi)
#define SYSCALL_ARG1(frame) ((frame)->rsi)
#define SYSCALL_ARG2(frame) ((frame)->rdx)
#define SYSCALL_ARG3(frame) ((frame)->r10)
#define SYSCALL_ARG4(frame) ((frame)->r8)
#define SYSCALL_ARG5(frame) ((frame)->r9)

/** A negated error code, as handlers return them. */
#define SYSCALL_ERROR(code) (-(int64_t)(code))

/** Handles one function; set frame->rdx for a second result. */
typedef int64_t (*syscall_handler)(syscall_frame *frame);

/** The DOS error for a filesystem status, negated as handlers return it; 0 for FS_OK. */
int64_t syscall_fs_error(fs_status status);

/** Called after every syscall with its number, for the break checks; set once at start-up. */
extern void (*syscall_after)(syscall_frame *frame, uint64_t number);

/** Called before and after every syscall with its number, for the TSR hooks; set once at start-up. */
extern void (*syscall_before)(uint64_t number);
extern void (*syscall_after_hooks)(uint64_t number);

/**
 * Called when a syscall fails, for critical errors: true to run it again; it may change the result. Called with NULL
 * before each attempt, to forget what earlier ones noted. Set once at start-up.
 */
extern bool (*syscall_critical)(int64_t *result);

/** Registers the handler of a function number. */
void syscall_register(uint16_t number, syscall_handler handler);

/** Registers the functions of the core: exit and version. */
void syscall_init(void);

/** True when the program may read, or write if @p write, every byte from @p address on. */
bool user_access(const void *address, size_t bytes, bool write);

/** Copies from a program's memory. Returns 0, or SYSCALL_ERROR(DOS64_E_BAD_POINTER). */
int64_t user_read(void *to, const void *from, size_t bytes);

/** Copies to a program's memory. */
int64_t user_write(void *to, const void *from, size_t bytes);

/**
 * Copies a string from a program's memory, end included. Returns its length, SYSCALL_ERROR(DOS64_E_BAD_POINTER), or
 * SYSCALL_ERROR(DOS64_E_INVALID_NAME) when it does not fit in @p size bytes.
 */
int64_t user_string(char *to, const char *from, size_t size);

/** Copies a string to a program's buffer of @p size bytes. Returns its length, or an error when it does not fit. */
int64_t user_put_string(char *to, size_t size, const char *from);

#endif  // DOS64_KERNEL_CORE_SYSCALL_H
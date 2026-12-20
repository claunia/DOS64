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
 * @file locks.h
 * @brief Record locking: byte ranges of a file that only their owner may read and write, as SHARE kept them (D264).
 */

#ifndef DOS64_KERNEL_PROC_LOCKS_H
#define DOS64_KERNEL_PROC_LOCKS_H

#include <stdbool.h>
#include <stdint.h>

#define LOCKS_MAX 1024  ///< Ranges locked at once in the whole system; SHARE /L: had 20.

/** A file, whoever has it open: its volume and where its entry is. */
typedef struct
{
    const void *volume;
    uint64_t    parent;
    uint64_t    position;
} lock_file;

/** Who owns a lock: the entry of the system file table it was locked through, and the process that locked it. */
typedef struct
{
    const void *entry;
    uint64_t    process;
} lock_owner;

typedef enum
{
    LOCK_OK,
    LOCK_VIOLATION,  ///< The range overlaps one locked, or the unlock matches no lock of the owner.
    LOCK_FULL,       ///< No room for another lock.
} lock_status;

/** Locks @p length bytes of @p file from @p start for @p owner. Locks may not overlap, even the owner's own. */
lock_status locks_add(const lock_file *file, lock_owner owner, uint64_t start, uint64_t length);

/** Unlocks a range, which must be one @p owner locked, the same start and length. */
lock_status locks_remove(const lock_file *file, lock_owner owner, uint64_t start, uint64_t length);

/** Whether @p owner may read or write @p length bytes of @p file from @p start: no one else's lock overlaps them. */
bool locks_allow(const lock_file *file, lock_owner owner, uint64_t start, uint64_t length);

/**
 * Finds the next range @p owner has, from @p *at, which starts at 0: false when there is none. For the ranges a server
 * holds for the owner too, to unlock there before locks_drop().
 */
bool locks_next(lock_owner owner, unsigned *at, uint64_t *start, uint64_t *length);

/** Unlocks every range @p owner has: its process closed its last handle of the entry, or ended. */
void locks_drop(lock_owner owner);

/** Unlocks every range locked through @p entry, of any process: the entry closed. */
void locks_drop_entry(const void *entry);

/** Unlocks everything: for the tests. */
void locks_reset(void);

#endif  // DOS64_KERNEL_PROC_LOCKS_H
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
 * @file locks.c
 * @brief Record locking: byte ranges of a file that only their owner may read and write (D264).
 *
 * As INT 21h AH=5Ch had them: a lock is a range of a file, owned by the entry of the system file table it was locked
 * through and by the process that locked it, so that handles duplicated from it share its locks and a child's
 * inherited ones do not. Ranges may not overlap; an unlock names a range locked before, exactly. A range of no bytes
 * locks nothing, as Windows has it, but may be unlocked as any other.
 */

#include "proc/locks.h"

typedef struct
{
    bool       used;
    lock_file  file;
    lock_owner owner;
    uint64_t   start;
    uint64_t   length;
} lock_range;

static lock_range locks[LOCKS_MAX];
static unsigned   held;  ///< Locks in use: reads and writes look no further while there are none.

static bool same_file(const lock_file *a, const lock_file *b)
{ return a->volume == b->volume && a->parent == b->parent && a->position == b->position; }

static bool same_owner(lock_owner a, lock_owner b) { return a.entry == b.entry && a.process == b.process; }

/** The last byte of a range, which may not go past the end of what 64 bits count. */
static uint64_t last_of(uint64_t start, uint64_t length)
{ return length > UINT64_MAX - start ? UINT64_MAX : start + length - 1; }

/** Whether two ranges share a byte; empty ones share none. */
static bool overlap(uint64_t a, uint64_t a_length, uint64_t b, uint64_t b_length)
{ return a_length && b_length && a <= last_of(b, b_length) && b <= last_of(a, a_length); }

lock_status locks_add(const lock_file *file, lock_owner owner, uint64_t start, uint64_t length)
{
    lock_range *free_slot = 0;

    for(unsigned i = 0; i < LOCKS_MAX; i++)
        if(!locks[i].used)
        {
            if(!free_slot) free_slot = &locks[i];
        }
        else if(same_file(&locks[i].file, file) && overlap(locks[i].start, locks[i].length, start, length))
            return LOCK_VIOLATION;

    if(!free_slot) return LOCK_FULL;

    *free_slot = (lock_range){true, *file, owner, start, length};
    held++;

    return LOCK_OK;
}

lock_status locks_remove(const lock_file *file, lock_owner owner, uint64_t start, uint64_t length)
{
    for(unsigned i = 0; i < LOCKS_MAX; i++)
        if(locks[i].used && same_file(&locks[i].file, file) && same_owner(locks[i].owner, owner) &&
           locks[i].start == start && locks[i].length == length)
        {
            locks[i].used = false;
            held--;
            return LOCK_OK;
        }

    return LOCK_VIOLATION;
}

bool locks_allow(const lock_file *file, lock_owner owner, uint64_t start, uint64_t length)
{
    if(!held) return true;

    for(unsigned i = 0; i < LOCKS_MAX; i++)
        if(locks[i].used && same_file(&locks[i].file, file) && !same_owner(locks[i].owner, owner) &&
           overlap(locks[i].start, locks[i].length, start, length))
            return false;

    return true;
}

void locks_drop(lock_owner owner)
{
    for(unsigned i = 0; i < LOCKS_MAX; i++)
        if(locks[i].used && same_owner(locks[i].owner, owner))
        {
            locks[i].used = false;
            held--;
        }
}

bool locks_next(lock_owner owner, unsigned *at, uint64_t *start, uint64_t *length)
{
    for(; *at < LOCKS_MAX; ++*at)
        if(locks[*at].used && same_owner(locks[*at].owner, owner))
        {
            *start  = locks[*at].start;
            *length = locks[*at].length;
            ++*at;
            return true;
        }

    return false;
}

void locks_drop_entry(const void *entry)
{
    for(unsigned i = 0; i < LOCKS_MAX; i++)
        if(locks[i].used && locks[i].owner.entry == entry)
        {
            locks[i].used = false;
            held--;
        }
}

void locks_reset(void)
{
    for(unsigned i = 0; i < LOCKS_MAX; i++) locks[i].used = false;

    held = 0;
}
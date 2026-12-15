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
 * @file memory.c
 * @brief The memory syscalls: blocks of program memory, owned by the process that allocates them.
 *
 * Blocks are whole pages of the native program space, zeroed. A block allocated as executable is writable too, for
 * programs that make code, such as JIT compilers; program images themselves never are. Ending a process frees its
 * blocks, unless it stays resident.
 */

#include "core/syscall.h"
#include "mm/pmm.h"
#include "proc/process.h"
#include "proc/syscalls.h"
#include "proc/umem.h"

static uint64_t pages_for(uint64_t bytes) { return (bytes + PAGE_SIZE - 1) / PAGE_SIZE; }

static int64_t sys_allocate(syscall_frame *frame)
{
    process *p     = process_current();
    uint64_t bytes = SYSCALL_ARG0(frame);
    unsigned flags = UMEM_WRITE | (SYSCALL_ARG1(frame) & DOS64_MEMORY_EXECUTE ? UMEM_EXECUTE : 0);

    if(!p || !bytes || bytes > (1ULL << 46)) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    uint64_t address = umem_alloc(pages_for(bytes), p->id, flags);

    return address ? (int64_t)address : SYSCALL_ERROR(DOS64_E_NO_MEMORY);
}

/** True when @p address starts a block of the running process. */
static bool owned(uint64_t address)
{
    process *p = process_current();

    return p && umem_pages(address) && umem_owner(address) == p->id && !(umem_flags(address) & UMEM_SYSTEM);
}

static int64_t sys_free(syscall_frame *frame)
{
    uint64_t address = SYSCALL_ARG0(frame);

    if(!owned(address)) return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

    umem_free(address);

    return 0;
}

static int64_t sys_resize(syscall_frame *frame)
{
    uint64_t address = SYSCALL_ARG0(frame), bytes = SYSCALL_ARG1(frame);

    if(!owned(address)) return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

    if(!bytes || bytes > (1ULL << 46)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // In place only, as DOS resized blocks: what follows decides how far one can grow.
    if(!umem_resize(address, pages_for(bytes))) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    return 0;
}

static int64_t sys_query(syscall_frame *frame)
{
    uint64_t address = SYSCALL_ARG0(frame);

    // Without a block: the memory free for programs.
    if(!address) return (int64_t)(pmm_free_pages() * PAGE_SIZE);

    if(!owned(address)) return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

    return (int64_t)(umem_pages(address) * PAGE_SIZE);
}

void memory_syscalls_init(void)
{
    syscall_register(DOS64_SYS_ALLOCATE, sys_allocate);
    syscall_register(DOS64_SYS_FREE, sys_free);
    syscall_register(DOS64_SYS_RESIZE, sys_resize);
    syscall_register(DOS64_SYS_QUERY, sys_query);
}
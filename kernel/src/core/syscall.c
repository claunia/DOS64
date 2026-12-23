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
 * @file syscall.c
 * @brief The syscall table, and safe access to the memory of programs.
 */

#include <base/string.h>

#include "core/log.h"
#include "core/powersave.h"
#include "core/syscall.h"
#include "core/work.h"
#include "fs/vfs.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#define GROUPS         0x10
#define USER_SPACE_END 0x0000800000000000ULL
#define DOS_COMPATIBLE DOS64_VERSION(7, 10)

static syscall_handler table[GROUPS][256];

void syscall_register(uint16_t number, syscall_handler handler)
{
    if(DOS64_SYSCALL_GROUP(number) < GROUPS) table[DOS64_SYSCALL_GROUP(number)][number & 0xFF] = handler;
}

void (*syscall_after)(syscall_frame *frame, uint64_t number);
void (*syscall_before)(uint64_t number);
void (*syscall_after_hooks)(uint64_t number);
bool (*syscall_critical)(int64_t *result);

void syscall_dispatch(syscall_frame *frame)
{
    uint64_t        number  = frame->rax;
    syscall_handler handler = number < GROUPS * 256 ? table[number >> 8][number & 0xFF] : NULL;
    int64_t         result  = SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    // No kernel operation is under way at the start of a system call: work that must not overlap one runs here.
    work_run_safe();

    if(syscall_before) syscall_before(number);

    // A critical error may be retried: the arguments are still in the frame.
    if(handler)
    {
        syscall_frame saved = *frame;

        for(;;)
        {
            // What an earlier syscall noted does not count, nor why its sectors failed.
            if(syscall_critical) syscall_critical(NULL);

            vfs_io_forget();

            if((result = handler(frame)) >= 0 || !syscall_critical || !syscall_critical(&result)) break;

            *frame = saved;
        }
    }

    frame->rax = (uint64_t)result;

    if(syscall_after_hooks) syscall_after_hooks(number);

    // A program that polls and finds nothing may be halted until an interrupt (D205).
    power_after_call(number, result);

    if(syscall_after) syscall_after(frame, number);

    // A program busy with system calls never lets the kernel idle: what interrupts queued, such as redrawing the
    // screen, runs on the way back.
    work_run_pending();

    // A debugged program whose watchpoint the call set off stops after it.
    user_syscall_return(frame);
}

int64_t syscall_fs_error(fs_status status)
{
    switch(status)
    {
        case FS_OK:
            return 0;
        case FS_END:
            return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
        case FS_NOT_FOUND:
            return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);
        case FS_NOT_DIRECTORY:
            return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);
        case FS_IS_DIRECTORY:
            return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
        case FS_EXISTS:
            return SYSCALL_ERROR(DOS64_E_FILE_EXISTS);
        case FS_NOT_EMPTY:
            return SYSCALL_ERROR(DOS64_E_DIRECTORY_NOT_EMPTY);
        case FS_NO_SPACE:
            return SYSCALL_ERROR(DOS64_E_DISK_FULL);
        case FS_READ_ONLY:
            return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);
        case FS_NAME_INVALID:
            return SYSCALL_ERROR(DOS64_E_INVALID_NAME);
        case FS_NO_MEMORY:
            return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
        case FS_UNSUPPORTED:
            return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
        case FS_NOT_READY:
            return SYSCALL_ERROR(DOS64_E_NOT_READY);
        case FS_LOCKED:
            return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
        case FS_BAD_PASSWORD:
            return SYSCALL_ERROR(DOS64_E_INVALID_PASSWORD);
        case FS_SHARING_VIOLATION:
            return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);
        case FS_LOCK_VIOLATION:
            return SYSCALL_ERROR(DOS64_E_LOCK_VIOLATION);
        case FS_IO_ERROR:
            // The device's own error: "Not ready", "Write protect error", "Seek error"...
            return SYSCALL_ERROR(vfs_io_error());
        case FS_NOT_FS:
        case FS_CORRUPT:
        default:
            return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
    }
}

static int64_t sys_exit(syscall_frame *frame) { user_exit(SYSCALL_ARG0(frame)); }

static int64_t sys_version(syscall_frame *frame)
{
    frame->rdx = DOS_COMPATIBLE;

    // The project's version, given by the build (kernel/CMakeLists.txt), as the packages have it.
    return DOS64_RELEASE(DOS64_MAJOR, DOS64_MINOR, DOS64_PATCH);
}

void syscall_init(void)
{
    syscall_register(DOS64_SYS_EXIT, sys_exit);
    syscall_register(DOS64_SYS_VERSION, sys_version);
}

bool user_access(const void *address, size_t bytes, bool write)
{
    uint64_t start = (uint64_t)address;

    if(!bytes) return true;

    if(start >= USER_SPACE_END || bytes > USER_SPACE_END - start) return false;

    // Each page once.
    for(uint64_t page = start & ~(PAGE_SIZE - 1); page < start + bytes; page += PAGE_SIZE)
        if(!vmm_user_access(page, write)) return false;

    return true;
}

int64_t user_read(void *to, const void *from, size_t bytes)
{
    if(!user_access(from, bytes, false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    base_memcpy(to, from, bytes);

    return 0;
}

int64_t user_write(void *to, const void *from, size_t bytes)
{
    if(!user_access(to, bytes, true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    base_memcpy(to, from, bytes);

    return 0;
}

int64_t user_string(char *to, const char *from, size_t size)
{
    // A page at a time, so that a string ending just before an unmapped page is fine.
    for(size_t i = 0; i < size; i++)
    {
        const char *p = from + i;

        if((i == 0 || ((uint64_t)p & (PAGE_SIZE - 1)) == 0) && !user_access(p, 1, false))
            return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

        to[i] = *p;

        if(!to[i]) return (int64_t)i;
    }

    return SYSCALL_ERROR(DOS64_E_INVALID_NAME);
}

int64_t user_put_string(char *to, size_t size, const char *from)
{
    size_t length = base_strlen(from);

    if(length + 1 > size) return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    int64_t status = user_write(to, from, length + 1);

    return status < 0 ? status : (int64_t)length;
}
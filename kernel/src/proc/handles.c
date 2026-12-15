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
 * @file handles.c
 * @brief The system file table and the handle tables of processes.
 */

#include <base/string.h>

#include "core/syscall.h"
#include "proc/handles.h"
#include "proc/process.h"

#define HANDLE_NO_INHERIT 0x01

static open_file files[FILES_DEFAULT];

open_file *sft_alloc(void)
{
    for(int i = 0; i < FILES_DEFAULT; i++)
        if(!files[i].references)
        {
            base_memset(&files[i], 0, sizeof(files[i]));
            files[i].references = 1;
            return &files[i];
        }

    return NULL;
}

void sft_release(open_file *f)
{
    if(!f || !f->references || --f->references) return;

    if(f->file) f->volume->driver->file_close(f->file);

    f->file   = NULL;
    f->device = NULL;
}

int64_t handle_install(process *p, open_file *f, bool inherit)
{
    for(int h = 0; h < PROCESS_HANDLES; h++)
        if(!p->handles[h])
        {
            p->handles[h]      = f;
            p->handle_flags[h] = inherit ? 0 : HANDLE_NO_INHERIT;
            return h;
        }

    return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);
}

open_file *handle_get(process *p, int64_t handle)
{ return p && handle >= 0 && handle < PROCESS_HANDLES ? p->handles[handle] : NULL; }

int64_t handle_close(process *p, int64_t handle)
{
    open_file *f = handle_get(p, handle);

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    p->handles[handle] = NULL;
    sft_release(f);

    return 0;
}

static bool open_device(process *p, int handle, const char *name)
{
    open_file *f = sft_alloc();

    if(!f) return false;

    f->device          = chardev_find(name);
    f->mode            = DOS64_OPEN_READ_WRITE;
    p->handles[handle] = f;

    return true;
}

bool handles_inherit(process *parent, process *child)
{
    if(!parent)
    {
        // The same entry for standard input, output and error, as DOS has.
        if(!open_device(child, DOS64_STDIN, "CON") || !open_device(child, DOS64_STDAUX, "AUX") ||
           !open_device(child, DOS64_STDPRN, "PRN"))
        {
            handles_close_all(child);
            return false;
        }

        child->handles[DOS64_STDOUT] = child->handles[DOS64_STDERR] = child->handles[DOS64_STDIN];
        child->handles[DOS64_STDIN]->references += 2;

        return true;
    }

    for(int h = 0; h < PROCESS_HANDLES; h++)
        if(parent->handles[h] && !(parent->handle_flags[h] & HANDLE_NO_INHERIT))
        {
            child->handles[h] = parent->handles[h];
            child->handles[h]->references++;
        }

    return true;
}

void handles_close_all(process *p)
{
    for(int h = 0; h < PROCESS_HANDLES; h++)
        if(p->handles[h]) handle_close(p, h);
}

static int64_t sys_close(syscall_frame *frame) { return handle_close(process_current(), (int64_t)SYSCALL_ARG0(frame)); }

static int64_t sys_read(syscall_frame *frame)
{
    open_file *f      = handle_get(process_current(), (int64_t)SYSCALL_ARG0(frame));
    void      *buffer = (void *)SYSCALL_ARG1(frame);
    size_t     length = SYSCALL_ARG2(frame);

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if((f->mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_WRITE) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(!user_access(buffer, length, true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(f->device) return f->device->read(buffer, length);

    return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static int64_t sys_write(syscall_frame *frame)
{
    open_file  *f      = handle_get(process_current(), (int64_t)SYSCALL_ARG0(frame));
    const void *buffer = (const void *)SYSCALL_ARG1(frame);
    size_t      length = SYSCALL_ARG2(frame);

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if((f->mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_READ) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(!user_access(buffer, length, false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(f->device) return f->device->write(buffer, length);

    return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static int64_t sys_duplicate(syscall_frame *frame)
{
    process   *p = process_current();
    open_file *f = handle_get(p, (int64_t)SYSCALL_ARG0(frame));

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    int64_t handle = handle_install(p, f, true);

    if(handle >= 0) f->references++;

    return handle;
}

static int64_t sys_redirect(syscall_frame *frame)
{
    process   *p      = process_current();
    open_file *f      = handle_get(p, (int64_t)SYSCALL_ARG0(frame));
    int64_t    target = (int64_t)SYSCALL_ARG1(frame);

    if(!f || target < 0 || target >= PROCESS_HANDLES) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(p->handles[target] == f) return target;

    if(p->handles[target]) handle_close(p, target);

    p->handles[target]      = f;
    p->handle_flags[target] = 0;
    f->references++;

    return target;
}

void handles_init(void)
{
    syscall_register(DOS64_SYS_CLOSE, sys_close);
    syscall_register(DOS64_SYS_READ, sys_read);
    syscall_register(DOS64_SYS_WRITE, sys_write);
    syscall_register(DOS64_SYS_DUPLICATE, sys_duplicate);
    syscall_register(DOS64_SYS_REDIRECT, sys_redirect);
}
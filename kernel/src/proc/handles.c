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
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/handles.h"
#include "proc/locks.h"
#include "proc/process.h"

#define HANDLE_NO_INHERIT 0x01

static open_file  initial_files[FILES_DEFAULT];
static open_file *files      = initial_files;
static unsigned   file_count = FILES_DEFAULT;

unsigned sft_size(void) { return file_count; }

bool sft_set_size(unsigned count)
{
    if(count <= file_count) return true;

    // Handles point into the table, so it only grows while nothing is open, as at start-up.
    for(unsigned i = 0; i < file_count; i++)
        if(files[i].references) return false;

    open_file *table = kzalloc(sizeof(open_file) * count);

    if(!table) return false;

    if(files != initial_files) kfree(files);

    files      = table;
    file_count = count;

    return true;
}

open_file *sft_alloc(void)
{
    for(unsigned i = 0; i < file_count; i++)
        if(!files[i].references)
        {
            base_memset(&files[i], 0, sizeof(files[i]));
            files[i].references          = 1;
            files[i].ifs.fsi.sfi_selfsfn = i;
            return &files[i];
        }

    return NULL;
}

fs_status sft_release(open_file *f)
{
    fs_status status = FS_OK;

    if(!f || !f->references || --f->references) return FS_OK;

    locks_drop_entry(f);

    if(f->is_file)
    {
        unsigned short hvpb = f->ifs.hvpb;

        // The last close of the entry: the FSD writes it, with the times the program set, and lets it go.
        status = ifs_close(&f->ifs, FS_CL_FORSYS);
        vfs_release(hvpb);
    }

    // A device's own end of the entry, as a network printer's job printing.
    if(f->device && f->device->close) f->device->close(f->device);

    f->is_file = false;
    f->device  = NULL;
    return status;
}

open_file *sft_entry(unsigned long sfn) { return sfn < file_count && files[sfn].references ? &files[sfn] : NULL; }

bool sft_entry_open(unsigned short hvpb, uint64_t file_id)
{
    for(unsigned i = 0; i < file_count; i++)
        if(files[i].references && files[i].is_file && files[i].ifs.hvpb == hvpb &&
           files[i].ifs.fsi.sfi_fileid == file_id)
            return true;

    return false;
}

share_answer sft_share_check(unsigned short hvpb, uint64_t file_id, uint32_t mode, bool read_only)
{
    for(unsigned i = 0; i < file_count; i++)
        if(files[i].references && files[i].is_file && files[i].ifs.hvpb == hvpb &&
           files[i].ifs.fsi.sfi_fileid == file_id)
        {
            share_answer answer = share_check(files[i].mode, mode, read_only);

            if(answer != SHARE_ALLOWED) return answer;
        }

    return SHARE_ALLOWED;
}

void sft_commit_all(void)
{
    for(unsigned i = 0; i < file_count; i++)
        if(files[i].references && files[i].is_file && vfs_valid(files[i].ifs.hvpb))
        {
            const ifs_fsd *fsd = ifs_fsd_of(files[i].ifs.hvpb);

            if(fsd && fsd->commit) fsd->commit(FS_COMMIT_ALL, 0, &files[i].ifs.fsi, &files[i].ifs.fsd);
        }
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

    // The program's locks through the entry go with its last handle of it.
    bool still = false;

    for(int h = 0; h < PROCESS_HANDLES && !still; h++) still = p->handles[h] == f;

    if(!still && f->is_file)
    {
        lock_owner owner = {f, p->id};

        locks_drop(owner);
    }

    // The FSD hears of every close; the entry's last is sft_release's.
    fs_status status = FS_OK;

    if(f->is_file && f->references > 1) status = ifs_close(&f->ifs, still ? FS_CL_ORDINARY : FS_CL_FORPROC);

    fs_status last = sft_release(f);

    // What the FSD could not do as it closed, as a network server's write fault of what it had kept, is the program's
    // error, as DOS's close of a redirected file told it; the handle is closed all the same, so no critical error
    // offers to retry it.
    return syscall_fs_error(status != FS_OK ? status : last);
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
    syscall_register(DOS64_SYS_DUPLICATE, sys_duplicate);
    syscall_register(DOS64_SYS_REDIRECT, sys_redirect);
}
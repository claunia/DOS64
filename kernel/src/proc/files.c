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
 * @file files.c
 * @brief The file handle syscalls: opening, reading, writing, seeking and closing files and devices.
 *
 * A device name opens the device in any directory, as on DOS. An open file keeps its volume, and its own idea of the
 * file's size, which its writes change. Files on a volume whose media went away fail with "invalid disk change"
 * until they are closed. A write of no bytes sets the file's size to the current position, as INT 21h function 40h
 * did.
 */

#include <base/string.h>

#include "block/bcache.h"
#include "core/syscall.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "proc/append.h"
#include "proc/critical.h"
#include "proc/files.h"
#include "proc/handles.h"
#include "proc/locks.h"
#include "proc/process.h"

#define PATH_BYTES FS_PATH_MAX

/// DOS's "invalid disk change".
#define E_INVALID_DISK_CHANGE 34

static int64_t open_device(const char *name, uint32_t mode, open_file **out)
{
    open_file *f = sft_alloc();

    if(!f) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    f->device = chardev_find(name);
    f->mode   = mode;

    if(!f->device)
    {
        sft_release(f);
        return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);
    }

    if(f->device->open) f->device->open(f->device);

    *out = f;

    return 0;
}

/** True when drive @p index is a floppy drive. */
static bool on_floppy(int index)
{
    const drive *d = index >= 0 ? drives_get(index) : NULL;

    if(!d || !d->device) return false;

    const block_device *disk = d->device;

    while(disk->parent) disk = disk->parent;

    return disk->kind == BLOCK_FLOPPY;
}

/// How many times, and how many milliseconds apart, an open sharing modes refuse is tried again (AX=440Bh, D264).
static unsigned share_retries = 3, share_pause = 1;

/** Whether the file may be opened as @p mode asks, trying again as the retry count says. */
static share_answer may_share(const fs_volume *volume, const fs_entry *entry, uint32_t mode)
{
    bool         read_only = entry->attributes & FS_ATTR_READ_ONLY;
    share_answer answer    = sft_share_check(volume, entry, mode, read_only);

    for(unsigned i = 0; answer != SHARE_ALLOWED && i < share_retries; i++)
    {
        timer_sleep(share_pause);
        answer = sft_share_check(volume, entry, mode, read_only);
    }

    return answer;
}

/**
 * Opens a file through its volume's driver. A filesystem others share, as a server's, is told the access and the
 * sharing, from DOS's sharing mode: compatibility mode, which other computers do not know, shares as deny none does,
 * as Windows' OpenFile has it. Its refusal is tried again as DOS64's own are.
 */
static fs_status open_entry(fs_volume *volume, const fs_entry *entry, uint32_t mode, fs_file **file)
{
    const fs_driver *d = volume->driver;

    if(!d->file_open_shared) return d->file_open(volume, entry, file);

    uint32_t access  = mode & DOS64_OPEN_ACCESS;
    unsigned wants   = access == DOS64_OPEN_READ    ? FS_OPEN_READ
                       : access == DOS64_OPEN_WRITE ? FS_OPEN_WRITE
                                                    : (unsigned)(FS_OPEN_READ | FS_OPEN_WRITE);
    unsigned sharing = 0;

    switch(mode & DOS64_OPEN_SHARE)
    {
        case DOS64_OPEN_SHARE_DENY_ALL:
            break;
        case DOS64_OPEN_SHARE_DENY_WRITE:
            sharing = FS_SHARE_READ;
            break;
        case DOS64_OPEN_SHARE_DENY_READ:
            sharing = FS_SHARE_WRITE;
            break;
        default:
            sharing = FS_SHARE_READ | FS_SHARE_WRITE;
            break;
    }

    fs_status status = d->file_open_shared(volume, entry, wants, sharing, file);

    for(unsigned i = 0; status == FS_SHARING_VIOLATION && i < share_retries; i++)
    {
        timer_sleep(share_pause);
        status = d->file_open_shared(volume, entry, wants, sharing, file);
    }

    return status;
}

/**
 * Opens or creates the file of a path for an entry of the system file table; the passwords given after its names
 * have been taken out into @p given (D239).
 */
static int64_t open_path(const char *path, uint32_t mode, uint8_t attributes, const passwords_given *given,
                         open_file **out)
{
    char      device[9];
    fs_status named = vfs_device(path, device);

    if(named == FS_OK) return open_device(device, mode, out);

    // A device in a directory that is not there, as DOS: "C:\NOSUCH\NUL" is no NUL.
    if(named == FS_NOT_DIRECTORY) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    // Its directories need their passwords, and an existing file one for reading or writing, as its level says.
    uint16_t  needs   = (mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_WRITE ? FS_DRDOS_NEEDS_WRITE
                        : (mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_READ_WRITE
                            ? (uint16_t)(FS_DRDOS_NEEDS_READ | FS_DRDOS_NEEDS_WRITE)
                            : FS_DRDOS_NEEDS_READ;
    fs_status allowed = vfs_check_passwords(
        path, (mode & DOS64_OPEN_TRUNCATE) ? (uint16_t)(needs | FS_DRDOS_NEEDS_WRITE) : needs, given, true, false);

    // The file the passwords are kept in is not there, and no other may take its name.
    if(allowed == FS_NOT_FOUND)
        return SYSCALL_ERROR((mode & DOS64_OPEN_CREATE) ? DOS64_E_ACCESS_DENIED : DOS64_E_FILE_NOT_FOUND);

    if(allowed != FS_OK) return syscall_fs_error(allowed);

    char canonical[PATH_BYTES];
    int  drive;

    if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK) drive = -1;

    bool       writing = (mode & DOS64_OPEN_ACCESS) != DOS64_OPEN_READ;
    fs_volume *volume;
    fs_entry   entry;
    fs_status  status = vfs_lookup(path, &volume, &entry);
    bool       made   = false;

    if(status == FS_OK)
    {
        if(entry.attributes & FS_ATTR_DIRECTORY) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

        if((mode & DOS64_OPEN_CREATE) && (mode & DOS64_OPEN_EXCLUSIVE)) return SYSCALL_ERROR(DOS64_E_FILE_EXISTS);

        if(writing && (entry.attributes & FS_ATTR_READ_ONLY)) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

        // Files open already may refuse it; compatibility mode meeting another mode is a critical error.
        share_answer shared = may_share(volume, &entry, mode);

        if(shared == SHARE_CRITICAL) critical_note_sharing(drive, writing);

        if(shared != SHARE_ALLOWED) return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);
    }
    else if(status == FS_NOT_FOUND && (mode & DOS64_OPEN_CREATE))
    {
        fs_entry directory;
        char     name[FS_NAME_MAX];

        status = vfs_parent(path, &drive, &volume, &directory, name, sizeof(name));

        if(status == FS_OK && !volume->driver->create) status = FS_READ_ONLY;

        if(status == FS_OK)
        {
            status = volume->driver->create(volume, &directory, name,
                                            attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM), &entry);

            // The device failed as the entry was made: its own critical error, as "Write protect error writing
            // drive A".
            if(status == FS_IO_ERROR) critical_note(drive, NULL, true, 0);
        }

        made = status == FS_OK;
    }
    else if(status == FS_NOT_DIRECTORY)
        return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    // A write-protected diskette is DOS's critical "Write protect error writing drive A".
    if(status == FS_READ_ONLY && on_floppy(drive)) critical_note(drive, NULL, true, 0);

    if(status != FS_OK) return syscall_fs_error(status);

    if(writing && !volume->driver->file_write) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    open_file *f = sft_alloc();

    if(!f) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    if((status = open_entry(volume, &entry, mode, &f->file)) != FS_OK)
    {
        sft_release(f);
        return syscall_fs_error(status);
    }

    f->volume = volume;
    f->drive  = drive;
    f->entry  = entry;
    f->mode   = mode;
    f->size   = entry.size;
    vfs_hold(volume);

    // Truncating a file just made is a no-op; an existing one needs write access, which the read-only check above
    // already required. An existing empty file opened to be written is truncated too, so that it gets the time it
    // was made again, as DOS's create gives it: programs such as ninja take the time of a file they make anew.
    if((mode & DOS64_OPEN_TRUNCATE) && !made && (entry.size || writing))
    {
        if(!writing || (status = volume->driver->file_truncate(f->file, 0)) != FS_OK)
        {
            sft_release(f);

            if(writing && ((status == FS_READ_ONLY && on_floppy(drive)) || status == FS_IO_ERROR))
                critical_note(drive, NULL, true, 0);

            return writing ? syscall_fs_error(status) : SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
        }

        f->size = 0;
    }

    *out = f;

    return 0;
}

static int64_t install(open_file *f, uint32_t mode)
{
    int64_t handle = handle_install(process_current(), f, !(mode & DOS64_OPEN_NO_INHERIT));

    if(handle < 0) sft_release(f);

    return handle;
}

static int64_t sys_open(syscall_frame *frame)
{
    char            path[PATH_BYTES];
    uint32_t        mode   = (uint32_t)SYSCALL_ARG1(frame);
    int64_t         status = user_string(path, (const char *)SYSCALL_ARG0(frame), sizeof(path));
    open_file      *f;
    passwords_given given;

    if(status < 0) return status;

    if((mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_ACCESS || !share_valid(mode))
        return SYSCALL_ERROR(DOS64_E_INVALID_ACCESS);

    if(!vfs_take_passwords(path, sizeof(path), &given)) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    status = open_path(path, mode, (uint8_t)SYSCALL_ARG2(frame), &given, &f);

    // An existing file that is not where it is opened is looked for in APPEND's directories (D179).
    char appended[PATH_BYTES];

    if((status == SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND) || status == SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND)) &&
       !(mode & DOS64_OPEN_CREATE) && append_find(path, false, appended, sizeof(appended)))
        status = open_path(appended, mode, (uint8_t)SYSCALL_ARG2(frame), &given, &f);

    if(status < 0) return status;

    return install(f, mode);
}

static int64_t sys_create(syscall_frame *frame)
{
    char            path[PATH_BYTES];
    uint32_t        mode   = DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
    int64_t         status = user_string(path, (const char *)SYSCALL_ARG0(frame), sizeof(path));
    open_file      *f;
    passwords_given given;

    if(status < 0) return status;

    if(!vfs_take_passwords(path, sizeof(path), &given)) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if((status = open_path(path, mode, (uint8_t)SYSCALL_ARG1(frame), &given, &f)) < 0) return status;

    return install(f, mode);
}

/** The file of a handle, checked: open, a file rather than a device, on media still there. */
static int64_t usable(int64_t handle, open_file **out)
{
    open_file *f = handle_get(process_current(), handle);

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    // A file of a diskette: B: on A:'s drive asks for its diskette, and the diskette is looked at, so that its volume
    // goes when it was changed for another.
    if(f->file && on_floppy(f->drive))
    {
        fs_volume *volume;

        if(vfs_volume(f->drive, &volume) == FS_NOT_READY) return SYSCALL_ERROR(DOS64_E_NOT_READY);
    }

    if(f->file && !vfs_valid(f->volume)) return SYSCALL_ERROR(E_INVALID_DISK_CHANGE);

    *out = f;

    return 0;
}

/** The file an entry has open, as locks know it. */
static lock_file lock_file_of(const open_file *f) { return (lock_file){f->volume, f->entry.parent, f->entry.position}; }

/**
 * Whether the running program may read or write @p length bytes of @p f at its position: no other's lock covers them.
 * A file in compatibility mode meets a lock as a critical error, as DOS had it.
 */
/** A read or write met another's lock: a critical error for a file in compatibility mode. */
static void lock_met(const open_file *f, bool writing)
{
    if((f->mode & DOS64_OPEN_SHARE) == DOS64_OPEN_SHARE_COMPAT) critical_note_sharing(f->drive, writing);
}

static int64_t check_locks(open_file *f, size_t length, bool writing)
{
    lock_file file = lock_file_of(f);

    if(locks_allow(&file, (lock_owner){f, process_current()->id}, f->position, length)) return 0;

    lock_met(f, writing);

    return SYSCALL_ERROR(DOS64_E_LOCK_VIOLATION);
}

int64_t files_read(int64_t handle, void *buffer, size_t length)
{
    open_file *f;
    int64_t    status = usable(handle, &f);

    if(status < 0) return status;

    if((f->mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_WRITE) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(f->device)
    {
        int64_t read = f->device->read(f->device, buffer, length);

        if(read < 0) critical_note(0, f->device->name, false, 0);

        return read;
    }

    if((status = check_locks(f, length, false)) < 0) return status;

    size_t    done = 0;
    fs_status read = f->volume->driver->file_read(f->file, f->position, buffer, length, &done);

    f->position += done;

    if(read == FS_IO_ERROR) critical_note(f->drive, NULL, false, (int64_t)done);

    if(read == FS_LOCK_VIOLATION) lock_met(f, false);

    return read == FS_OK ? (int64_t)done : syscall_fs_error(read);
}

int64_t files_write(int64_t handle, const void *buffer, size_t length)
{
    open_file *f;
    int64_t    status = usable(handle, &f);

    if(status < 0) return status;

    if((f->mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_READ) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(f->device)
    {
        int64_t written = f->device->write(f->device, buffer, length);

        if(written < 0) critical_note(0, f->device->name, true, (int64_t)length);

        return written;
    }

    const fs_driver *d = f->volume->driver;

    if(f->mode & DOS64_OPEN_APPEND) f->position = f->size;

    if((status = check_locks(f, length, true)) < 0) return status;

    // Nothing to write: the file ends at the position, as DOS has it.
    if(!length)
    {
        fs_status truncated = d->file_truncate(f->file, f->position);

        if(truncated == FS_OK) f->size = f->position;

        return truncated == FS_OK ? 0 : syscall_fs_error(truncated);
    }

    size_t    done    = 0;
    fs_status written = d->file_write(f->file, f->position, buffer, length, &done);

    f->position += done;

    if(f->position > f->size) f->size = f->position;

    if(written == FS_IO_ERROR || written == FS_READ_ONLY) critical_note(f->drive, NULL, true, (int64_t)done);

    if(written == FS_LOCK_VIOLATION) lock_met(f, true);

    // A short write on a full disk is not an error: the count says it.
    return written == FS_OK || (written == FS_NO_SPACE && done) ? (int64_t)done : syscall_fs_error(written);
}

static int64_t sys_read(syscall_frame *frame)
{
    void  *buffer = (void *)SYSCALL_ARG1(frame);
    size_t length = SYSCALL_ARG2(frame);

    if(!user_access(buffer, length, true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return files_read((int64_t)SYSCALL_ARG0(frame), buffer, length);
}

static int64_t sys_write(syscall_frame *frame)
{
    const void *buffer = (const void *)SYSCALL_ARG1(frame);
    size_t      length = SYSCALL_ARG2(frame);

    if(!user_access(buffer, length, false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return files_write((int64_t)SYSCALL_ARG0(frame), buffer, length);
}

static int64_t sys_seek(syscall_frame *frame)
{
    open_file *f;
    int64_t    offset = (int64_t)SYSCALL_ARG1(frame);
    int64_t    status = usable((int64_t)SYSCALL_ARG0(frame), &f);

    if(status < 0) return status;

    if(f->device) return 0;

    int64_t base;

    switch(SYSCALL_ARG2(frame))
    {
        case DOS64_SEEK_SET:
            base = 0;
            break;
        case DOS64_SEEK_CURRENT:
            base = (int64_t)f->position;
            break;
        case DOS64_SEEK_END:
            base = (int64_t)f->size;
            break;
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }

    if((offset < 0 && base + offset < 0) || (offset > 0 && base + offset < base)) return SYSCALL_ERROR(DOS64_E_SEEK);

    f->position = (uint64_t)(base + offset);

    return (int64_t)f->position;
}

static int64_t sys_truncate(syscall_frame *frame)
{
    open_file *f;
    int64_t    status = usable((int64_t)SYSCALL_ARG0(frame), &f);

    if(status < 0) return status;

    if(f->device) return 0;

    if((f->mode & DOS64_OPEN_ACCESS) == DOS64_OPEN_READ) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    fs_status truncated = f->volume->driver->file_truncate(f->file, f->position);

    if(truncated == FS_OK) f->size = f->position;

    return syscall_fs_error(truncated);
}

static int64_t sys_flush(syscall_frame *frame)
{
    open_file *f;
    int64_t    status = usable((int64_t)SYSCALL_ARG0(frame), &f);

    if(status < 0 || f->device) return status;

    // The file's entry goes out when it is closed; a flush writes what the volume and the cache hold.
    if(f->volume->driver->flush) f->volume->driver->flush(f->volume);

    const drive *d = drives_get(f->drive);

    if(d && d->device && bcache_flush(d->device) != BLOCK_OK) return SYSCALL_ERROR(DOS64_E_WRITE_FAULT);

    return 0;
}

static void time_out(const fs_time *in, dos64_time *out)
{ *out = (dos64_time){in->year, in->month, in->day, in->hour, in->minute, in->second, in->hundredths}; }

static int64_t sys_file_info(syscall_frame *frame)
{
    open_file      *f;
    dos64_file_info info;
    int64_t         status = usable((int64_t)SYSCALL_ARG0(frame), &f);

    if(status < 0) return status;

    base_memset(&info, 0, sizeof(info));

    if(f->file)
    {
        info.size       = f->size;
        info.attributes = f->entry.attributes;
        info.drive      = (uint8_t)f->drive;
        time_out(&f->entry.created, &info.created);
        time_out(&f->entry.modified, &info.modified);
        time_out(&f->entry.accessed, &info.accessed);
    }
    else
        info.drive = 0xFF;

    return user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

static void time_in(const dos64_time *in, fs_time *out)
{ *out = (fs_time){in->year, in->month, in->day, in->hour, in->minute, in->second, in->hundredths}; }

/** DOS64_SYS_SHARING_RETRY: how many times, and how far apart, a refused open is tried again (AX=440Bh). */
static int64_t sys_sharing_retry(syscall_frame *frame)
{
    if(SYSCALL_ARG0(frame)) share_retries = (unsigned)(SYSCALL_ARG0(frame) > 0xFFFF ? 0xFFFF : SYSCALL_ARG0(frame));

    share_pause = (unsigned)(SYSCALL_ARG1(frame) > 1000 ? 1000 : SYSCALL_ARG1(frame));

    return 0;
}

/** DOS64_SYS_LOCK: locks or unlocks a byte range (AH=5Ch). */
static int64_t sys_lock(syscall_frame *frame)
{
    process   *p = process_current();
    open_file *f = handle_get(p, (int64_t)SYSCALL_ARG0(frame));

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(!f->file || SYSCALL_ARG3(frame) > DOS64_UNLOCK_RANGE) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    lock_file   file  = lock_file_of(f);
    lock_owner  owner = {f, p->id};
    bool        lock  = SYSCALL_ARG3(frame) == DOS64_LOCK_RANGE;
    uint64_t    start = SYSCALL_ARG1(frame), length = SYSCALL_ARG2(frame);
    lock_status status = lock ? locks_add(&file, owner, start, length) : locks_remove(&file, owner, start, length);

    if(status == LOCK_FULL) return SYSCALL_ERROR(DOS64_E_SHARING_BUFFER_FULL);

    if(status != LOCK_OK) return SYSCALL_ERROR(DOS64_E_LOCK_VIOLATION);

    // A server's other clients are kept out too; what it refuses, DOS64 does not keep.
    if(f->volume->driver->file_lock)
    {
        fs_status remote = f->volume->driver->file_lock(f->file, start, length, lock);

        if(remote != FS_OK && lock)
        {
            locks_remove(&file, owner, start, length);
            return syscall_fs_error(remote);
        }
    }

    return 0;
}

static int64_t sys_set_file_times(syscall_frame *frame)
{
    open_file *f;
    int64_t    status  = usable((int64_t)SYSCALL_ARG0(frame), &f);
    uint64_t   from[3] = {SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), SYSCALL_ARG3(frame)};
    dos64_time times[3];

    if(status < 0) return status;
    if(!f->file) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
    if(!f->volume->driver->set_times) return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);

    for(int i = 0; i < 3; i++)
        if(from[i] && (status = user_read(&times[i], (const void *)from[i], sizeof(times[i]))) < 0) return status;

    for(int i = 0; i < 3; i++)
        if(from[i])
        {
            time_in(&times[i], &f->times[i]);
            f->times_given[i] = true;

            if(i == 0) f->entry.created = f->times[i];
            if(i == 1) f->entry.modified = f->times[i];
            if(i == 2) f->entry.accessed = f->times[i];
        }

    return syscall_fs_error(f->volume->driver->set_times(f->volume, &f->entry, from[0] ? &f->times[0] : NULL,
                                                         from[1] ? &f->times[1] : NULL, from[2] ? &f->times[2] : NULL));
}

void files_init(void)
{
    syscall_register(DOS64_SYS_OPEN, sys_open);
    syscall_register(DOS64_SYS_CREATE, sys_create);
    syscall_register(DOS64_SYS_READ, sys_read);
    syscall_register(DOS64_SYS_WRITE, sys_write);
    syscall_register(DOS64_SYS_SEEK, sys_seek);
    syscall_register(DOS64_SYS_TRUNCATE, sys_truncate);
    syscall_register(DOS64_SYS_FLUSH, sys_flush);
    syscall_register(DOS64_SYS_FILE_INFO, sys_file_info);
    syscall_register(DOS64_SYS_SET_FILE_TIMES, sys_set_file_times);
    syscall_register(DOS64_SYS_SHARING_RETRY, sys_sharing_retry);
    syscall_register(DOS64_SYS_LOCK, sys_lock);
}
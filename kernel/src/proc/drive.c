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
 * @file drive.c
 * @brief The drive syscalls: the current drive, drive information, volume labels and SUBST drives.
 */

#include <base/string.h>

#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/syscalls.h"

/** Drive letters, A: to Z:, until LASTDRIVE= says otherwise. */
static int last_drive = 26;

void drive_set_last(int letters)
{
    // Never fewer than the drives there are.
    int needed = 0;

    for(int i = 0; i < DRIVE_COUNT; i++)
        if(drives_get(i)) needed = i + 1;

    last_drive = letters < needed ? needed : letters > 26 ? 26 : letters;
}

int drive_last(void) { return last_drive; }

static int64_t sys_get_drive(syscall_frame *frame)
{
    (void)frame;

    return vfs_current_drive();
}

static int64_t sys_set_drive(syscall_frame *frame)
{
    int drive = (int)SYSCALL_ARG0(frame);

    // DOS ignores a drive that is not there, and answers the number of letters all the same. An assigned letter becomes
    // current under its own name (D177).
    vfs_set_current_drive(drive);

    return last_drive;
}

/** The drive of an argument that is 0 for the current drive and 1 for A:, or the one ASSIGN sends it to. */
static int drive_of(uint64_t argument) { return vfs_assigned(argument ? (int)argument - 1 : vfs_current_drive()); }

static int64_t sys_drive_info(syscall_frame *frame)
{
    int          asked = SYSCALL_ARG0(frame) ? (int)SYSCALL_ARG0(frame) - 1 : vfs_current_drive();
    int          index = drive_of(SYSCALL_ARG0(frame));
    const drive *d     = index >= 0 && index < DRIVE_COUNT && !vfs_joined(index) ? drives_get(index) : NULL;

    if(!d) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_volume_info info;
    fs_status      status = vfs_volume_info(index, &info);

    if(status != FS_OK) return syscall_fs_error(status);

    dos64_drive_info out;

    base_memset(&out, 0, sizeof(out));
    base_strlcpy(out.filesystem, info.type, sizeof(out.filesystem));
    base_strlcpy(out.label, info.label, sizeof(out.label));
    out.serial        = info.serial;
    out.cluster_size  = info.cluster_size;
    out.clusters      = info.clusters;
    out.free_clusters = info.free_clusters;
    // A SUBST drive tells its host's kind, and that it is one.
    const drive *kind = d->kind == DRIVE_SUBST ? drives_get(d->host) : d;

    out.flags =
        (d->kind == DRIVE_SUBST ? DOS64_DRIVE_FLAG_SUBST : 0) | (asked != index ? DOS64_DRIVE_FLAG_ASSIGNED : 0);
    out.kind = kind->kind == DRIVE_FLOPPY    ? DOS64_DRIVE_FLOPPY
               : kind->kind == DRIVE_CDROM   ? DOS64_DRIVE_CDROM
               : kind->kind == DRIVE_RAM     ? DOS64_DRIVE_RAM
               : kind->kind == DRIVE_NETWORK ? DOS64_DRIVE_NETWORK
                                             : DOS64_DRIVE_FIXED;

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

static int64_t sys_set_label(syscall_frame *frame)
{
    char           label[64];
    int            asked = SYSCALL_ARG0(frame) ? (int)SYSCALL_ARG0(frame) - 1 : vfs_current_drive();
    int            drive = drive_of(SYSCALL_ARG0(frame));
    unsigned short hvpb;
    int64_t        status = user_string(label, (const char *)SYSCALL_ARG1(frame), sizeof(label));

    if(status < 0) return status;

    if(drive < 0 || drive >= DRIVE_COUNT || !drives_get(drive)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    // A SUBST drive has no label of its own, nor an assigned letter (D177).
    if(drives_get(drive)->kind == DRIVE_SUBST || asked != drive) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_status result = vfs_volume(drive, &hvpb);

    if(result == FS_OK) result = ifs_set_label(hvpb, label);

    return syscall_fs_error(result);
}

/**
 * The directory @p path names, as the disk names it ("\\DIR"), on drive @p host: FS_NOT_DIRECTORY when it is no
 * directory. Names given by their aliases are kept by their long names, which a code page or a clash that changes an
 * alias leaves (D392).
 */
static fs_status named_directory(const char *path, int *host, char *named, size_t size, bool canonical)
{
    ifs_target *t      = kmalloc(sizeof(*t));
    fs_entry   *e      = kmalloc(sizeof(*e));
    fs_status   result = !t || !e ? FS_NO_MEMORY : canonical ? vfs_target_canonical(path, t) : vfs_target(path, t);

    if(result == FS_OK) result = ifs_info(t, e);
    if(result == FS_OK && !(e->attributes & FS_ATTR_DIRECTORY)) result = FS_NOT_DIRECTORY;
    if(result == FS_OK) result = ifs_named(t, named, size);

    if(result == FS_OK)
    {
        result = ifs_long_names(t, e, named, size);
        vfs_release(t->hvpb);
    }

    // Without its drive.
    if(result == FS_OK)
    {
        *host = t->drive;
        base_memmove(named, named + 2, base_strlen(named + 2) + 1);

        if(!named[0]) base_strlcpy(named, "\\", size);
    }

    kfree(t);
    kfree(e);
    return result;
}

static int64_t sys_subst(syscall_frame *frame)
{
    char    path[FS_PATH_MAX], named[FS_PATH_MAX];
    int     index = (int)SYSCALL_ARG0(frame) - 1, host = 0;
    int64_t status = user_string(path, (const char *)SYSCALL_ARG1(frame), sizeof(path));

    if(status < 0) return status;

    // A letter DOS has room for (LASTDRIVE), and not in use.
    if(index < 0 || index >= last_drive || drives_get(index)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    // The directory where it really is, with its names as the disk has them.
    fs_status result = named_directory(path, &host, named, sizeof(named), false);

    if(result == FS_NOT_READY || result == FS_LOCKED) return syscall_fs_error(result);

    if(result != FS_OK) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(!drives_subst(index, host, named)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    vfs_drive_ended(index);
    return 0;
}

static int64_t sys_unsubst(syscall_frame *frame)
{
    int          index = (int)SYSCALL_ARG0(frame) - 1;
    const drive *d     = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;

    // The current drive cannot go away under the program on it.
    if(!d || d->kind != DRIVE_SUBST || index == vfs_current_drive()) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    drives_unsubst(index);
    vfs_drive_ended(index);
    return 0;
}

static int64_t sys_subst_path(syscall_frame *frame)
{
    int          index = (int)SYSCALL_ARG0(frame) - 1;
    const drive *d     = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;
    char         path[FS_PATH_MAX + 2];

    if(!d || d->kind != DRIVE_SUBST) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    path[0] = (char)('A' + d->host);
    path[1] = ':';
    base_strlcpy(path + 2, d->path, sizeof(path) - 2);

    return user_put_string((char *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), path);
}

/** Counts a directory's entries but . and .., for JOIN, which wants an empty one. */
static bool count_entry(void *context, const fs_entry *entry)
{
    if(base_strcmp(entry->name, ".") && base_strcmp(entry->name, "..")) ++*(int *)context;

    return true;
}

/** Whether the drive is one of its own, with a volume: not SUBST, a share, joined or assigned elsewhere. */
static bool joinable(int index)
{
    const drive *d = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;

    return d && d->kind != DRIVE_SUBST && d->kind != DRIVE_NETWORK && !vfs_joined(index) &&
           vfs_assigned(index) == index;
}

static int64_t sys_join(syscall_frame *frame)
{
    char    path[FS_PATH_MAX], canonical[FS_PATH_MAX], named[FS_PATH_MAX];
    int     index = (int)SYSCALL_ARG0(frame) - 1, host, entries = 0;
    int64_t status = user_string(path, (const char *)SYSCALL_ARG1(frame), sizeof(path));

    if(status < 0) return status;

    // A drive of its own that is not current, and that no other drive is joined to (D178).
    if(!joinable(index) || index == vfs_current_drive()) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        int on;

        if(vfs_join_path(i, &on) && on == index) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);
    }

    // An empty directory, not a root, on another drive of its own, with its names as the disk has them.
    fs_status result = vfs_resolve(path, &host, canonical, sizeof(canonical));

    if(result == FS_OK && (!joinable(host) || host == index || !base_strcmp(canonical + 2, "\\")))
        return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    if(result == FS_OK) result = named_directory(canonical, &host, named, sizeof(named), true);
    if(result == FS_OK) result = vfs_list(canonical, count_entry, &entries);

    if(result == FS_NOT_READY || result == FS_LOCKED) return syscall_fs_error(result);

    if(result != FS_OK) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(entries) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(!vfs_join(index, host, named)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    return 0;
}

static int64_t sys_unjoin(syscall_frame *frame)
{
    int index = (int)SYSCALL_ARG0(frame) - 1;

    if(!vfs_joined(index)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    vfs_unjoin(index);
    return 0;
}

static int64_t sys_join_path(syscall_frame *frame)
{
    int         index = (int)SYSCALL_ARG0(frame) - 1, host;
    const char *at    = vfs_join_path(index, &host);
    char        path[FS_PATH_MAX + 2];

    if(!at) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    path[0] = (char)('A' + host);
    path[1] = ':';
    base_strlcpy(path + 2, at, sizeof(path) - 2);

    return user_put_string((char *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), path);
}

static int64_t sys_assign(syscall_frame *frame)
{
    int from = (int)SYSCALL_ARG0(frame) - 1, to = (int)SYSCALL_ARG1(frame) - 1;

    if(from < 0 || from >= last_drive || (to >= 0 && to >= last_drive) || !vfs_assign(from, to < 0 ? -1 : to))
        return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    return 0;
}

static int64_t sys_assigned(syscall_frame *frame)
{
    int index = (int)SYSCALL_ARG0(frame) - 1;

    if(index < 0 || index >= DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    int to = vfs_assigned(index);

    return to == index ? 0 : to + 1;
}

static int64_t sys_floppy_letter(syscall_frame *frame)
{
    uint64_t letter = SYSCALL_ARG0(frame);

    if(letter > 2 || !vfs_single_floppy()) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(letter) vfs_set_floppy_letter((int)letter - 1);

    return vfs_floppy_letter() + 1;
}

void drive_syscalls_init(void)
{
    syscall_register(DOS64_SYS_GET_DRIVE, sys_get_drive);
    syscall_register(DOS64_SYS_SET_DRIVE, sys_set_drive);
    syscall_register(DOS64_SYS_DRIVE_INFO, sys_drive_info);
    syscall_register(DOS64_SYS_SET_LABEL, sys_set_label);
    syscall_register(DOS64_SYS_FLOPPY_LETTER, sys_floppy_letter);
    syscall_register(DOS64_SYS_SUBST, sys_subst);
    syscall_register(DOS64_SYS_UNSUBST, sys_unsubst);
    syscall_register(DOS64_SYS_SUBST_PATH, sys_subst_path);
    syscall_register(DOS64_SYS_ASSIGN, sys_assign);
    syscall_register(DOS64_SYS_ASSIGNED, sys_assigned);
    syscall_register(DOS64_SYS_JOIN, sys_join);
    syscall_register(DOS64_SYS_UNJOIN, sys_unjoin);
    syscall_register(DOS64_SYS_JOIN_PATH, sys_join_path);
}
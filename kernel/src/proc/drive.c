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
 * @brief The drive syscalls: the current drive, drive information and volume labels.
 */

#include <base/string.h>

#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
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

    // DOS ignores a drive that is not there, and answers the number of letters all the same.
    if(drive >= 0 && drive < DRIVE_COUNT && drives_get(drive)) vfs_set_current_drive(drive);

    return last_drive;
}

/** The drive of an argument that is 0 for the current drive and 1 for A:. */
static int drive_of(uint64_t argument) { return argument ? (int)argument - 1 : vfs_current_drive(); }

static int64_t sys_drive_info(syscall_frame *frame)
{
    int          index = drive_of(SYSCALL_ARG0(frame));
    const drive *d     = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;

    if(!d) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_volume     *volume;
    fs_volume_info info;
    fs_status      status = vfs_volume(index, &volume);

    if(status == FS_OK) status = volume->driver->info(volume, &info);

    if(status != FS_OK) return syscall_fs_error(status);

    dos64_drive_info out;

    base_memset(&out, 0, sizeof(out));
    base_strlcpy(out.filesystem, info.type, sizeof(out.filesystem));
    base_strlcpy(out.label, info.label, sizeof(out.label));
    out.serial        = info.serial;
    out.cluster_size  = info.cluster_size;
    out.clusters      = info.clusters;
    out.free_clusters = info.free_clusters;
    out.kind          = d->kind == DRIVE_FLOPPY  ? DOS64_DRIVE_FLOPPY
                        : d->kind == DRIVE_CDROM ? DOS64_DRIVE_CDROM
                        : d->kind == DRIVE_RAM   ? DOS64_DRIVE_RAM
                                                 : DOS64_DRIVE_FIXED;

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

static int64_t sys_set_label(syscall_frame *frame)
{
    char       label[64];
    int        drive = drive_of(SYSCALL_ARG0(frame));
    fs_volume *volume;
    int64_t    status = user_string(label, (const char *)SYSCALL_ARG1(frame), sizeof(label));

    if(status < 0) return status;

    if(drive < 0 || drive >= DRIVE_COUNT || !drives_get(drive)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_status result = vfs_volume(drive, &volume);

    if(result == FS_OK && !volume->driver->set_label) return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);

    if(result == FS_OK) result = volume->driver->set_label(volume, label);

    return syscall_fs_error(result);
}

void drive_syscalls_init(void)
{
    syscall_register(DOS64_SYS_GET_DRIVE, sys_get_drive);
    syscall_register(DOS64_SYS_SET_DRIVE, sys_set_drive);
    syscall_register(DOS64_SYS_DRIVE_INFO, sys_drive_info);
    syscall_register(DOS64_SYS_SET_LABEL, sys_set_label);
}
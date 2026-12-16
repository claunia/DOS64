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
 * @file ioctl.c
 * @brief The IOCTL syscall: device information, raw mode and input and output status of handles, and SCSI passthrough.
 */

#include <base/string.h>

#include "block/block.h"
#include "console/con.h"
#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/syscalls.h"

static bool is_con(const open_file *f) { return f->device && !base_strcmp(f->device->name, "CON"); }

/** DOS64_IOCTL_SCSI: the command passed through to @p index's device. */
static int64_t scsi_passthrough(int index, void *argument)
{
    const drive       *d = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;
    dos64_scsi_request user;
    int64_t            status;

    if(!d) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    if((status = user_read(&user, argument, sizeof(user))) < 0) return status;

    if(user.direction > DOS64_SCSI_OUT || user.length > 64 * 1024 || !user.cdb_length ||
       user.cdb_length > sizeof(user.cdb))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    bool moves = user.direction != DOS64_SCSI_NONE && user.length;

    if(moves && !user_access(user.buffer, user.length, user.direction == DOS64_SCSI_IN))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // The data goes through kernel memory, which the driver may reach at any time.
    block_scsi_request request = {.cdb_length = user.cdb_length,
                                  .direction  = user.direction == DOS64_SCSI_IN    ? BLOCK_SCSI_IN
                                                : user.direction == DOS64_SCSI_OUT ? BLOCK_SCSI_OUT
                                                                                   : BLOCK_SCSI_NONE,
                                  .length     = moves ? user.length : 0,
                                  .timeout    = user.timeout};

    base_memcpy(request.cdb, user.cdb, user.cdb_length);

    if(moves && !(request.buffer = kmalloc(user.length))) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(moves && request.direction == BLOCK_SCSI_OUT) base_memcpy(request.buffer, user.buffer, user.length);

    block_status result = block_scsi(d->device, &request);

    if(moves && request.direction == BLOCK_SCSI_IN && request.transferred)
        base_memcpy(user.buffer, request.buffer, request.transferred);

    kfree(request.buffer);

    user.status       = request.status;
    user.transferred  = request.transferred;
    user.sense_length = request.status ? (uint8_t)sizeof(request.sense) : 0;
    base_memcpy(user.sense, request.sense, sizeof(user.sense));

    if((status = user_write(argument, &user, sizeof(user))) < 0) return status;

    switch(result)
    {
        case BLOCK_OK:
            return 0;
        case BLOCK_UNSUPPORTED:
            return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
        case BLOCK_TIMEOUT:
            return SYSCALL_ERROR(DOS64_E_NOT_READY);
        default:
            return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
    }
}

static int64_t sys_ioctl(syscall_frame *frame)
{
    // Drive IOCTLs take a drive where the others take a handle.
    if(SYSCALL_ARG1(frame) == DOS64_IOCTL_SCSI)
    {
        uint64_t drive = SYSCALL_ARG0(frame);

        return scsi_passthrough(drive ? (int)drive - 1 : vfs_current_drive(), (void *)SYSCALL_ARG2(frame));
    }

    open_file *f = handle_get(process_current(), (int64_t)SYSCALL_ARG0(frame));

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    switch(SYSCALL_ARG1(frame))
    {
        case DOS64_IOCTL_GET_INFO:
            if(!f->device) return f->drive;

            return f->device->info | (is_con(f) && con_is_raw() ? DOS64_DEVICE_RAW : 0);

        case DOS64_IOCTL_SET_INFO:
            if(!f->device) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

            if(is_con(f)) con_set_raw(SYSCALL_ARG2(frame) & DOS64_DEVICE_RAW);

            return 0;

        case DOS64_IOCTL_INPUT:
            if(f->device) return f->device->input_ready(f->device) ? 1 : 0;

            return f->position < f->size ? 1 : 0;

        case DOS64_IOCTL_OUTPUT:
            return 1;

        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

void ioctl_syscalls_init(void) { syscall_register(DOS64_SYS_IOCTL, sys_ioctl); }
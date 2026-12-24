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
 * @file fsattach.c
 * @brief The installable file systems' system calls: OS/2's DosFSAttach, DosQueryFSAttach and DosFSCtl (D392).
 *
 * A drive is attached to a remote FSD that FS_ATTACH takes it for, and so is a printer, \DEV\LPTn, whose print jobs
 * then go to the FSD (D266). NET's structure given to an FSD that answers UNC names gets NET LOGON's logon, as NET
 * USE's does. FS_CTL passes a program's function to the FSD of an open file, a path or a name, the functions from
 * 0x8000 being the kernel's own but for the network's, 0x8100 to 0x81FF, which go to a remote FSD by name through
 * netctl.c, as NET's own calls send them.
 */

#include <base/string.h>

#include "core/netctl.h"
#include "core/printers.h"
#include "core/redirect.h"
#include "core/syscall.h"
#include "dev/chardev.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define CTL_BYTES_MAX 0x10000  ///< The most FS_CTL passes each way.

/** The drive of a name "X:", or -1. */
static int drive_of(const char *name)
{
    int letter = (name[0] | 0x20) - 'a';

    return name[0] && name[1] == ':' && !name[2] && letter >= 0 && letter < DRIVE_COUNT ? letter : -1;
}

/** LPTn of a device's name "\\DEV\\LPTn", 0 for LPT1, or -1. */
static int printer_of(const char *name)
{
    if(base_strncasecmp(name, "\\DEV\\LPT", 8) || name[8] < '1' || name[8] > '0' + PRINTERS || name[9]) return -1;

    return name[8] - '1';
}

static int64_t sys_fs_attach(syscall_frame *frame)
{
    char     device[FS_PATH_MAX], name[16];
    uint64_t size = SYSCALL_ARG3(frame), flag = SYSCALL_ARG4(frame);
    int64_t  status = user_string(device, (const char *)SYSCALL_ARG0(frame), sizeof(device));

    if(status >= 0) status = user_string(name, (const char *)SYSCALL_ARG1(frame), sizeof(name));

    if(status < 0) return status;

    if(flag > DOS64_FS_DETACH || size > 0xFFFF) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int drive = drive_of(device), printer = printer_of(device);

    // A remote FSD of the name, which takes drives and devices as OS/2's do.
    const ifs_fsd *fsd = ifs_find_fsd(name);

    if(!fsd || !(fsd->attribute & FSA_REMOTE)) return SYSCALL_ERROR(DOS64_E_NO_REDIRECTOR);

    // The devices an FSD may attach are the printers, whose jobs it then takes (D266).
    if(drive < 0 && printer < 0) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    if(flag == DOS64_FS_DETACH)
    {
        if(printer >= 0)
            return redirect_printer_fsd(printer) == fsd ? redirect_detach_printer(printer)
                                                        : SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

        unsigned short hvpb;

        if(vfs_volume(drive, &hvpb) != FS_OK || ifs_fsd_of(hvpb) != fsd) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

        fs_status result = vfs_detach_drive(drive, false);

        return result == FS_NOT_FOUND ? SYSCALL_ERROR(DOS64_E_INVALID_DRIVE) : syscall_fs_error(result);
    }

    uint8_t *data = kmalloc(size > sizeof(dos64_net_use) ? size : sizeof(dos64_net_use));

    if(!data) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(size && (status = user_read(data, (const void *)SYSCALL_ARG2(frame), size)) < 0)
    {
        kfree(data);
        return status;
    }

    // NET's structure, to a remote FSD, names the drive's server and share, as the drive is shown; one that answers UNC
    // names gets NET LOGON's logon when it names no user, as NET USE's. NFS.IFS's names are no UNC names.
    dos64_net_use *use   = (dos64_net_use *)data;
    bool           net   = (fsd->attribute & FSA_REMOTE) && size >= sizeof(*use) && use->size >= sizeof(*use);
    const char    *shown = NULL;

    if(net)
    {
        use->unc[sizeof(use->unc) - 1]           = '\0';
        use->user[sizeof(use->user) - 1]         = '\0';
        use->password[sizeof(use->password) - 1] = '\0';
        use->domain[sizeof(use->domain) - 1]     = '\0';

        if(fsd->attribute & FSA_UNC) redirect_fill_logon(use);

        shown = use->unc;
    }

    if(printer >= 0)
        status = redirect_attach_printer(printer, fsd, shown ? shown : fsd->name, data, (unsigned short)size);
    else
    {
        int error = vfs_attach_drive(drive, fsd, shown, data, (unsigned short)size);

        status = error ? SYSCALL_ERROR(error) : 0;
    }

    base_memset(data, 0, size > sizeof(dos64_net_use) ? size : sizeof(dos64_net_use));
    kfree(data);
    return status;
}

/** Describes drive @p drive in @p info. */
static int64_t describe_drive(int index, dos64_fs_attach_info *info)
{
    const drive   *d     = drives_get(index);
    int            drive = index;
    unsigned short hvpb;

    if(!d || vfs_joined(drive)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_status status = vfs_volume(drive, &hvpb);

    if(status == FS_NOT_FOUND || status == FS_NOT_FS) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    if(status != FS_OK) return syscall_fs_error(status);

    const ifs_fsd *fsd = ifs_fsd_of(hvpb);

    info->type    = d->kind == DRIVE_NETWORK ? DOS64_FSAT_REMOTEDRV : DOS64_FSAT_LOCALDRV;
    info->name[0] = (char)('A' + drive);
    info->name[1] = ':';
    base_strlcpy(info->fsd_name, fsd ? fsd->name : "", sizeof(info->fsd_name));

    // What a network drive was attached to: its share.
    if(d->kind == DRIVE_NETWORK)
    {
        info->data_length = (uint32_t)base_strlcpy((char *)info->data, d->path, sizeof(info->data));

        if(info->data_length >= sizeof(info->data)) info->data_length = sizeof(info->data) - 1;
    }

    return 0;
}

/** Describes the character device @p device in @p info: a printer attached to an FSD is that FSD's. */
static void describe_device(const char_device *device, dos64_fs_attach_info *info)
{
    info->type = DOS64_FSAT_CHARDEV;
    base_strlcpy(info->name, "\\DEV\\", sizeof(info->name));
    base_strlcat(info->name, device->name, sizeof(info->name));

    int            printer = printer_of(info->name);
    const ifs_fsd *fsd     = printer >= 0 ? redirect_printer_fsd(printer) : NULL;
    char           share[260];

    if(!fsd) return;

    info->type = DOS64_FSAT_PSEUDODEV;
    base_strlcpy(info->fsd_name, fsd->name, sizeof(info->fsd_name));

    // What it was attached to: its share.
    if(printers_network(printer, share, sizeof(share)))
    {
        info->data_length = (uint32_t)base_strlcpy((char *)info->data, share, sizeof(info->data));

        if(info->data_length >= sizeof(info->data)) info->data_length = sizeof(info->data) - 1;
    }
}

static int64_t sys_fs_query_attach(syscall_frame *frame)
{
    dos64_fs_attach_info info;
    uint64_t             ordinal = SYSCALL_ARG1(frame), level = SYSCALL_ARG2(frame);
    void                *out = (void *)SYSCALL_ARG3(frame);
    uint32_t             size;
    int64_t              status = user_read(&size, out, sizeof(size));

    if(status < 0) return status;

    if(size < sizeof(info)) return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    base_memset(&info, 0, sizeof(info));
    info.size = sizeof(info);

    switch(level)
    {
        case DOS64_FSAIL_QUERYNAME:
        {
            char name[FS_PATH_MAX];

            if((status = user_string(name, (const char *)SYSCALL_ARG0(frame), sizeof(name))) < 0) return status;

            int drive = drive_of(name);

            if(drive >= 0)
            {
                status = describe_drive(drive, &info);
                break;
            }

            const char        *bare   = !base_strncasecmp(name, "\\DEV\\", 5) ? name + 5 : name;
            const char_device *device = chardev_find(bare);

            if(!device) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

            describe_device(device, &info);
            break;
        }
        case DOS64_FSAIL_DRVNUMBER:
        {
            int drive = -1;

            for(int i = 0, seen = 0; i < DRIVE_COUNT && drive < 0; i++)
                if(drives_get(i) && !vfs_joined(i) && (uint64_t)++seen == ordinal) drive = i;

            if(!ordinal || drive < 0) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

            status = describe_drive(drive, &info);
            break;
        }
        case DOS64_FSAIL_DEVNUMBER:
        {
            const char_device *device = ordinal && ordinal <= 0xFFFF ? chardev_at((unsigned)ordinal - 1) : NULL;

            if(!device) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

            describe_device(device, &info);
            break;
        }
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    }

    return status < 0 ? status : user_write(out, &info, sizeof(info));
}

static int64_t sys_fs_ctl(syscall_frame *frame)
{
    dos64_fs_ctl_request request;
    void                *at     = (void *)SYSCALL_ARG0(frame);
    int64_t              status = user_read(&request, at, sizeof(request));

    if(status < 0) return status;

    if(request.size < sizeof(request)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // DOS64's functions are its kernel's to send, but for the network's, which NET sends as any program may.
    bool network = netctl_function(request.function);

    if(request.function > 0xFFFF || (request.function >= 0x8000 && !network))
        return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(request.parameters_size > CTL_BYTES_MAX || request.data_size > CTL_BYTES_MAX ||
       request.parameters_length > request.parameters_size || request.data_length > request.data_size)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((request.parameters_size && !user_access(request.parameters, request.parameters_size, true)) ||
       (request.data_size && !user_access(request.data, request.data_size, true)))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // The FSD, and what it is routed by.
    union argdat   arg;
    unsigned short type;
    const ifs_fsd *fsd = NULL;
    ifs_target    *t   = NULL;
    char           route[FS_PATH_MAX];

    switch(request.method)
    {
        case DOS64_FSCTL_HANDLE:
        {
            open_file *f = handle_get(process_current(), request.handle);

            if(!f || !f->is_file) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

            fsd    = ifs_fsd_of(f->ifs.hvpb);
            arg.sf = (struct sf){&f->ifs.fsi, &f->ifs.fsd};
            type   = FSCTL_ARG_FILEINSTANCE;
            break;
        }
        case DOS64_FSCTL_PATHNAME:
        {
            if((status = user_string(route, request.route, sizeof(route))) < 0) return status;

            if(!(t = kmalloc(sizeof(*t)))) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

            fs_status found = vfs_target(route, t);

            if(found != FS_OK)
            {
                kfree(t);
                return syscall_fs_error(found);
            }

            fsd    = ifs_fsd_of(t->hvpb);
            arg.cd = (struct cd){&t->cdfsi, &t->cdfsd, t->name, t->cur_end};
            type   = FSCTL_ARG_CURNAME;
            break;
        }
        case DOS64_FSCTL_FSDNAME:
        {
            if((status = user_string(route, request.route, sizeof(route))) < 0) return status;

            // The network's functions find no redirector, as NET USE's DOS64_SYS_FS_ATTACH does.
            if(!(fsd = ifs_find_fsd(route)))
                return SYSCALL_ERROR(network ? DOS64_E_NO_REDIRECTOR : DOS64_E_INVALID_DRIVE);

            arg.fsdname.pName = (char *)fsd->name;
            type              = FSCTL_ARG_NULL;
            break;
        }
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }

    // The program's bytes go in and come back through the kernel's own copies.
    uint8_t *parameters = request.parameters_size ? kmalloc(request.parameters_size) : NULL;
    uint8_t *data       = request.data_size ? kmalloc(request.data_size) : NULL;
    int      error      = 0;

    if((request.parameters_size && !parameters) || (request.data_size && !data))
        error = ERROR_NOT_ENOUGH_MEMORY;
    else if(!network && (!fsd || !fsd->fsctl))
        error = ERROR_NOT_SUPPORTED;

    unsigned long parameters_io = request.parameters_length, data_io = request.data_length;

    if(!error && request.parameters_length)
        status = user_read(parameters, request.parameters, request.parameters_length);

    if(!error && request.data_length && status >= 0) status = user_read(data, request.data, request.data_length);

    // The network's are checked as NET's calls check them, given NET LOGON's logon, and give no parameters back.
    if(!error && status >= 0 && network)
    {
        error = netctl_send(fsd, type, (unsigned short)request.function, parameters, request.parameters_length, data,
                            request.data_size, &data_io);
        parameters_io = 0;
    }
    else if(!error && status >= 0)
        error = fsd->fsctl(&arg, type, (unsigned short)request.function, (char *)parameters, request.parameters_size,
                           &parameters_io, (char *)data, request.data_size, &data_io);

    if(status >= 0 && !error)
    {
        if(parameters_io > request.parameters_size || data_io > request.data_size)
            error = ERROR_BUFFER_OVERFLOW;
        else
        {
            if(parameters_io) status = user_write(request.parameters, parameters, parameters_io);
            if(status >= 0 && data_io) status = user_write(request.data, data, data_io);
        }
    }

    request.parameters_length = (uint32_t)parameters_io;
    request.data_length       = (uint32_t)data_io;

    // A password the parameters held goes with them.
    if(parameters) base_memset(parameters, 0, request.parameters_size);

    kfree(parameters);
    kfree(data);
    kfree(t);

    if(status < 0) return status;

    int64_t written = user_write(at, &request, sizeof(request));

    if(error == ERROR_BUFFER_OVERFLOW) return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    // An FSD's error is DOS's code, or its own from 0xEF00, which the program gets as it is.
    if(error) return SYSCALL_ERROR(error);

    return written;
}

void fsattach_syscalls_init(void)
{
    syscall_register(DOS64_SYS_FS_ATTACH, sys_fs_attach);
    syscall_register(DOS64_SYS_FS_QUERY_ATTACH, sys_fs_query_attach);
    syscall_register(DOS64_SYS_FS_CTL, sys_fs_ctl);
}
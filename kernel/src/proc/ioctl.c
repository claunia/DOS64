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

#include "block/bcache.h"
#include "block/block.h"
#include "console/con.h"
#include "core/log.h"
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

    // A SUBST drive is a directory, and a network drive a share, with no device of their own.
    if(!d || d->kind == DRIVE_SUBST || d->kind == DRIVE_NETWORK) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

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

/** A drive argument: a drive letter's volume (@p index set), or a physical disk (@p index -1); NULL for none. */
static block_device *drive_device(uint64_t argument, int *index)
{
    *index = -1;

    if(argument >= DOS64_DISK_FIRST)
    {
        // Physical disks: the devices that are not partitions, in the order they were found.
        uint64_t wanted = argument - DOS64_DISK_FIRST, n = 0;

        for(uint32_t i = 0; i < block_count(); i++)
        {
            block_device *b = block_get(i);

            if(b && !b->parent && n++ == wanted) return b;
        }

        return NULL;
    }

    int          letter = argument ? (int)argument - 1 : vfs_current_drive();
    const drive *d      = letter >= 0 && letter < DRIVE_COUNT ? drives_get(letter) : NULL;

    // A SUBST drive is a directory: disk utilities must not reach its host's sectors through it. A share has none.
    if(d && (d->kind == DRIVE_SUBST || d->kind == DRIVE_NETWORK)) d = NULL;

    *index = d ? letter : -1;
    return d ? d->device : NULL;
}

static int64_t block_error(block_status status)
{
    switch(status)
    {
        case BLOCK_OK:
            return 0;
        case BLOCK_NO_MEDIA:
        case BLOCK_TIMEOUT:
            return SYSCALL_ERROR(DOS64_E_NOT_READY);
        case BLOCK_WRITE_PROTECTED:
            return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);
        case BLOCK_OUT_OF_RANGE:
            return SYSCALL_ERROR(DOS64_E_SEEK);
        case BLOCK_UNSUPPORTED:
            return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
        default:
            return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
    }
}

static int64_t disk_info(block_device *device, int index, void *argument)
{
    dos64_disk_info info;
    block_device   *disk = device;

    while(disk->parent) disk = disk->parent;

    block_check_media(disk);
    base_memset(&info, 0, sizeof(info));
    base_strlcpy(info.name, device->name, sizeof(info.name));
    info.kind             = disk->kind == BLOCK_CDROM    ? DOS64_DRIVE_CDROM
                            : disk->kind == BLOCK_FLOPPY ? DOS64_DRIVE_FLOPPY
                            : disk->kind == BLOCK_RAM    ? DOS64_DRIVE_RAM
                                                         : DOS64_DRIVE_FIXED;
    info.removable        = disk->removable;
    info.read_only        = device->read_only;
    info.media_present    = disk->media_present;
    info.sector_size      = device->sector_size;
    info.sectors          = device->sectors;
    info.disk             = block_disk_number(disk);
    info.locked           = index >= 0 && vfs_locked_by(index, process_current()->id);
    info.partition_number = device->parent ? device->partition_number : 0;
    info.partition_type   = device->parent ? device->partition_type : 0;

    for(block_device *d = device; d->parent; d = d->parent) info.first_sector += d->first_sector;

    return user_write(argument, &info, sizeof(info));
}

/** Transfers of this many sectors or more go around the disk cache (D204). */
#define DIRECT_SECTORS 16

static int64_t sectors(block_device *device, int index, void *argument, bool write)
{
    dos64_sector_request request;
    int64_t              status = user_read(&request, argument, sizeof(request));

    if(status < 0) return status;

    // A volume's sectors are written only by the program that locked it.
    if(write && index >= 0 && !vfs_locked_by(index, process_current()->id)) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    uint64_t bytes = (uint64_t)request.count * device->sector_size;

    if(!request.count || bytes > 1024 * 1024) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!user_access(request.buffer, bytes, !write)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // Through the disk cache, which keeps what the volumes see the same as what is read and written here, and which
    // sends long transfers to the disk in one command. The program's buffer goes to the driver as a file's does.
    if(!write) return block_error(bcache_read(device, request.sector, request.count, request.buffer));

    block_status result = bcache_write(device, request.sector, request.count, request.buffer);

    // A short write waits in the cache: it goes to the disk before the program hears of it.
    if(result == BLOCK_OK && request.count < DIRECT_SECTORS) result = bcache_flush(device);

    // The caller hears of a write that failed: the sectors are not kept to be written later, where they would fail
    // again each time the cache needs their buffers for another disk.
    if(result != BLOCK_OK) bcache_invalidate(device);

    return block_error(result);
}

static dos64_floppy_geometry user_geometry(const block_geometry *g)
{ return (dos64_floppy_geometry){g->cylinders, g->heads, g->sectors, g->sector_size, 0}; }

/** DOS64_IOCTL_FLOPPY_INFO */
static int64_t floppy_info(block_device *device, void *argument)
{
    block_floppy_info info;
    dos64_floppy_info user;
    block_status      status;

    // The media first, so that its format is current.
    block_check_media(device);

    if((status = block_get_floppy_info(device, &info)) != BLOCK_OK) return block_error(status);

    base_memset(&user, 0, sizeof(user));
    user.drive_kib  = info.drive_kib;
    user.drive_type = info.drive_type;
    user.count      = info.count;
    user.media      = user_geometry(&info.media);

    for(uint32_t i = 0; i < info.count && i < 16; i++) user.formats[i] = user_geometry(&info.formats[i]);

    return user_write(argument, &user, sizeof(user));
}

/** DOS64_IOCTL_FORMAT_TRACK */
static int64_t format_track(block_device *device, int index, void *argument)
{
    dos64_format_track user;
    int64_t            status = user_read(&user, argument, sizeof(user));

    if(status < 0) return status;

    // As with sector writes, a volume is formatted only by the program that locked it.
    if(index >= 0 && !vfs_locked_by(index, process_current()->id)) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    block_format_request request = {
        .geometry = {user.geometry.cylinders, user.geometry.heads, user.geometry.sectors, user.geometry.sector_size},
        .cylinder = user.cylinder,
        .head     = user.head,
        .verify   = user.flags & DOS64_FORMAT_VERIFY
    };

    // The cache must not keep sectors of the format the disk had.
    bcache_flush(device);
    bcache_invalidate(device);

    return block_error(block_format_track(device, &request));
}

/** DOS64_IOCTL_FLOPPY_READ_RAW and WRITE_RAW (D227) */
static int64_t raw_sector(block_device *device, int index, void *argument, bool write)
{
    dos64_raw_sector user;
    int64_t          status = user_read(&user, argument, sizeof(user));

    if(status < 0) return status;

    if(write && index >= 0 && !vfs_locked_by(index, process_current()->id)) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(user.size_code > 7) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    uint32_t bytes = 128u << user.size_code;

    if(!user_access(user.buffer, bytes, !write)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    void *buffer = kmalloc(bytes);

    if(!buffer) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(write)
    {
        base_memcpy(buffer, user.buffer, bytes);

        // The cache must not keep sectors of what the disk held.
        bcache_flush(device);
        bcache_invalidate(device);
    }

    block_raw_sector request = {user.cylinder, user.head, user.id, user.size_code, user.rate, buffer};
    block_status     result  = block_raw_sector_io(device, &request, write);

    if(result == BLOCK_OK && !write) base_memcpy(user.buffer, buffer, bytes);

    kfree(buffer);
    return block_error(result);
}

/** DOS64_IOCTL_FLOPPY_FORMAT_RAW */
static int64_t raw_format(block_device *device, int index, void *argument)
{
    dos64_raw_format user;
    uint8_t          ids[DOS64_RAW_FORMAT_SECTORS * 4];
    int64_t          status = user_read(&user, argument, sizeof(user));

    if(status < 0) return status;

    if(index >= 0 && !vfs_locked_by(index, process_current()->id)) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(!user.sectors || user.sectors > DOS64_RAW_FORMAT_SECTORS) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((status = user_read(ids, user.ids, user.sectors * 4u)) < 0) return status;

    bcache_flush(device);
    bcache_invalidate(device);

    block_raw_format request = {user.cylinder, user.head, user.size_code, user.sectors,
                                user.gap,      user.fill, user.rate,      ids};

    return block_error(block_raw_format_track(device, &request));
}

/** Removes the disk @p device is on safely: DOS64_IOCTL_REMOVE_DISK. */
static int64_t remove_disk(block_device *device)
{
    block_device *disk = device;

    while(disk->parent) disk = disk->parent;

    // The system's own files are on the disk it started from.
    int boot = drives_boot();

    if(boot >= 0 && drives_get(boot) && drives_get(boot)->kind != DRIVE_SUBST &&
       (drives_get(boot)->device == disk || drives_get(boot)->device->parent == disk))
        return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    fs_status status = vfs_remove_disk(disk);

    if(status != FS_OK) return syscall_fs_error(status);

    // The device writes out its own cache, then stops and lets its media go. Devices without SCSI commands, or that
    // refuse them, are only flushed: unplugging them is as safe once their letters are gone.
    block_flush(disk);

    block_scsi_request stop = {
        .cdb = {0x1B, 0, 0, 0, 0x02},
          .cdb_length = 6, .direction = BLOCK_SCSI_NONE
    };

    block_scsi(disk, &stop);

    disk->ejected = true;
    drives_detach(disk);
    klog("drives", "%s: safe to remove", disk->name);
    return 0;
}

/** What the disk @p device is on says of itself, or for a SCSI device its INQUIRY data (D203), into @p out. */
static block_status identity_of(block_device *device, dos64_disk_identity *out)
{
    // A partition's volume is on the disk's device.
    block_device *disk = device;

    while(disk->parent) disk = disk->parent;

    base_memset(out, 0, sizeof(*out));

    block_status status = BLOCK_UNSUPPORTED;

    if(disk->operations->identify)
        status = disk->operations->identify(disk, out);
    else if(disk->operations->scsi)
    {
        block_scsi_request inquiry = {
            .cdb        = {0x12, 0, 0, 0, 96},
            .cdb_length = 6,
            .direction  = BLOCK_SCSI_IN,
            .length     = 96,
            .buffer     = out->identify
        };

        status = block_scsi(disk, &inquiry);

        if(status == BLOCK_OK)
        {
            out->kind   = DOS64_IDENTITY_SCSI;
            out->length = inquiry.transferred ? inquiry.transferred : 96;
        }
    }

    return status;
}

/** DOS64_IOCTL_IDENTIFY: what the device says of itself (D203). */
static int64_t identify(block_device *device, void *argument)
{
    dos64_disk_identity *out = kmalloc(sizeof(*out));

    if(!out) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    block_status status = identity_of(device, out);
    int64_t      result = status == BLOCK_OK            ? user_write(argument, out, sizeof(*out))
                          : status == BLOCK_UNSUPPORTED ? SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED)
                                                        : block_error(status);

    kfree(out);
    return result;
}

/**
 * Appends @p length bytes of a device's string to @p model, which holds @p used, as printable characters, with runs of
 * spaces and the padding at either end left out. @p swapped: ATA's words, their first character in the high byte.
 */
static size_t model_append(char *model, size_t used, const uint8_t *text, size_t length, bool swapped)
{
    for(size_t i = 0; i < length && used + 1 < DOS64_DISK_MODEL_SIZE; i++)
    {
        char c = (char)text[swapped ? i ^ 1 : i];

        if(c < ' ' || c > '~') c = ' ';

        if(c != ' ' || (used && model[used - 1] != ' ')) model[used++] = c;
    }

    while(used && model[used - 1] == ' ') used--;

    model[used] = '\0';
    return used;
}

/** DOS64_IOCTL_DISK_MODEL: the device's model, from what it says of itself. */
static int64_t disk_model(block_device *device, void *argument)
{
    dos64_disk_identity *identity = kmalloc(sizeof(*identity));

    if(!identity) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    char         model[DOS64_DISK_MODEL_SIZE];
    size_t       used   = 0;
    block_status status = identity_of(device, identity);

    base_memset(model, 0, sizeof(model));

    if(status == BLOCK_OK)
    {
        const uint8_t *data = identity->identify;

        // ATA's model number is words 27 to 46, NVMe's bytes 24 to 63; SCSI gives a vendor and a product.
        if(identity->kind == DOS64_IDENTITY_ATA || identity->kind == DOS64_IDENTITY_ATAPI)
            used = model_append(model, 0, data + 54, 40, true);
        else if(identity->kind == DOS64_IDENTITY_NVME)
            used = model_append(model, 0, data + 24, 40, false);
        else if(identity->kind == DOS64_IDENTITY_SCSI)
        {
            used = model_append(model, 0, data + 8, 8, false);

            if(used) model[used++] = ' ';

            used = model_append(model, used, data + 16, 16, false);
        }
    }

    kfree(identity);

    if(status != BLOCK_OK)
        return status == BLOCK_UNSUPPORTED ? SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED) : block_error(status);

    return used ? user_write(argument, model, sizeof(model)) : SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
}

/** DOS64_IOCTL_SMART: the device's health, read now (D203). */
static int64_t smart(block_device *device, void *argument)
{
    block_device *disk = device;

    while(disk->parent) disk = disk->parent;

    if(!disk->operations->smart) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    dos64_disk_smart *out = kmalloc(sizeof(*out));

    if(!out) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    base_memset(out, 0, sizeof(*out));

    block_status status = disk->operations->smart(disk, out);
    int64_t      result = status == BLOCK_OK            ? user_write(argument, out, sizeof(*out))
                          : status == BLOCK_UNSUPPORTED ? SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED)
                                                        : block_error(status);

    kfree(out);
    return result;
}

/** The functions that take a drive, not a handle; -1 when @p function is not one. */
static int64_t drive_ioctl(uint64_t function, uint64_t drive, void *argument, bool *handled)
{
    *handled = true;

    if(function == DOS64_IOCTL_SCSI)
        return scsi_passthrough(drive >= DOS64_DISK_FIRST ? -1
                                : drive                   ? (int)drive - 1
                                                          : vfs_current_drive(),
                                argument);

    if((function < DOS64_IOCTL_DISK_INFO || function > DOS64_IOCTL_DISK_MODEL) &&
       (function < DOS64_IOCTL_FLOPPY_INFO || function > DOS64_IOCTL_FLOPPY_FORMAT_RAW))
    {
        *handled = false;
        return 0;
    }

    int           index;
    block_device *device = drive_device(drive, &index);

    // Removing a disk that is already unplugged gives its letter up: it answers "Not ready" no longer (D249).
    if(!device && function == DOS64_IOCTL_REMOVE_DISK && drive < DOS64_DISK_FIRST &&
       drives_forget(drive ? (int)drive - 1 : vfs_current_drive()))
        return 0;

    if(!device) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    switch(function)
    {
        case DOS64_IOCTL_DISK_INFO:
            return disk_info(device, index, argument);
        case DOS64_IOCTL_READ_SECTORS:
            return sectors(device, index, argument, false);
        case DOS64_IOCTL_WRITE_SECTORS:
            return sectors(device, index, argument, true);
        case DOS64_IOCTL_FLOPPY_INFO:
            return floppy_info(device, argument);
        case DOS64_IOCTL_FORMAT_TRACK:
            return format_track(device, index, argument);
        case DOS64_IOCTL_FLOPPY_READ_RAW:
            return raw_sector(device, index, argument, false);
        case DOS64_IOCTL_FLOPPY_WRITE_RAW:
            return raw_sector(device, index, argument, true);
        case DOS64_IOCTL_FLOPPY_FORMAT_RAW:
            return raw_format(device, index, argument);
        case DOS64_IOCTL_LOCK_VOLUME:
        case DOS64_IOCTL_UNLOCK_VOLUME:
            if(index < 0) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

            return syscall_fs_error(function == DOS64_IOCTL_LOCK_VOLUME ? vfs_lock(index, process_current()->id)
                                                                        : vfs_unlock(index, process_current()->id));
        case DOS64_IOCTL_REMOVE_DISK:
            return remove_disk(device);
        case DOS64_IOCTL_IDENTIFY:
            return identify(device, argument);
        case DOS64_IOCTL_SMART:
            return smart(device, argument);
        case DOS64_IOCTL_DISK_MODEL:
            return disk_model(device, argument);
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

/** DOS64_IOCTL_FILE_EXTENTS: the runs of the drive's sectors an open file's data is in. */
static int64_t file_extents(open_file *f, void *argument)
{
    dos64_file_extents request;
    int64_t            status = user_read(&request, argument, sizeof(request));

    if(status < 0) return status;

    if(f->device || !f->is_file) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(request.max > 4096) request.max = 4096;

    if(request.max && !user_access(request.extents, request.max * sizeof(dos64_extent), true))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // The FSD's FS_IOCTL: the first run in the parameters, the runs, each a dos64_extent, in the data.
    dos64_extent *found = request.max ? kmalloc(request.max * sizeof(dos64_extent)) : NULL;
    unsigned long bytes = 0;
    uint64_t      first = request.first;

    if(request.max && !found) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    fs_status result = ifs_file_ioctl(&f->ifs, IOCTL_CAT_DOS64, DOS64_IOCTL_FILE_EXTENTS, &first, sizeof(first), found,
                                      request.max * sizeof(dos64_extent), &bytes);
    size_t    count  = bytes / sizeof(dos64_extent);

    for(size_t i = 0; result == FS_OK && i < count; i++) request.extents[i] = found[i];

    kfree(found);

    if(result != FS_OK) return syscall_fs_error(result);

    request.count = (uint32_t)count;
    return user_write(argument, &request, sizeof(request));
}

/// The most bytes a control channel's read or write moves, as DOS's 16-bit count allowed.
#define CONTROL_MAX 0x10000

/**
 * DOS64_IOCTL_READ_CONTROL and DOS64_IOCTL_WRITE_CONTROL: the device's driver reads or writes the program's buffer, as
 * it does a read's, once the kernel has checked it.
 */
static int64_t control(open_file *f, unsigned function, void *argument)
{
    dos64_control_request request;

    if(!f->device || !f->device->ioctl) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    int64_t status = user_read(&request, argument, sizeof(request));

    if(status < 0) return status;

    if(request.length > CONTROL_MAX) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(request.length && !user_access(request.buffer, request.length, function == DOS64_IOCTL_READ_CONTROL))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    int64_t moved = f->device->ioctl(f->device, function, request.buffer, request.length);

    // A driver never claims more than it was given.
    return moved > (int64_t)request.length ? (int64_t)request.length : moved;
}

static int64_t sys_ioctl(syscall_frame *frame)
{
    // Drive IOCTLs take a drive where the others take a handle.
    bool    handled;
    int64_t result = drive_ioctl(SYSCALL_ARG1(frame), SYSCALL_ARG0(frame), (void *)SYSCALL_ARG2(frame), &handled);

    if(handled) return result;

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

            return f->ifs.fsi.sfi_positionl < f->ifs.fsi.sfi_sizel ? 1 : 0;

        case DOS64_IOCTL_OUTPUT:
            return 1;

        case DOS64_IOCTL_READ_CONTROL:
        case DOS64_IOCTL_WRITE_CONTROL:
            return control(f, (unsigned)SYSCALL_ARG1(frame), (void *)SYSCALL_ARG2(frame));

        case DOS64_IOCTL_FILE_EXTENTS:
            return file_extents(f, (void *)SYSCALL_ARG2(frame));

        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

void ioctl_syscalls_init(void) { syscall_register(DOS64_SYS_IOCTL, sys_ioctl); }
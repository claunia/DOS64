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
 * @file volume.c
 * @brief Finding files on other volumes than the loader's: through the firmware, or through Block I/O and lib/fs.
 *
 * When DOS64.SYS is not on the volume the loader came from, the loader looks for it elsewhere, first on the disk it
 * came from, then everywhere else: on the other volumes the firmware reads (FAT), as when it starts the loader from the
 * EFI System Partition of a disk whose DOS partition holds the system; then, with the lib/fs drivers, on the Block I/O
 * devices of volumes it cannot read, as a CD whose El Torito image holds just the EFI directory, or an exFAT disk that
 * starts from a small EFI System Partition.
 */

#include <base/string.h>

#include <fs/fs.h>

#include "loader.h"
#include "log.h"

#define BOUNCE_PAGES 16  ///< 64 KiB for reads into buffers the device cannot use directly.

// FAT volumes are read through the firmware's own file system protocol (volume_read_firmware_file()).
static const fs_driver *const drivers[] = {&fs_iso9660_driver, &fs_exfat_driver, NULL};

static void *pool_allocate(size_t size)
{
    void *p;

    return EFI_ERROR(BS->AllocatePool(EfiLoaderData, size ? size : 1, &p)) ? NULL : p;
}

static void pool_free(void *p)
{
    if(p) BS->FreePool(p);
}

typedef struct
{
    EFI_BLOCK_IO_PROTOCOL *io;
    uint8_t               *bounce;  ///< Aligned to a page.
} block_device;

static bool aligned(const block_device *b, const void *buffer)
{
    uint32_t align = b->io->Media->IoAlign;

    return align <= 1 || (uintptr_t)buffer % align == 0;
}

static bool block_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    block_device *b    = context;
    uint32_t      size = b->io->Media->BlockSize;
    uint8_t      *out  = buffer;

    if(aligned(b, buffer))
        return !EFI_ERROR(b->io->ReadBlocks(b->io, b->io->Media->MediaId, sector, (UINTN)count * size, buffer));

    // Through the bounce buffer, a chunk at a time.
    uint32_t chunk = BOUNCE_PAGES * 4096 / size;

    while(count)
    {
        uint32_t part = count < chunk ? count : chunk;

        if(EFI_ERROR(b->io->ReadBlocks(b->io, b->io->Media->MediaId, sector, (UINTN)part * size, b->bounce)))
            return false;

        base_memcpy(out, b->bounce, (size_t)part * size);
        out += (size_t)part * size;
        sector += part;
        count -= part;
    }

    return true;
}

static EFI_DEVICE_PATH_PROTOCOL *device_path(EFI_HANDLE handle)
{
    static const EFI_GUID     guid = EFI_DEVICE_PATH_PROTOCOL_GUID;
    EFI_DEVICE_PATH_PROTOCOL *path;

    return EFI_ERROR(BS->HandleProtocol(handle, &guid, (void **)&path)) ? NULL : path;
}

static uint16_t node_length(const EFI_DEVICE_PATH_PROTOCOL *node)
{ return (uint16_t)(node->Length[0] | node->Length[1] << 8); }

/** Bytes of a device path before its first media node: the path of the whole disk a partition is on. */
static size_t disk_prefix(const EFI_DEVICE_PATH_PROTOCOL *path)
{
    const uint8_t *p  = (const uint8_t *)path;
    size_t         at = 0;

    while(p[at] != EFI_DEVICE_PATH_END_TYPE && p[at] != EFI_DEVICE_PATH_MEDIA_TYPE)
    {
        uint16_t length = node_length((const EFI_DEVICE_PATH_PROTOCOL *)(p + at));

        if(length < 4 || at + length > 1024) break;

        at += length;
    }

    return at;
}

/** True when a device path has a media node: a partition or the El Torito image of a disc, not a whole device. */
static bool has_media_node(const EFI_DEVICE_PATH_PROTOCOL *path)
{ return ((const uint8_t *)path)[disk_prefix(path)] == EFI_DEVICE_PATH_MEDIA_TYPE; }

/** True when @p path is on the disk whose path starts with the @p length bytes of @p disk. */
static bool on_disk(const EFI_DEVICE_PATH_PROTOCOL *path, const EFI_DEVICE_PATH_PROTOCOL *disk, size_t length)
{ return path && disk && length && disk_prefix(path) >= length && !base_memcmp(path, disk, length); }

/** Reads a whole file of a mounted volume into a buffer from AllocatePool. */
static EFI_STATUS read_from(fs_volume *volume, const char *path, void **data, UINTN *size)
{
    fs_entry entry;
    fs_file *file;
    size_t   done;

    if(fs_walk(volume, path, &entry) != FS_OK || (entry.attributes & FS_ATTR_DIRECTORY)) return EFI_NOT_FOUND;

    if(entry.size > SIZE_MAX / 2) return EFI_OUT_OF_RESOURCES;

    void *buffer = pool_allocate((size_t)entry.size);

    if(!buffer) return EFI_OUT_OF_RESOURCES;

    fs_status status = volume->driver->file_open(volume, &entry, &file);

    if(status == FS_OK)
    {
        status = volume->driver->file_read(file, 0, buffer, (size_t)entry.size, &done);
        volume->driver->file_close(file);

        if(status == FS_OK && done != entry.size) status = FS_CORRUPT;
    }

    if(status != FS_OK)
    {
        pool_free(buffer);
        log_info("cannot read %s: %s", path, fs_status_text(status));
        return EFI_VOLUME_CORRUPTED;
    }

    *data = buffer;
    *size = (UINTN)entry.size;

    return EFI_SUCCESS;
}

/** The mini driver's file of a lib/fs driver's file system: its FS_NAME, as FAT.IFS, EXFAT.IFS and CDFS.IFS have. */
static const char *mini_name(const fs_driver *driver)
{
    if(driver == &fs_iso9660_driver) return "CDFS.MFS";

    return driver == &fs_exfat_driver ? "EXFAT.MFS" : "FAT.MFS";
}

/** Tries to read @p path, and the mini driver of its file system, from the volume on a Block I/O device. */
static EFI_STATUS try_device(EFI_HANDLE handle, block_device *b, const char *path, void **data, UINTN *size,
                             loader_mini *mini)
{
    static const EFI_GUID block_io_guid = EFI_BLOCK_IO_PROTOCOL_GUID;

    if(EFI_ERROR(BS->HandleProtocol(handle, &block_io_guid, (void **)&b->io)) || !b->io->Media->MediaPresent ||
       !b->io->Media->BlockSize)
        return EFI_NOT_FOUND;

    fs_device  device = {0};
    fs_volume *volume;

    device.sector_size = b->io->Media->BlockSize;
    device.sectors     = b->io->Media->LastBlock + 1;
    device.read_only   = true;
    device.read        = block_read;
    device.context     = b;
    device.allocate    = pool_allocate;
    device.free        = pool_free;
    device.codepage    = nls_codepage_find(437);

    if(fs_mount(&device, drivers, &volume) != FS_OK) return EFI_NOT_FOUND;

    EFI_STATUS status = read_from(volume, path, data, size);

    if(!EFI_ERROR(status)) log_info("found %s on the %s volume of another device", path, volume->driver->name);

    if(!EFI_ERROR(status) && mini)
    {
        char mini_path[24] = "\\";

        base_strlcpy(mini->name, mini_name(volume->driver), sizeof(mini->name));
        base_strlcat(mini_path, mini->name, sizeof(mini_path));

        // Without it, DOS64.SYS cannot read the volume it is on: the loader then stops, as without DOS64.SYS.
        if(EFI_ERROR(read_from(volume, mini_path, &mini->data, &mini->size))) mini->data = NULL;
    }

    fs_unmount(volume);

    return status;
}

EFI_STATUS volume_read_file(const char *path, void **data, UINTN *size, EFI_HANDLE *source, loader_mini *mini)
{
    static const EFI_GUID      loaded_image_guid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
    static const EFI_GUID      block_io_guid     = EFI_BLOCK_IO_PROTOCOL_GUID;
    EFI_LOADED_IMAGE_PROTOCOL *loaded_image;
    EFI_HANDLE                *handles;
    UINTN                      count;
    EFI_PHYSICAL_ADDRESS       bounce;

    if(EFI_ERROR(BS->HandleProtocol(IMAGE, &loaded_image_guid, (void **)&loaded_image))) return EFI_NOT_FOUND;

    EFI_STATUS status = BS->LocateHandleBuffer(ByProtocol, &block_io_guid, NULL, &count, &handles);

    if(EFI_ERROR(status)) return status;

    if(EFI_ERROR(BS->AllocatePages(AllocateAnyPages, EfiLoaderData, BOUNCE_PAGES, &bounce)))
    {
        BS->FreePool(handles);
        return EFI_OUT_OF_RESOURCES;
    }

    EFI_DEVICE_PATH_PROTOCOL *boot   = device_path(loaded_image->DeviceHandle);
    size_t                    prefix = boot ? disk_prefix(boot) : 0;
    block_device              b      = {NULL, (uint8_t *)(uintptr_t)bounce};

    status = EFI_NOT_FOUND;

    // The disk the loader came from first, then the others.
    for(int pass = 0; pass < 2 && status == EFI_NOT_FOUND; pass++)
        for(UINTN i = 0; i < count && status == EFI_NOT_FOUND; i++)
        {
            EFI_DEVICE_PATH_PROTOCOL *where = device_path(handles[i]);

            if(handles[i] == loaded_image->DeviceHandle || on_disk(where, boot, prefix) != (pass == 0)) continue;

            status = try_device(handles[i], &b, path, data, size, mini);

            if(status == EFI_NOT_FOUND) continue;

            // A whole disc found on the loader's own disk keeps the loader's path, whose CD-ROM node tells the kernel
            // the boot drive; a partition has its own.
            *source = pass == 0 && where && !has_media_node(where) ? loaded_image->DeviceHandle : handles[i];
        }

    BS->FreePages(bounce, BOUNCE_PAGES);
    BS->FreePool(handles);

    return status;
}

EFI_STATUS volume_read_firmware_file(const CHAR16 *path, void **data, UINTN *size, EFI_HANDLE *source)
{
    static const EFI_GUID      loaded_image_guid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
    static const EFI_GUID      file_system_guid  = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    EFI_LOADED_IMAGE_PROTOCOL *loaded_image;
    EFI_HANDLE                *handles;
    UINTN                      count;

    if(EFI_ERROR(BS->HandleProtocol(IMAGE, &loaded_image_guid, (void **)&loaded_image))) return EFI_NOT_FOUND;

    EFI_STATUS status = BS->LocateHandleBuffer(ByProtocol, &file_system_guid, NULL, &count, &handles);

    if(EFI_ERROR(status)) return status;

    EFI_DEVICE_PATH_PROTOCOL *boot   = device_path(loaded_image->DeviceHandle);
    size_t                    prefix = boot ? disk_prefix(boot) : 0;

    status = EFI_NOT_FOUND;

    // The disk the loader came from first, then the others.
    for(int pass = 0; pass < 2 && status == EFI_NOT_FOUND; pass++)
        for(UINTN i = 0; i < count && status == EFI_NOT_FOUND; i++)
        {
            EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *file_system;
            EFI_FILE_PROTOCOL               *root;

            if(handles[i] == loaded_image->DeviceHandle ||
               on_disk(device_path(handles[i]), boot, prefix) != (pass == 0))
                continue;

            log_info("looking for DOS64.SYS on volume %u%s", (unsigned)i, pass ? "" : ", on the loader's disk");

            if(EFI_ERROR(BS->HandleProtocol(handles[i], &file_system_guid, (void **)&file_system)) ||
               EFI_ERROR(file_system->OpenVolume(file_system, &root)))
                continue;

            status = file_read(root, path, data, size);
            root->Close(root);

            if(status == EFI_NOT_FOUND) continue;

            if(EFI_ERROR(status))
            {
                log_info("volume %u: %s", (unsigned)i, efi_status_text(status));
                status = EFI_NOT_FOUND;
                continue;
            }

            *source = handles[i];
            log_info("found DOS64.SYS on volume %u", (unsigned)i);
        }

    BS->FreePool(handles);

    return status;
}

EFI_STATUS volume_read_firmware_mini(EFI_HANDLE handle, loader_mini *mini)
{
    static const EFI_GUID            block_io_guid    = EFI_BLOCK_IO_PROTOCOL_GUID;
    static const EFI_GUID            file_system_guid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    EFI_BLOCK_IO_PROTOCOL           *io;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *file_system;
    EFI_FILE_PROTOCOL               *root;
    bool                             exfat = false;

    // The volume's first sector tells exFAT, which some firmware reads; any other volume the firmware reads is FAT.
    if(!EFI_ERROR(BS->HandleProtocol(handle, &block_io_guid, (void **)&io)) && io->Media->MediaPresent &&
       io->Media->BlockSize >= 512)
    {
        uint8_t *sector = pool_allocate(io->Media->BlockSize);

        if(sector && !EFI_ERROR(io->ReadBlocks(io, io->Media->MediaId, 0, io->Media->BlockSize, sector)))
            exfat = !base_memcmp(sector + 3, "EXFAT   ", 8);

        pool_free(sector);
    }

    base_strlcpy(mini->name, exfat ? "EXFAT.MFS" : "FAT.MFS", sizeof(mini->name));

    CHAR16 path[24] = u"\\";
    size_t at       = 1;

    for(const char *c = mini->name; *c && at + 1 < sizeof(path) / sizeof(path[0]); c++) path[at++] = (CHAR16)*c;

    path[at] = 0;

    EFI_STATUS status = BS->HandleProtocol(handle, &file_system_guid, (void **)&file_system);

    if(!EFI_ERROR(status)) status = file_system->OpenVolume(file_system, &root);

    if(EFI_ERROR(status)) return status;

    status = file_read(root, path, &mini->data, &mini->size);
    root->Close(root);
    return status;
}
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
 * @file security.c
 * @brief DR-DOS's system security (D241, D242): secured partitions, their keys, and the security directory.
 */

#include <base/format.h>
#include <base/string.h>
#include <part/part.h>
#include <part/security.h>

#include "block/bcache.h"
#include "core/log.h"
#include "fs/drives.h"
#include "fs/security.h"
#include "fs/vfs.h"
#include "mm/kheap.h"

#define USERS_MAX  64
#define USERS_SIZE (5 + 6 * USERS_MAX)

static block_device *boot_disk;  ///< The disk DOS64 started from, or NULL.
static char          directory[FS_PATH_MAX];

static block_device *disk_of(block_device *device) { return device && device->parent ? device->parent : device; }

void security_init(block_device *boot)
{
    boot_disk = disk_of(boot);

    if(boot_disk) boot_disk->security_open = true;
}

/** Whether a partition is secured: DR-DOS's MBR types, or DOS64's GPT type. */
static bool secured(const block_device *p)
{
    return p->partition_type == PART_TYPE_GPT ? !base_memcmp(p->partition_guid, part_guid_secured_data, 16)
                                              : part_type_secured(p->partition_type);
}

bool security_closed(const block_device *partition)
{ return partition && partition->parent && secured(partition) && !partition->parent->security_open; }

/** Whether a disk has secured partitions. */
static bool has_secured(const block_device *disk)
{
    for(uint32_t i = 0; i < block_count(); i++)
    {
        const block_device *p = block_get(i);

        if(p->parent == disk && secured(p)) return true;
    }

    return false;
}

bool security_on(void) { return boot_disk && boot_disk->security_master && has_secured(boot_disk); }

int security_closed_count(void)
{
    int closed = 0;

    for(uint32_t i = 0; i < block_count(); i++)
        if(security_closed(block_get(i))) closed++;

    return closed;
}

const char *security_directory(void)
{
    // C:\DOS64, on the drive DOS64 started from, until LOGIN says another.
    if(!directory[0])
        base_snprintf(directory, sizeof(directory), "%c:\\DOS64", drives_boot() >= 0 ? 'A' + drives_boot() : 'C');

    return directory;
}

bool security_set_directory(const char *path)
{
    char       canonical[FS_PATH_MAX];
    int        drive;
    fs_volume *volume;
    fs_entry   entry;

    if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK) return false;
    if(vfs_lookup(canonical, &volume, &entry) != FS_OK || !(entry.attributes & FS_ATTR_DIRECTORY)) return false;

    base_strlcpy(directory, canonical, sizeof(directory));
    return true;
}

/** USER.SYS's path, in the security directory. */
static void users_path(char *out, size_t size)
{
    const char *d = security_directory();
    size_t      n = base_strlen(d);

    base_snprintf(out, size, "%s%s%s", d, n && d[n - 1] == '\\' ? "" : "\\", PART_SECURITY_USERS);
}

int security_check(const char *key)
{
    if(!part_security_valid_key(key)) return SECURITY_NONE;

    uint32_t hash   = part_security_hash(key, 0);
    int      result = SECURITY_NONE;

    if(boot_disk && boot_disk->security_master == hash) result = SECURITY_MASTER;

    // Other disks open with their own Master Key.
    for(uint32_t i = 0; i < block_count(); i++)
    {
        block_device *disk = block_get(i);

        if(disk->parent || !disk->security_master || disk->security_master != hash) continue;

        if(!disk->security_open) klog("security", "%s: opened with its Master Key", disk->name);

        disk->security_open = true;
        result              = SECURITY_MASTER;
    }

    if(result != SECURITY_NONE || !security_on()) return result;

    // The User Keys, in USER.SYS.
    char    path[FS_PATH_MAX];
    uint8_t data[USERS_SIZE];
    size_t  length = 0;

    users_path(path, sizeof(path));

    if(vfs_read_file(path, data, sizeof(data), &length) != FS_OK) return SECURITY_NONE;

    part_security_user users[USERS_MAX];
    size_t             count = part_security_read_users(data, length, users, USERS_MAX);

    for(size_t i = 0; i < count && i < USERS_MAX; i++)
        if(users[i].hash && users[i].hash == part_security_hash(key, users[i].user)) return SECURITY_USER;

    return SECURITY_NONE;
}

static bool disk_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return bcache_read(context, sector, count, buffer) == BLOCK_OK; }

static bool disk_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{ return bcache_write(context, sector, count, buffer) == BLOCK_OK; }

/** Secures, or unsecures, the FAT partitions of a table. */
static void retype(part_mbr_slot *slots, uint32_t count, bool on)
{
    for(uint32_t i = 0; i < count; i++)
    {
        if(!slots[i].sectors) continue;

        uint8_t plain = part_type_unsecured(slots[i].type);
        uint8_t typed = on && part_type_secure(plain) ? part_type_secure(plain) : plain;

        slots[i].type = typed;
    }
}

/** Writes USER.SYS with the User Key, or removes it. */
static fs_status write_users(const char *user)
{
    char       path[FS_PATH_MAX], name[FS_NAME_MAX];
    int        drive;
    fs_volume *volume;
    fs_entry   dir, entry;

    users_path(path, sizeof(path));

    fs_status status = vfs_parent(path, &drive, &volume, &dir, name, sizeof(name));

    if(status != FS_OK) return status;

    bool exists = fs_lookup(volume, &dir, name, &entry) == FS_OK;

    if(!user) return exists && volume->driver->remove ? volume->driver->remove(volume, &entry) : FS_OK;

    uint8_t            data[USERS_SIZE];
    part_security_user users[1] = {
        {0, part_security_hash(user, 0)}
    };
    size_t length = part_security_write_users(users, 1, data, sizeof(data));

    if(!volume->driver->create || !volume->driver->file_write) return FS_READ_ONLY;

    if(!exists && (status = volume->driver->create(volume, &dir, name, 0, &entry)) != FS_OK) return status;

    fs_file *file;
    size_t   done = 0;

    if((status = volume->driver->file_open(volume, &entry, &file)) != FS_OK) return status;

    status = volume->driver->file_truncate(file, 0);

    if(status == FS_OK) status = volume->driver->file_write(file, 0, data, length, &done);

    volume->driver->file_close(file);
    return status == FS_OK && done != length ? FS_NO_SPACE : status;
}

/** Secures, or unsecures, the basic data partitions of a GPT: their type GUID. */
static void retype_gpt(part_entry *entries, uint32_t count, bool on)
{
    for(uint32_t i = 0; i < count; i++)
    {
        uint8_t *guid = entries[i].type_guid;

        if(on && !base_memcmp(guid, part_guid_basic_data, 16))
            base_memcpy(guid, part_guid_secured_data, 16);
        else if(!on && !base_memcmp(guid, part_guid_secured_data, 16))
            base_memcpy(guid, part_guid_basic_data, 16);
    }
}

/** Rewrites a GPT disk's table with its basic data partitions secured or not, and its Master Key. */
static fs_status set_gpt(block_device *disk, bool on, uint32_t hash)
{
    part_table  table;
    part_entry *entries = kmalloc(sizeof(part_entry) * PART_GPT_ENTRIES);
    fs_status   status  = entries ? FS_OK : FS_NO_MEMORY;

    if(status == FS_OK &&
       part_scan(disk_read, disk, disk->sector_size, disk->sectors, &table, entries, PART_GPT_ENTRIES) != PART_OK)
        status = FS_IO_ERROR;

    if(status == FS_OK)
    {
        retype_gpt(entries, table.count, on);

        if(part_gpt_write(disk_write, disk, disk->sector_size, disk->sectors, table.disk_guid, entries, table.count,
                          hash) != PART_OK)
            status = FS_IO_ERROR;
    }

    kfree(entries);
    return status;
}

int security_set(const char *master, const char *new_master, const char *new_user)
{
    if(!boot_disk || (boot_disk->scheme != PART_SCHEME_MBR && boot_disk->scheme != PART_SCHEME_GPT))
        return FS_UNSUPPORTED;

    // A Master Key there is is needed to change anything.
    if(boot_disk->security_master && (!master || part_security_hash(master, 0) != boot_disk->security_master))
        return FS_BAD_PASSWORD;

    bool on = new_master != NULL;

    if(on && (!part_security_valid_key(new_master) || !new_user || !part_security_valid_key(new_user)))
        return FS_NAME_INVALID;

    part_mbr   *mbr    = kmalloc(sizeof(*mbr));
    uint8_t    *sector = kmalloc(boot_disk->sector_size);
    part_scheme scheme;
    fs_status   status = mbr && sector ? FS_OK : FS_NO_MEMORY;
    uint32_t    hash   = on ? part_security_hash(new_master, 0) : 0;

    if(status == FS_OK && boot_disk->scheme == PART_SCHEME_GPT)
        status = set_gpt(boot_disk, on, hash);
    else if(status == FS_OK)
    {
        if(part_mbr_read(disk_read, boot_disk, boot_disk->sector_size, boot_disk->sectors, mbr, &scheme) != PART_OK)
            status = FS_IO_ERROR;

        if(status == FS_OK)
        {
            retype(mbr->primary, 4, on);
            retype(mbr->logical, mbr->logical_count, on);

            if(part_mbr_write(disk_read, disk_write, boot_disk, boot_disk->sector_size, boot_disk->sectors, mbr) !=
               PART_OK)
                status = FS_IO_ERROR;
        }
    }

    // The Master Key's hash, with its check, where the signature would be, in the MBR or the protective one.
    if(status == FS_OK && bcache_read(boot_disk, 0, 1, sector) != BLOCK_OK) status = FS_IO_ERROR;

    if(status == FS_OK)
    {
        part_security_set_master(sector, hash);

        if(bcache_write(boot_disk, 0, 1, sector) != BLOCK_OK) status = FS_IO_ERROR;
    }

    if(status == FS_OK)
    {
        boot_disk->security_master = hash;

        // The partitions DOS64 knows take their new types.
        for(uint32_t i = 0; i < block_count(); i++)
        {
            block_device *p = block_get(i);

            if(p->parent != boot_disk) continue;

            if(p->partition_type == PART_TYPE_GPT)
            {
                if(on && !base_memcmp(p->partition_guid, part_guid_basic_data, 16))
                    base_memcpy(p->partition_guid, part_guid_secured_data, 16);
                else if(!on && !base_memcmp(p->partition_guid, part_guid_secured_data, 16))
                    base_memcpy(p->partition_guid, part_guid_basic_data, 16);

                continue;
            }

            uint8_t plain     = part_type_unsecured(p->partition_type);
            p->partition_type = on && part_type_secure(plain) ? part_type_secure(plain) : plain;
        }

        status = write_users(on ? new_user : NULL);
        bcache_flush(boot_disk);
        klog("security", "%s", on ? "system security is on" : "system security is off");
    }

    kfree(mbr);
    kfree(sector);
    return status;
}
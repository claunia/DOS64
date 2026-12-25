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
 * @file ifsboot.c
 * @brief Booting from an installable file system: the mini driver, then the hand-over to the full driver (D392).
 *
 * The loader reads the boot volume's mini driver, <FS_NAME>.MFS, beside DOS64.SYS, and gives its bytes in BootInfo.
 * Once the drives are known, the kernel lays it out, calls MFS_INIT with the boot volume's first sector, makes it the
 * only FSD and mounts the boot drive with it. Through it the kernel reads only the full driver: the file CONFIG.SYS's
 * first IFS= line naming <FS_NAME>.IFS gives, with that line's parameters, or \DOS64\<FS_NAME>.IFS of the boot drive.
 * It loads the full driver, whose FS_INIT gets what MFS_INIT left, lets the mini driver's volume go, calls MFS_TERM,
 * frees the mini driver, and the boot drive is mounted again by the full driver, before CONFIG.SYS is carried out. No
 * file is open then, so the full driver takes nothing of the mini driver's.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>

#include "block/bcache.h"
#include "core/config.h"
#include "core/drivers.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/panic.h"
#include "fs/drives.h"
#include "fs/ifsboot.h"
#include "fs/vfs.h"
#include "mm/kheap.h"

#define CONFIG_BYTES (64 * 1024)  ///< The most of CONFIG.SYS looked through for the full driver's IFS= line.

static uint8_t *mini_file;  ///< The mini driver's bytes, copied from the loader's memory.
static size_t   mini_size;

void ifs_boot_take(const dos64_boot_info *info)
{
    if(!info->mini_fsd_physical || !info->mini_fsd_size) return;

    if(!(mini_file = kmalloc((size_t)info->mini_fsd_size)))
        panic("no memory for the boot volume's mini file system driver");

    base_memcpy(mini_file, phys_to_virt(info->mini_fsd_physical), (size_t)info->mini_fsd_size);
    mini_size = (size_t)info->mini_fsd_size;
}

/** Reads a whole file of the boot drive through its FSD: NULL when it cannot, or is larger than @p limit. */
static uint8_t *read_whole(const char *path, size_t limit, size_t *size)
{
    ifs_target *t    = kmalloc(sizeof(*t));
    uint8_t    *data = NULL;
    ifs_file    file;
    fs_entry    entry;

    if(!t || vfs_target(path, t) != FS_OK ||
       ifs_open(t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, NULL) != FS_OK)
    {
        kfree(t);
        return NULL;
    }

    if(ifs_file_info(&file, &entry) == FS_OK && entry.size <= limit && (data = kmalloc((size_t)entry.size + 1)) &&
       (ifs_read(&file, data, (size_t)entry.size, size) != FS_OK || *size != entry.size))
    {
        kfree(data);
        data = NULL;
    }

    ifs_close(&file, FS_CL_FORSYS);
    vfs_release(file.hvpb);
    kfree(t);
    return data;
}

/** Copies @p length bytes of @p text as a string into @p out, of @p size bytes; false when they do not fit. */
static bool copy_text(char *out, size_t size, const char *text, size_t length)
{
    if(length >= size) return false;

    base_memcpy(out, text, length);
    out[length] = '\0';
    return true;
}

/**
 * The full driver of the FSD @p name: the file and parameters of CONFIG.SYS's first IFS= line naming <name>.IFS, on the
 * boot drive @p boot; else \DOS64\<name>.IFS, without parameters.
 */
static void full_driver(int boot, const char *name, char *path, size_t path_size, char *parms, size_t parms_size)
{
    char   config[] = "?:\\CONFIG.SYS";
    char   wanted[16];
    size_t length = 0;

    config[0] = (char)('A' + boot);
    base_snprintf(wanted, sizeof(wanted), "%s.IFS", name);
    base_snprintf(path, path_size, "%c:\\DOS64\\%s", 'A' + boot, wanted);
    parms[0] = '\0';

    char *text = (char *)read_whole(config, CONFIG_BYTES, &length);

    for(size_t at = 0, number = 1; text && at < length; number++)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        size_t line_length = end > at && text[end - 1] == '\r' ? end - at - 1 : end - at;

        config_line line;

        config_parse_line(text + at, line_length, (unsigned)number, &line);
        at = end + 1;

        if(line.directive != CONFIG_IFS) continue;

        // The file, then its parameters.
        size_t file_length = 0, from;

        while(file_length < line.value_length && line.value[file_length] != ' ' && line.value[file_length] != '\t')
            file_length++;

        for(from = file_length; from < line.value_length && (line.value[from] == ' ' || line.value[from] == '\t');)
            from++;

        char file[260], canonical[260];
        int  drive;

        if(!copy_text(file, sizeof(file), line.value, file_length)) continue;

        const char *last = base_strrchr(file, '\\');

        if(!last) last = base_strrchr(file, ':');

        if(base_strcasecmp(last ? last + 1 : file, wanted)) continue;

        // The first line naming the driver is its line; only a file of the boot drive can be read now.
        if(vfs_resolve(file, &drive, canonical, sizeof(canonical)) != FS_OK || drive != boot)
        {
            klog("ifs", "CONFIG.SYS line %u: %s is not on the boot drive; %s is loaded instead", line.number, file,
                 path);
            break;
        }

        base_strlcpy(path, canonical, path_size);
        copy_text(parms, parms_size, line.value + from, line.value_length - from);
        klog("ifs", "CONFIG.SYS line %u names the boot drive's file system driver", line.number);
        break;
    }

    kfree(text);
}

void ifs_boot(void)
{
    int boot = drives_boot();

    if(!mini_file)
    {
        klog("ifs", "the loader gave no mini file system driver");
        return;
    }

    // Without its drive, the boot volume cannot be mounted: no FSD is loaded, and CONFIG.SYS is not read.
    if(boot < 0)
    {
        kfree(mini_file);
        mini_file = NULL;
        return;
    }

    static driver_mini mini;
    char               letter = (char)('A' + boot);

    if(!driver_load_mini(mini_file, mini_size, &mini))
        panic("The boot drive's mini file system driver cannot be loaded: DOS64 cannot read drive %c:", letter);

    kfree(mini_file);
    mini_file = NULL;

    // MFS_INIT is given the boot volume's first sector, in place of OS/2's BPB.
    const drive *d      = drives_get(boot);
    uint8_t     *sector = kmalloc(d->device->sector_size);
    void        *left   = NULL;

    if(!sector || bcache_read(d->device, 0, 1, sector) != BLOCK_OK) panic("The boot drive %c: cannot be read", letter);

    int error = mini.init(NULL, (char *)sector, &left);

    kfree(sector);

    if(error) panic("%s.MFS did not start (%d): DOS64 cannot read drive %c:", mini.fsd.name, error, letter);

    char              mini_path[24], none[1] = "";
    dos64_driver_info info;

    base_snprintf(mini_path, sizeof(mini_path), "%c:\\%s.MFS", letter, mini.fsd.name);
    info = (dos64_driver_info){sizeof(info), DOS64_DRIVER_ABI, mini_path, none};

    unsigned short hvpb;

    if(!ifs_register(&mini.fsd, "") || mini.fsd.init(none, &info, NULL, 0) || vfs_volume(boot, &hvpb) != FS_OK)
        panic("%s.MFS cannot read drive %c:", mini.fsd.name, letter);

    klog("ifs", "%c: mounted by %s, the mini driver", letter, mini_path);

    // The full driver, read through the mini driver.
    char   path[260], parms[256];
    size_t size = 0;

    full_driver(boot, mini.fsd.name, path, sizeof(path), parms, sizeof(parms));

    uint8_t *file = read_whole(path, 64ull << 20, &size);

    if(!file) panic("%s cannot be read: DOS64 cannot read drive %c: without it", path, letter);

    int64_t  why  = 0;
    ifs_fsd *full = driver_load_boot_fsd(path, parms, file, size, left, &why);

    kfree(file);

    // The IFS= line's parameters, which the driver refused, are all that is said of them (D279).
    if(!full && why == -DOS64_E_INVALID_PARAMETER)
        panic("Unknown or incorrect parameter in command line: IFS=%s %s", path, parms);

    if(!full) panic("%s did not start: DOS64 cannot read drive %c: without it", path, letter);

    if(base_strcasecmp(full->name, mini.fsd.name))
        panic("%s is the file system driver %s, not %s, as the boot drive's mini driver is", path, full->name,
              mini.fsd.name);

    // The hand-over: the mini driver's volume goes, then the mini driver, and the full driver mounts the drive again.
    full->boot_line_pending = true;
    vfs_unmount(boot);
    mini.term();
    ifs_unregister(&mini.fsd);
    driver_unload_mini(&mini);

    if(vfs_volume(boot, &hvpb) != FS_OK) panic("%s cannot read drive %c:", path, letter);

    klog("ifs", "%c: handed over to %s%s%s", letter, path, parms[0] ? " " : "", parms);
}
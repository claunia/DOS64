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
 * @file ramdrive.c
 * @brief RAMDRIVE.SYS: a RAM disk, formatted FAT, with the next free drive letter, as MS-DOS's RAMDRIVE.SYS (D191).
 *
 *     DEVICE=RAMDRIVE.SYS [DiskSize [SectorSize [NumEntries]]] [/E | /A] [/Q]
 *
 * DiskSize is in KB, 64 by default; SectorSize 512 by default; NumEntries, the root directory's, 64 by default. Each
 * DEVICE= line makes one more disk. Its memory is the system's, taken a mebibyte at a time so that a large disk needs
 * no large run of free memory; MS-DOS's /E (extended memory) and /A (expanded memory) are accepted, as there is no
 * other.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include <base/string.h>
#include <fs/format.h>

#define CHUNK       (1024 * 1024)  ///< Bytes of each piece of the disk's memory.
#define MIN_KIB     16
#define MAX_KIB     (4u * 1024 * 1024)  ///< 4 GiB.
#define DEFAULT_KIB 64

typedef struct
{
    uint8_t **chunks;
    uint64_t  bytes;
    uint32_t  sector_size;
} ram_disk;

static void copy(ram_disk *disk, uint64_t offset, void *buffer, uint64_t length, bool write)
{
    uint8_t *out = buffer;

    while(length)
    {
        uint64_t in   = offset % CHUNK;
        uint64_t part = CHUNK - in < length ? CHUNK - in : length;
        uint8_t *at   = disk->chunks[offset / CHUNK] + in;

        if(write)
            base_memcpy(at, out, (size_t)part);
        else
            base_memcpy(out, at, (size_t)part);

        out += part;
        offset += part;
        length -= part;
    }
}

static int disk_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    ram_disk *disk = context;

    if((sector + count) * disk->sector_size > disk->bytes) return -DOS64_E_SEEK;

    copy(disk, sector * disk->sector_size, buffer, (uint64_t)count * disk->sector_size, false);
    return 0;
}

static int disk_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    ram_disk *disk = context;

    if((sector + count) * disk->sector_size > disk->bytes) return -DOS64_E_SEEK;

    copy(disk, sector * disk->sector_size, (void *)buffer, (uint64_t)count * disk->sector_size, true);
    return 0;
}

static bool format_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return disk_read(context, sector, count, buffer) == 0; }

static bool format_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{ return disk_write(context, sector, count, buffer) == 0; }

static void now(fs_time *time)
{
    dos64_date_time t;

    if(!dos64k_date_time(&t)) return;

    *time = (fs_time){
        .year = t.year, .month = t.month, .day = t.day, .hour = t.hour, .minute = t.minute, .second = t.second};
}

static void free_disk(ram_disk *disk)
{
    if(disk->chunks)
        for(uint64_t i = 0; i < (disk->bytes + CHUNK - 1) / CHUNK; i++) dos64k_free(disk->chunks[i]);

    dos64k_free(disk->chunks);
    dos64k_free(disk);
}

/** The next number on the line, after blanks: false when there is none, true with *p past it. */
static bool next_number(const char **p, uint64_t *value)
{
    const char *s = *p;

    while(*s == ' ' || *s == '\t') s++;

    if(*s < '0' || *s > '9') return false;

    for(*value = 0; *s >= '0' && *s <= '9'; s++) *value = *value * 10 + (uint64_t)(*s - '0');

    *p = s;
    return true;
}

static void say(bool quiet, const char *text)
{
    if(quiet)
        dos64k_log("%s", text);
    else
        dos64k_print("%s", text);
}

int DriverEntry(const dos64_driver_info *info)
{
    uint64_t    kib = DEFAULT_KIB, sector_size = 512, entries = 64, value;
    bool        quiet   = false;
    const char *p       = info->arguments ? info->arguments : "";
    int         numbers = 0;
    char        line[160];

    // ABI 5 brought dos64k_print() and dos64k_format(), which it uses.
    if(info->abi < 5)
    {
        dos64k_print("RAMDRIVE.SYS: needs a DOS64 kernel of driver ABI 5 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // DiskSize, SectorSize and NumEntries, in that order, and the switches anywhere.
    for(;;)
    {
        while(*p == ' ' || *p == '\t') p++;

        if(!*p) break;

        if(*p == '/' || *p == '-')
        {
            char s = (char)(p[1] | 0x20);

            if(s != 'e' && s != 'a' && s != 'q')
            {
                dos64k_print("RAMDRIVE: invalid switch - %s", p);
                return -DOS64_E_INVALID_PARAMETER;
            }

            quiet = quiet || s == 'q';
            p += 2;
            continue;
        }

        if(numbers == 3 || !next_number(&p, &value))
        {
            dos64k_print("RAMDRIVE: invalid parameter - %s", p);
            return -DOS64_E_INVALID_PARAMETER;
        }

        if(numbers == 0)
            kib = value;
        else if(numbers == 1)
            sector_size = value;
        else
            entries = value;

        numbers++;
    }

    // MS-DOS's sizes, and DOS64's larger disks; 128 and 256-byte sectors, which FAT has no room for, become 512.
    if(kib < MIN_KIB || kib > MAX_KIB)
    {
        dos64k_print("RAMDRIVE: the disk size is from %u to %u KB", MIN_KIB, MAX_KIB);
        return -DOS64_E_INVALID_PARAMETER;
    }

    if(sector_size == 128 || sector_size == 256) sector_size = 512;

    if(sector_size != 512 && sector_size != 1024 && sector_size != 2048 && sector_size != 4096)
    {
        dos64k_print("RAMDRIVE: the sector size is 128, 256, 512, 1024, 2048 or 4096 bytes");
        return -DOS64_E_INVALID_PARAMETER;
    }

    if(entries < 2 || entries > 1024)
    {
        dos64k_print("RAMDRIVE: the directory entries are from 2 to 1024");
        return -DOS64_E_INVALID_PARAMETER;
    }

    // The root directory takes whole sectors.
    entries = (entries * 32 + sector_size - 1) / sector_size * sector_size / 32;

    ram_disk *disk   = dos64k_alloc(sizeof(*disk));
    uint64_t  chunks = (kib * 1024 + CHUNK - 1) / CHUNK;

    if(!disk || !(disk->chunks = dos64k_alloc(chunks * sizeof(*disk->chunks))))
    {
        dos64k_free(disk);
        dos64k_print("RAMDRIVE: insufficient memory");
        return -DOS64_E_NO_MEMORY;
    }

    disk->bytes       = kib * 1024 / sector_size * sector_size;
    disk->sector_size = (uint32_t)sector_size;

    for(uint64_t i = 0; i < chunks; i++)
        if(!(disk->chunks[i] = dos64k_alloc(CHUNK)))
        {
            free_disk(disk);
            dos64k_print("RAMDRIVE: insufficient memory for %u KB", (unsigned)kib);
            return -DOS64_E_NO_MEMORY;
        }

    fs_device             device  = {.sector_size = disk->sector_size,
                                     .sectors     = disk->bytes / sector_size,
                                     .read        = format_read,
                                     .write       = format_write,
                                     .context     = disk,
                                     .allocate    = dos64k_alloc,
                                     .free        = dos64k_free,
                                     .now         = now};
    fs_fat_format_options options = {.root_entries = (uint32_t)entries, .fats = 1, .label = "RAMDRIVE", .media = 0xF8};

    if(fs_fat_format(&device, &options) != FS_OK)
    {
        free_disk(disk);
        dos64k_print("RAMDRIVE: the disk could not be formatted");
        return -DOS64_E_GENERAL_FAILURE;
    }

    // ram0, ram1 and so on: the first name no other disk has. Each DEVICE= line loads an image of its own, with its
    // own copy of these.
    static char               name[8];
    static dos64_block_device block;
    int                       drive = -DOS64_E_FILE_EXISTS;

    block = (dos64_block_device){.name        = name,
                                 .context     = disk,
                                 .sector_size = disk->sector_size,
                                 .sectors     = disk->bytes / sector_size,
                                 .read        = disk_read,
                                 .write       = disk_write};

    // Another name only when this one is taken, which a kernel older than ABI 13 told as a full table.
    for(int n = 0; n < 10 && (drive == -DOS64_E_FILE_EXISTS || (info->abi < 13 && drive == -DOS64_E_TOO_MANY_OPEN));
        n++)
    {
        dos64k_format(name, sizeof(name), "ram%d", n);
        drive = dos64k_add_block_device(&block);
    }

    if(drive < 0)
    {
        // A kernel older than ABI 13 kept a disk it gave no letter to, and may still read it: its memory stays.
        if(info->abi >= 13 || drive != -DOS64_E_INVALID_DRIVE) free_disk(disk);

        if(drive == -DOS64_E_INVALID_DRIVE)
            dos64k_print("RAMDRIVE: no drive letter is free");
        else
            dos64k_print("RAMDRIVE: the disk could not be added");

        return drive;
    }

    dos64k_format(line, sizeof(line), "RAMDRIVE: RAM disk %c:, %u KB, %u-byte sectors, %u directory entries",
                  'A' + drive, (unsigned)kib, (unsigned)sector_size, (unsigned)entries);
    say(quiet, line);
    return 0;
}
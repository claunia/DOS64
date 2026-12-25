// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ramdisk.c
 * @brief RAMDISK.SYS, a driver of a block device: a disk in memory, of a size given on its command line, formatted
 * with FAT as it loads, which gets the next free drive letter and loses its files when DOS64 stops.
 *
 * DEVICE=RAMDISK.SYS [kilobytes] [/Q] in CONFIG.SYS, or DEVLOAD RAMDISK.SYS [kilobytes], makes a disk of 1024 KB, or
 * of the size given, from 64 KB to 256 MB: FAT12 up to 2 MB, FAT16 above.
 *
 * A block device is sectors that the kernel reads and writes through two functions; the kernel's file systems find
 * the FAT volume on it as on any disk. The driver writes the volume's start itself, as RAMDRIVE.SYS did: a boot
 * sector with its BIOS parameter block, two empty FATs and a root directory with the volume's label.
 */

#include <dos64/driver.h>

#define SECTOR       512   ///< Bytes a sector.
#define ROOT_ENTRIES 512   ///< The root directory's entries, of 32 bytes: 32 sectors.
#define DEFAULT_KB   1024  ///< The size without one on the command line.

static uint8_t *disk;  ///< The disk's bytes, from the kernel's memory.

/** Reads sectors: the kernel checked that they are on the disk. */
static int ramdisk_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    (void)context;
    __builtin_memcpy(buffer, disk + sector * SECTOR, (size_t)count * SECTOR);
    return 0;
}

static int ramdisk_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    (void)context;
    __builtin_memcpy(disk + sector * SECTOR, buffer, (size_t)count * SECTOR);
    return 0;
}

static char               name[16];  ///< "ramdisk1", or the next number free, as each disk's name must be its own.
static dos64_block_device device = {name, NULL, SECTOR, 0, 0, 0, ramdisk_read, ramdisk_write};

static void put16(uint8_t *p, unsigned value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, value & 0xFFFF);
    put16(p + 2, value >> 16);
}

/**
 * Formats the disk of @p sectors: the FAT type, the sectors of a cluster and of each FAT chosen as FORMAT chooses
 * them, the fewest sectors a cluster that keep FAT12 under 4085 clusters, or FAT16 under 65525. Returns 12 or 16, or
 * 0 when the disk is too large for FAT16.
 */
static int format(uint32_t sectors)
{
    uint32_t root = ROOT_ENTRIES * 32 / SECTOR, per_cluster, fat_sectors = 0, clusters = 0;
    int      bits = 0;

    for(per_cluster = 1; per_cluster <= 128 && !bits; per_cluster *= 2)
        for(int try = 12; try <= 16 && !bits; try += 4)
        {
            // A FAT has an entry for each cluster and two more, of 12 or 16 bits; the clusters are what is left.
            uint32_t entries = sectors / per_cluster + 2;

            fat_sectors = (entries * (uint32_t)try / 8 + SECTOR - 1) / SECTOR;
            clusters    = (sectors - 1 - 2 * fat_sectors - root) / per_cluster;

            if(try == 12 ? clusters < 4085 : clusters >= 4085 && clusters < 65525) bits =
                try
                    ;
        }

    if(!bits) return 0;

    per_cluster /= 2;  // The loop doubled it once more after it found one.

    // The boot sector: a jump, an OEM name, the BIOS parameter block, and the signature at its end.
    uint8_t *boot = disk;

    boot[0] = 0xEB, boot[1] = 0x3C, boot[2] = 0x90;
    __builtin_memcpy(boot + 3, "DOS64RAM", 8);
    put16(boot + 11, SECTOR);
    boot[13] = (uint8_t)per_cluster;
    put16(boot + 14, 1);  // Reserved sectors: the boot sector.
    boot[16] = 2;         // FATs.
    put16(boot + 17, ROOT_ENTRIES);
    put16(boot + 19, sectors < 65536 ? sectors : 0);
    boot[21] = 0xF8;  // A fixed disk.
    put16(boot + 22, fat_sectors);
    put16(boot + 24, 32);  // Sectors a track and heads: a disk in memory has none, but DOS wants some.
    put16(boot + 26, 64);
    put32(boot + 32, sectors < 65536 ? 0 : sectors);
    boot[36] = 0x80;  // The drive number, and the extended boot signature, after which come
    boot[38] = 0x29;  // the serial number, the label and the file system's name.
    put32(boot + 39, (uint32_t)dos64k_ticks() ^ 0x64646464);
    __builtin_memcpy(boot + 43, "RAMDISK    ", 11);
    __builtin_memcpy(boot + 54, bits == 12 ? "FAT12   " : "FAT16   ", 8);
    boot[510] = 0x55, boot[511] = 0xAA;

    // Each FAT starts with the media byte and an end of chain, for the two clusters that do not exist.
    for(int fat = 0; fat < 2; fat++)
    {
        uint8_t *p = disk + (1 + fat * fat_sectors) * SECTOR;

        p[0] = 0xF8, p[1] = 0xFF, p[2] = 0xFF;

        if(bits == 16) p[3] = 0xFF;
    }

    // The root directory's first entry: the volume's label.
    uint8_t *label = disk + (1 + 2 * fat_sectors) * SECTOR;

    __builtin_memcpy(label, "RAMDISK    ", 11);
    label[11] = 0x08;

    return bits;
}

/**
 * Reads the command line: the disk's size in kilobytes, in @p kb, 0 without one, and /Q, in @p quiet. A driver
 * refuses what it does not take, saying what it is, rather than ignoring it, and does not load: false then.
 */
static bool command_line(const char *arguments, uint32_t *kb, bool *quiet)
{
    *kb    = 0;
    *quiet = false;

    for(const char *s = arguments ? arguments : ""; *s;)
    {
        if(*s == ' ' || *s == '\t')
        {
            s++;
            continue;
        }

        const char *word   = s;
        bool        digits = true;

        for(; *s && *s != ' ' && *s != '\t'; s++)
            if(*s < '0' || *s > '9') digits = false;

        if((word[0] == '/' || word[0] == '-') && (word[1] | 0x20) == 'q' && s == word + 2)
            *quiet = true;
        else if(digits && !*kb && s - word <= 6)
            for(const char *d = word; d < s; d++) *kb = *kb * 10 + (uint32_t)(*d - '0');
        else
        {
            dos64k_print("RAMDISK.SYS: unknown %s %.*s; use the size in kilobytes and /Q",
                         word[0] == '/' || word[0] == '-' ? "switch" : "argument", (int)(s - word), word);
            return false;
        }
    }

    return true;
}

int DriverEntry(const dos64_driver_info *info)
{
    bool     quiet;
    uint32_t kb;

    if(!command_line(info->arguments, &kb, &quiet)) return -DOS64_E_INVALID_PARAMETER;

    if(!kb) kb = DEFAULT_KB;

    if(kb < 64 || kb > 256 * 1024)
    {
        dos64k_print("RAMDISK.SYS: %u KB is not a size from 64 KB to 256 MB", kb);
        return -DOS64_E_INVALID_PARAMETER;
    }

    // Zeroed memory, as dos64k_alloc() gives it: empty FATs and directories need no more.
    disk = dos64k_alloc((size_t)kb * 1024);

    if(!disk)
    {
        dos64k_print("RAMDISK.SYS: not enough memory for %u KB", kb);
        return -DOS64_E_NO_MEMORY;
    }

    device.sectors = (uint64_t)kb * 1024 / SECTOR;

    int bits  = format((uint32_t)device.sectors);
    int drive = -DOS64_E_INVALID_PARAMETER;

    // Each RAMDISK.SYS loaded is a disk of its own, whose name another may have taken: the next number is tried.
    for(int number = 1; bits && number < 100; number++)
    {
        dos64k_format(name, sizeof(name), "ramdisk%d", number);
        drive = dos64k_add_block_device(&device);

        if(drive != -DOS64_E_FILE_EXISTS) break;
    }

    // A device the kernel refused is not kept: its memory is the driver's to free.
    if(drive < 0)
    {
        dos64k_free(disk);
        return drive;
    }

    if(!quiet) dos64k_print("RAMDISK.SYS: drive %c:, %u KB of memory, FAT%d", 'A' + drive, kb, bits);

    return 0;
}
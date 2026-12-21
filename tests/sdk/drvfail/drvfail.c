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
 * @file drvfail.c
 * @brief DRVFAIL.SYS: a test driver that does what DOS64's own drivers never do, for the kernel's answer to be seen.
 *
 * DEVLOAD C:\TESTS\DRVFAIL.SYS with one switch or more:
 *
 * - /TIMER: adds a timer, then fails DriverEntry(): the kernel keeps the driver, as the timer would call into it.
 * - /REMOVABLE: adds a removable disk, a FAT12 diskette of 1.44 MB in memory, which takes A: or B:.
 * - /NOTREADY: adds a disk whose reads and writes fail with DOS64_E_NOT_READY, as a drive without its medium.
 * - /PROTECT: adds a removable FAT12 diskette whose writes fail with DOS64_E_WRITE_PROTECT.
 * - /TWICE: adds the character device "drvfail", in lower case, twice: the second is refused.
 *
 * What it does goes to the console and the kernel log, as "DRVFAIL.SYS: ...".
 */

#include <stdbool.h>
#include <stdint.h>

#include <dos64/driver.h>
#include <dos64/syscalls.h>

#define SECTOR  512
#define SECTORS 2880  ///< A 1.44 MB diskette's.

/** A diskette in memory, and how its sectors fail. */
typedef struct
{
    uint8_t *image;
    int      read_error;   ///< 0, or the negated code every read gives.
    int      write_error;  ///< 0, or the negated code every write gives.
} disk;

static disk removable_disk, not_ready_disk, protected_disk;
static int  ticks;

static void copy(void *to, const void *from, uint64_t bytes)
{
    for(uint64_t i = 0; i < bytes; i++) ((uint8_t *)to)[i] = ((const uint8_t *)from)[i];
}

static int disk_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const disk *d = context;

    if(d->read_error) return d->read_error;

    copy(buffer, d->image + sector * SECTOR, (uint64_t)count * SECTOR);
    return 0;
}

static int disk_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    disk *d = context;

    if(d->write_error) return d->write_error;

    copy(d->image + sector * SECTOR, buffer, (uint64_t)count * SECTOR);
    return 0;
}

static const dos64_block_device removable_device = {"drvfail-a", &removable_disk, SECTOR,    SECTORS, 1,
                                                    0,           disk_read,       disk_write};
static const dos64_block_device not_ready_device = {"drvfail-nr", &not_ready_disk, SECTOR, SECTORS, 0, 0,
                                                    disk_read,    disk_write};
static const dos64_block_device protected_device = {"drvfail-wp", &protected_disk, SECTOR, SECTORS, 1, 0,
                                                    disk_read,    disk_write};

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

/** Writes an empty FAT12 file system of a 1.44 MB diskette on a zeroed image, as FORMAT would. */
static void format(uint8_t *image, const char label[11])
{
    static const uint8_t jump[3] = {0xEB, 0x3C, 0x90};

    copy(image, jump, 3);
    copy(image + 3, "DOS64   ", 8);
    put16(image + 11, SECTOR);
    image[13] = 1;           // Sectors per cluster.
    put16(image + 14, 1);    // Reserved sectors.
    image[16] = 2;           // FATs.
    put16(image + 17, 224);  // Root directory entries.
    put16(image + 19, SECTORS);
    image[21] = 0xF0;
    put16(image + 22, 9);   // Sectors per FAT.
    put16(image + 24, 18);  // Sectors per track.
    put16(image + 26, 2);   // Heads.
    image[38] = 0x29;
    put16(image + 39, 0x6464);  // Serial number.
    put16(image + 41, 0x4c46);
    copy(image + 43, label, 11);
    copy(image + 54, "FAT12   ", 8);
    image[510] = 0x55;
    image[511] = 0xAA;

    // Each FAT starts with the media byte and the end-of-chain mark of cluster 1.
    for(int fat = 0; fat < 2; fat++)
    {
        uint8_t *first = image + (1 + fat * 9) * SECTOR;

        first[0] = 0xF0;
        first[1] = 0xFF;
        first[2] = 0xFF;
    }
}

/** Adds a disk, and says which drive it got. */
static int add_disk(const dos64_block_device *device, disk *d, const char *label, int read_error, int write_error)
{
    d->read_error  = read_error;
    d->write_error = write_error;

    if(label)
    {
        d->image = dos64k_alloc((uint64_t)SECTORS * SECTOR);

        if(!d->image) return -DOS64_E_NO_MEMORY;

        format(d->image, label);
    }

    int drive = dos64k_add_block_device(device);

    if(drive < 0)
    {
        dos64k_print("DRVFAIL.SYS: %s was refused (%d)", device->name, drive);
        if(d->image) dos64k_free(d->image);

        d->image = 0;
        return drive;
    }

    dos64k_print("DRVFAIL.SYS: %s is %c:", device->name, 'A' + drive);
    return 0;
}

static int64_t char_read(void *context, void *buffer, size_t length)
{
    (void)context;
    (void)buffer;
    (void)length;

    return 0;
}

static int64_t char_write(void *context, const void *buffer, size_t length)
{
    (void)context;
    (void)buffer;

    return (int64_t)length;
}

static const dos64_char_device char_device = {"drvfail", 0, char_read, char_write, 0};

static void tick(void *context)
{
    (void)context;

    // The image stays where the timer calls it: the first tick after the failed DriverEntry() says so.
    if(++ticks == 1) dos64k_log("DRVFAIL.SYS: the timer still runs, after DriverEntry failed");
}

/** True when the command line has @p word as a switch, in any case. */
static bool has_switch(const char *arguments, const char *word)
{
    for(const char *s = arguments ? arguments : ""; *s; s++)
    {
        if(*s != '/' || (s != arguments && s[-1] != ' ')) continue;

        size_t i = 0;

        while(word[i] && (s[1 + i] | 0x20) == (word[i] | 0x20)) i++;

        if(!word[i] && (s[1 + i] == 0 || s[1 + i] == ' ' || s[1 + i] == '/')) return true;
    }

    return false;
}

int DriverEntry(const dos64_driver_info *info)
{
    // ABI 13 brought the removable disk's A: or B:, and a failed DriverEntry() that keeps what it added.
    if(info->abi < 13)
    {
        dos64k_print("DRVFAIL.SYS: needs a DOS64 kernel of driver ABI 13 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    const char *a     = info->arguments;
    bool        timer = has_switch(a, "timer"), removable = has_switch(a, "removable");
    bool        twice = has_switch(a, "twice"), not_ready = has_switch(a, "notready");
    bool        protect = has_switch(a, "protect");
    int         r;

    if(!timer && !removable && !twice && !not_ready && !protect)
    {
        dos64k_print("DRVFAIL.SYS: /TIMER, /REMOVABLE, /NOTREADY, /PROTECT or /TWICE");
        return -DOS64_E_INVALID_PARAMETER;
    }

    if(removable && (r = add_disk(&removable_device, &removable_disk, "DRVFAIL A  ", 0, 0)) < 0) return r;

    if(not_ready && (r = add_disk(&not_ready_device, &not_ready_disk, 0, -DOS64_E_NOT_READY, -DOS64_E_NOT_READY)) < 0)
        return r;

    if(protect && (r = add_disk(&protected_device, &protected_disk, "DRVFAIL WP ", 0, -DOS64_E_WRITE_PROTECT)) < 0)
        return r;

    if(twice)
    {
        int first = dos64k_add_char_device(&char_device), second = dos64k_add_char_device(&char_device);

        dos64k_print("DRVFAIL.SYS: drvfail added (%d), then again (%d)", first, second);
    }

    if(timer)
    {
        int number = dos64k_timer_add(1000, tick, 0);

        dos64k_print("DRVFAIL.SYS: timer %d added; DriverEntry fails now", number);
        return -DOS64_E_GENERAL_FAILURE;
    }

    return 0;
}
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
 * @file fdisk.h
 * @brief FDISK's disks: their partition tables, as read and written through the drive IOCTLs, and what can be done to
 * them.
 */

#ifndef DOS64_FDISK_FDISK_H
#define DOS64_FDISK_FDISK_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64.h>
#include <ioctl.h>
#include <part/part.h>

#define MAX_DISKS 16

typedef struct
{
    uint8_t         number;  ///< DOS64_DISK_FIRST and up.
    dos64_disk_info info;
    char            model[DOS64_DISK_MODEL_SIZE];  ///< As the disk names itself; "" when it does not.
    part_scheme     scheme;
    part_mbr        mbr;
    uint32_t        gpt_count;
    part_entry      gpt[PART_GPT_ENTRIES];
    uint8_t         disk_guid[16];
    bool            changed;  ///< Something was written since FDISK started.
} fdisk_disk;

/** What a partition is, as FDISK shows it. */
typedef enum
{
    KIND_PRIMARY,
    KIND_EXTENDED,
    KIND_LOGICAL,
    KIND_NON_DOS,  ///< An MBR partition of a type DOS64 does not use.
    KIND_EFI,      ///< The EFI System partition, MBR or GPT.
    KIND_GPT_DATA,
    KIND_GPT_OTHER
} partition_kind;

typedef struct
{
    uint32_t       number;  ///< MBR: 1-4 primary, 5 and up logical; GPT: entry number.
    partition_kind kind;
    uint64_t       first, sectors;
    uint8_t        type;
    bool           active;
    char           letter;  ///< Its drive letter, or 0.
    char           label[12];
    char           system[9];
} partition_view;

typedef enum
{
    FDISK_OK,
    FDISK_IO_ERROR,
    FDISK_NO_SPACE,     ///< No free space, or not as much as asked.
    FDISK_NO_SLOT,      ///< The four primary slots, or the logical drives, are all in use.
    FDISK_EXISTS,       ///< There is an extended partition already.
    FDISK_NO_EXTENDED,  ///< Logical drives need an extended partition.
    FDISK_NOT_FOUND,
    FDISK_NOT_EMPTY,  ///< The extended partition still holds logical drives.
    FDISK_WRONG_KIND,
    FDISK_GPT_ONLY,
    FDISK_MBR_ONLY
} fdisk_status;

const char *fdisk_message(fdisk_status status);

/** /X: partition types without LBA, as MS-DOS before 7.0 gave. */
extern bool fdisk_no_lba;

/** Finds the fixed disks, from DOS64_DISK_FIRST on; their count. */
int disks_find(fdisk_disk *disks, int max);

/** Reads the partition table of @p d again. */
fdisk_status disk_load(fdisk_disk *d);

/** Bytes in a sector count, and sectors in a number of MiB, for @p d. */
uint64_t disk_mib(const fdisk_disk *d, uint64_t sectors);
uint64_t disk_sectors_of(const fdisk_disk *d, uint64_t mib);

/** The partitions of @p d, primary and extended first, then logical; their count. */
int disk_partitions(const fdisk_disk *d, partition_view *views, int max);

/** The largest free area, in sectors: for primary partitions (or GPT ones), or with @p logical inside the extended. */
uint64_t disk_free(const fdisk_disk *d, bool logical);

/** Creates a partition of @p sectors sectors, 0 for all the free space. @p fat32 chooses FAT32 types. */
fdisk_status disk_create_primary(fdisk_disk *d, uint64_t sectors, int type, bool fat32, uint32_t *number);
fdisk_status disk_create_extended(fdisk_disk *d, uint64_t sectors, uint32_t *number);
fdisk_status disk_create_logical(fdisk_disk *d, uint64_t sectors, int type, bool fat32, uint32_t *number);
fdisk_status disk_create_efi(fdisk_disk *d, uint64_t sectors, uint32_t *number);

fdisk_status disk_delete(fdisk_disk *d, uint32_t number);
fdisk_status disk_activate(fdisk_disk *d, uint32_t number);

/** Empties the partition table, as MBR, or with @p gpt as an empty GPT. */
fdisk_status disk_clear(fdisk_disk *d, bool gpt);

/** Writes sector 0's boot code again, keeping the table: FDISK /MBR. */
fdisk_status disk_write_boot_code(fdisk_disk *d);

#endif  // DOS64_FDISK_FDISK_H
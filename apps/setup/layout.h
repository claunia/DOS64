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
 * @file layout.h
 * @brief SETUP's partitions: where DOS64 goes on a disk, and the partition table that puts it there.
 *
 * DOS64 goes on the whole disk, which gets a new GPT or MBR table, on free space, or on a partition there is. Its
 * partitions are laid out as DOS64's disk images are (D039): a FAT system partition first, then an 8 MiB EFI System
 * partition for the loader; an exFAT one after its EFI System partition, as the firmware reads only FAT. A disk that
 * has an EFI System partition keeps it, and gets no second one. A partition formatted as exFAT on a disk without one
 * gives its first 8 MiB to a new one.
 */

#ifndef DOS64_SETUP_LAYOUT_H
#define DOS64_SETUP_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <part/part.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Partitions start and end on MiB boundaries.
#define LAYOUT_ALIGN (1024u * 1024u)

/// The size of the EFI System partition SETUP makes, as DOS64's images have.
#define LAYOUT_ESP_SIZE (8u * 1024u * 1024u)

/// The partitions SETUP reads from a disk: every GPT entry, or the MBR's primary and logical partitions.
#define LAYOUT_MAX_PARTITIONS PART_GPT_ENTRIES

#define LAYOUT_MAX_REGIONS (LAYOUT_MAX_PARTITIONS + 1)

    /** The file systems DOS64 can be installed on. */
    typedef enum
    {
        LAYOUT_FAT16,
        LAYOUT_FAT32,
        LAYOUT_EXFAT
    } layout_fs;

    /** A disk, as its partition table says. */
    typedef struct
    {
        uint32_t    sector_size;
        uint64_t    sectors;
        part_scheme scheme;
        bool        corrupt;        ///< Its table could not be read: only erasing the disk is possible.
        part_mbr    mbr;            ///< MBR disks: the table, as it is written back.
        uint8_t     disk_guid[16];  ///< GPT disks.
        uint32_t    count;          ///< The partitions, as part_scan lists them.
        part_entry  entries[LAYOUT_MAX_PARTITIONS];
    } layout_disk;

    /** Free space on a disk, on MiB boundaries. */
    typedef struct
    {
        uint64_t first, sectors;
    } layout_region;

    typedef enum
    {
        LAYOUT_ERASE,     ///< The whole disk, with a new partition table.
        LAYOUT_FREE,      ///< A region of free space.
        LAYOUT_PARTITION  ///< A partition there is, formatted again or kept.
    } layout_where;

    /** Where DOS64 goes and on what. */
    typedef struct
    {
        layout_where where;
        part_scheme  scheme;     ///< LAYOUT_ERASE: the new table's, PART_SCHEME_GPT or PART_SCHEME_MBR.
        uint32_t     region;     ///< LAYOUT_FREE: which of layout_free's regions.
        uint32_t     partition;  ///< LAYOUT_PARTITION: its number, as part_scan gives it.
        layout_fs    fs;
        uint64_t sectors;  ///< New partitions: the system partition's size; 0 for all the room the file system takes.
        bool     keep;     ///< LAYOUT_PARTITION: its files stay, so it is neither formatted nor moved.
    } layout_choice;

    /** A partition of the plan, with what a UEFI boot entry names it by. */
    typedef struct
    {
        uint64_t first, sectors;
        uint32_t number;         ///< As UEFI numbers it: MBR primary 1-4 and logical from 5, or the GPT entry.
        uint8_t  signature[16];  ///< The MBR disk signature, in the first four bytes, or the partition's GPT GUID.
        bool     gpt;
    } layout_partition;

    /** What SETUP does to a disk. */
    typedef struct
    {
        layout_disk      table;        ///< The partition table to write.
        bool             write_table;  ///< False when the table stays as it is.
        bool             erase;        ///< The old table goes, a GPT's backup at the end of the disk included.
        layout_partition system;       ///< Where DOS64's file system goes.
        bool             has_esp;      ///< False: the loader goes on the system volume, which is FAT.
        bool             new_esp;      ///< The EFI System partition is new, and is formatted.
        layout_partition esp;
    } layout_plan;

    typedef enum
    {
        LAYOUT_OK,
        LAYOUT_IO_ERROR,
        LAYOUT_NO_SPACE,    ///< The region or the disk is too small, or smaller than the size asked.
        LAYOUT_NO_SLOT,     ///< The MBR's four primary slots, or the GPT's entries, are taken.
        LAYOUT_TOO_SMALL,   ///< The partition is too small for the file system.
        LAYOUT_TOO_BIG,     ///< The partition is too big for FAT16.
        LAYOUT_NOT_FOUND,   ///< No such region or partition.
        LAYOUT_WRONG_KIND,  ///< The partition is an EFI System or an extended partition.
        LAYOUT_NO_ESP,      ///< exFAT without an EFI System partition, which its partition cannot give.
        LAYOUT_CORRUPT      ///< The disk's partition table could not be read.
    } layout_status;

    /** Fills @p bytes with random bytes, for GUIDs and the MBR signature. */
    typedef void (*layout_random)(void *context, uint8_t *bytes, size_t count);

    /** Reads the partition table of a disk of @p sectors sectors of @p sector_size bytes. */
    layout_status layout_read(part_read read, void *context, uint32_t sector_size, uint64_t sectors, layout_disk *disk);

    /** The disk's free regions, of 1 MiB at least, in disk order; their count. None on a disk without a table. */
    uint32_t layout_free(const layout_disk *disk, layout_region *regions, uint32_t max);

    /** The smallest and largest sizes, in sectors, of a volume of @p fs on sectors of @p sector_size bytes. */
    void layout_fs_limits(layout_fs fs, uint32_t sector_size, uint64_t *min, uint64_t *max);

    /** True when the partition is an EFI System partition. */
    bool layout_is_esp(const part_entry *entry);

    /** Plans putting DOS64 on @p disk as @p choice says. */
    layout_status layout_make(const layout_disk *disk, const layout_choice *choice, layout_random random, void *context,
                              layout_plan *plan);

    /** Writes the plan's partition table, when it changes. */
    layout_status layout_write(part_read read, part_write write, void *context, const layout_plan *plan);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SETUP_LAYOUT_H
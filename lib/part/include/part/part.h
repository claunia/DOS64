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
 * @file part.h
 * @brief Reading MBR and GPT partition tables.
 *
 * part_scan() reads sectors through a callback, so the same code serves the kernel, host tools and tests. It reports
 * which scheme the disk uses and its partitions, in table order. Every offset and size read from the disk is checked
 * against the disk's size.
 */

#ifndef DOS64_PART_PART_H
#define DOS64_PART_PART_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Reads @p count sectors starting at @p sector. Returns true on success. */
    typedef bool (*part_read)(void *context, uint64_t sector, uint32_t count, void *buffer);

    typedef enum
    {
        PART_SCHEME_NONE,  ///< No partition table: the whole disk is one volume, or it is blank.
        PART_SCHEME_MBR,
        PART_SCHEME_GPT
    } part_scheme;

    typedef enum
    {
        PART_OK = 0,
        PART_IO_ERROR,  ///< A sector could not be read.
        PART_TOO_MANY,  ///< There were more partitions than room for them; the first ones were returned.
        PART_CORRUPT,   ///< A GPT disk whose primary and backup tables are both damaged.
        PART_BAD_SECTOR_SIZE
    } part_status;

/// MBR partition types the scanner treats specially.
#define PART_TYPE_EXTENDED_CHS 0x05
#define PART_TYPE_EXTENDED_LBA 0x0F
#define PART_TYPE_EXTENDED_LNX 0x85
#define PART_TYPE_GPT          0xEE

    typedef struct
    {
        uint64_t first;            ///< First sector.
        uint64_t sectors;          ///< Number of sectors.
        uint32_t number;           ///< MBR: 1-4 primary, 5 and up logical. GPT: entry index + 1.
        uint8_t  type;             ///< MBR partition type, or PART_TYPE_GPT for GPT entries.
        bool     active;           ///< MBR boot flag.
        bool     logical;          ///< In an MBR extended partition.
        uint8_t  type_guid[16];    ///< GPT partition type, as stored on disk.
        uint8_t  unique_guid[16];  ///< GPT partition identity.
        uint64_t attributes;       ///< GPT attributes.
        uint16_t name[36];         ///< GPT name, UTF-16LE, zero terminated when shorter.
    } part_entry;

    typedef struct
    {
        part_scheme scheme;
        uint32_t    mbr_signature;    ///< MBR disk signature, at offset 440.
        uint8_t     disk_guid[16];    ///< GPT disk identity.
        bool        gpt_from_backup;  ///< The primary GPT was damaged and the backup was used.
        uint32_t    count;            ///< Partitions found.
    } part_table;

    /**
     * Reads the partition table of a disk of @p disk_sectors sectors of @p sector_size bytes (512 to 4096), storing up
     * to
     * @p max partitions in @p entries.
     */
    part_status part_scan(part_read read, void *context, uint32_t sector_size, uint64_t disk_sectors, part_table *table,
                          part_entry *entries, uint32_t max);

    /** True for MBR types DOS64 can mount: FAT12, FAT16, FAT32, exFAT/NTFS (0x07) and the EFI System partition. */
    bool part_type_is_dos(uint8_t type);

    /// Bytes from the start of a partition that part_foreign_filesystem looks at: the boot sector and the ext
    /// superblock.
#define PART_PROBE_SIZE 2048

    /**
     * The name of a filesystem DOS64 cannot read that the first @p size bytes of a partition hold (NTFS, ReFS,
     * BitLocker, ext2/3/4), or NULL. GPT basic data and MBR type 0x07 partitions hold such filesystems as well as FAT
     * and exFAT; they get no drive letter. An unformatted partition is not foreign: FORMAT can reach it.
     */
    const char *part_foreign_filesystem(const uint8_t *start, uint32_t size);

    /** The GPT type GUIDs of the EFI System partition and Microsoft basic data partitions, as stored on disk. */
    extern const uint8_t part_guid_efi_system[16];
    extern const uint8_t part_guid_basic_data[16];

    // ----- Writing partition tables

    /** Writes @p count sectors starting at @p sector. Returns true on success. */
    typedef bool (*part_write)(void *context, uint64_t sector, uint32_t count, const void *buffer);

#define PART_MAX_LOGICAL 64

    /** One MBR partition, primary or logical, as FDISK edits it. */
    typedef struct
    {
        uint64_t first;    ///< First sector of its data.
        uint64_t sectors;  ///< Number of sectors; 0 for an unused primary slot.
        uint8_t  type;     ///< MBR type: PART_TYPE_EXTENDED_LBA for the extended partition.
        bool     active;
        uint64_t ebr;  ///< Logical partitions: the sector of their extended boot record, before their data.
    } part_mbr_slot;

    /**
     * An MBR partition table: the four primary slots, one of which may hold the extended partition, and the logical
     * partitions in it, in disk order.
     */
    typedef struct
    {
        uint32_t      signature;  ///< The disk signature at offset 440.
        part_mbr_slot primary[4];
        uint32_t      logical_count;
        part_mbr_slot logical[PART_MAX_LOGICAL];
    } part_mbr;

    /**
     * Reads the MBR table of a disk, the extended partition and its chain included. A disk without one, or with a GPT,
     * gives an empty table; @p scheme says which it was.
     */
    part_status part_mbr_read(part_read read, void *context, uint32_t sector_size, uint64_t disk_sectors, part_mbr *mbr,
                              part_scheme *scheme);

    /**
     * Writes @p mbr: sector 0, keeping its boot code when it had a valid table (else a stub that asks the firmware for
     * the next boot device), and the extended boot record of each logical partition. An extended partition without
     * logical ones gets an empty record. Sizes and places are not checked against each other: FDISK does that.
     */
    part_status part_mbr_write(part_read read, part_write write, void *context, uint32_t sector_size,
                               uint64_t disk_sectors, const part_mbr *mbr);

#define PART_GPT_ENTRIES 128

    /** The sectors GPT partitions may use on a disk: after the primary table and before the backup. */
    void part_gpt_usable(uint32_t sector_size, uint64_t disk_sectors, uint64_t *first, uint64_t *last);

    /**
     * Writes a GPT with @p count partitions, each in entry number - 1 of 128: the protective MBR, the primary header
     * and entries, and their backups at the end of the disk. The protective MBR keeps @p security_master, the hash of
     * the Master Key of DR-DOS's system security the disk had, or 0 (D241).
     */
    part_status part_gpt_write(part_write write, void *context, uint32_t sector_size, uint64_t disk_sectors,
                               const uint8_t disk_guid[16], const part_entry *entries, uint32_t count,
                               uint32_t security_master);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PART_PART_H
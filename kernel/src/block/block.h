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
 * @file block.h
 * @brief Block devices: disks, CD-ROMs, RAM disks and partitions.
 *
 * Drivers register a block_device with their operations. Everything else reads and writes sectors through
 * block_submit() and its helpers, which check the request and pass partitions on to their disk with the partition's
 * offset added. Requests are synchronous; the system runs one thing at a time.
 */

#ifndef DOS64_KERNEL_BLOCK_BLOCK_H
#define DOS64_KERNEL_BLOCK_BLOCK_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#define BLOCK_MAX_DEVICES 64
#define BLOCK_NAME_MAX    16

typedef enum
{
    BLOCK_OK = 0,
    BLOCK_ERROR,            ///< The device reported an error.
    BLOCK_NO_MEDIA,         ///< No disc or disk is inserted.
    BLOCK_MEDIA_CHANGED,    ///< The media was changed since it was last used; the request was not done.
    BLOCK_WRITE_PROTECTED,  ///< The device or media cannot be written.
    BLOCK_OUT_OF_RANGE,     ///< The sectors are past the end of the device.
    BLOCK_TIMEOUT,          ///< The device did not answer in time.
    BLOCK_UNSUPPORTED       ///< The device cannot do that.
} block_status;

typedef enum
{
    BLOCK_DISK,
    BLOCK_CDROM,
    BLOCK_FLOPPY,
    BLOCK_RAM,
    BLOCK_PARTITION
} block_kind;

typedef enum
{
    BLOCK_READ,
    BLOCK_WRITE,
    BLOCK_FLUSH
} block_operation;

/** Which way a SCSI command's data goes. */
typedef enum
{
    BLOCK_SCSI_NONE,
    BLOCK_SCSI_IN,   ///< From the device.
    BLOCK_SCSI_OUT,  ///< To the device.
} block_scsi_direction;

/** A SCSI command passed through to a device, such as an ATAPI drive. */
typedef struct
{
    uint8_t              cdb[16];
    uint8_t              cdb_length;
    block_scsi_direction direction;
    void                *buffer;  ///< length bytes; any kernel address.
    uint32_t             length;
    uint32_t             timeout;      ///< Milliseconds, or 0 for the driver's own.
    uint32_t             transferred;  ///< Set by the driver.
    uint8_t              status;       ///< SCSI status: 0 good, 2 check condition.
    uint8_t              sense[18];    ///< Fixed-format sense data after a check condition.
} block_scsi_request;

/** The shape of a floppy disk, or of one a drive can format. */
typedef struct
{
    uint16_t cylinders;
    uint8_t  heads;
    uint8_t  sectors;  ///< Per track.
    uint16_t sector_size;
} block_geometry;

/** What a floppy drive is and takes, for FORMAT (D069). */
typedef struct
{
    uint16_t       drive_kib;    ///< The drive's own capacity, such as 1440.
    uint8_t        drive_type;   ///< As CMOS register 10h numbers them; 0 for a drive of another kind, such as USB.
    uint8_t        count;        ///< Entries in formats.
    block_geometry media;        ///< The media's format, all zeros when it is unknown or there is none.
    block_geometry formats[16];  ///< The formats the drive can write, its own first.
} block_floppy_info;

/** One track to format. */
typedef struct
{
    block_geometry geometry;  ///< The format of the whole disk, which the media takes from now on.
    uint16_t       cylinder;
    uint8_t        head;
    bool           verify;  ///< Read the track back.
} block_format_request;

/** A floppy sector by its ID field, of any size: DOS64_IOCTL_FLOPPY_READ_RAW and WRITE_RAW (D227). */
typedef struct
{
    uint8_t cylinder, head, id, size_code, rate;
    void   *buffer;  ///< 128 << size_code bytes; any kernel address.
} block_raw_sector;

#define BLOCK_RAW_IDS DOS64_RAW_FORMAT_SECTORS  ///< Most sectors of a track formatted with any IDs.

/** A floppy track formatted with any IDs: DOS64_IOCTL_FLOPPY_FORMAT_RAW. */
typedef struct
{
    uint8_t        cylinder, head, size_code, sectors, gap, fill, rate;
    const uint8_t *ids;  ///< 4 bytes a sector; any kernel address.
} block_raw_format;

typedef struct block_device block_device;

/** One transfer. */
typedef struct
{
    block_operation operation;
    uint64_t        sector;  ///< First sector, relative to the device.
    uint32_t        count;   ///< Number of sectors.
    void           *buffer;  ///< count * sector_size bytes; any kernel address.
} block_request;

/** What a driver implements. */
typedef struct
{
    block_status (*submit)(block_device *device, const block_request *request);

    /** Optional: checks removable media, updating media_present, sectors and generation. */
    block_status (*check_media)(block_device *device);

    /** Optional: passes a SCSI command through to the device. */
    block_status (*scsi)(block_device *device, block_scsi_request *request);

    /** Optional, for floppy drives: what the drive is and takes. */
    block_status (*floppy_info)(block_device *device, block_floppy_info *info);

    /**
     * Optional, for floppy drives: formats one track, and verifies it when asked. The media takes the request's
     * geometry: its size changes, and its generation moves on when it does.
     */
    block_status (*format_track)(block_device *device, const block_format_request *request);

    /** Optional, for floppy controller drives: reads or writes a sector by its ID, of any size (D227). */
    block_status (*raw_sector)(block_device *device, const block_raw_sector *request, bool write);

    /** Optional, for floppy controller drives: formats a track with any IDs, size, gap and fill. */
    block_status (*raw_format)(block_device *device, const block_raw_format *request);

    /**
     * Optional: what the device says of itself, into @p out, whose kind and length it fills (D203). A device with a
     * SCSI operation and no identify operation answers INQUIRY instead.
     */
    block_status (*identify)(block_device *device, dos64_disk_identity *out);

    /** Optional: the device's health, read from it now (D203); BLOCK_UNSUPPORTED without SMART. */
    block_status (*smart)(block_device *device, dos64_disk_smart *out);

    /**
     * Optional, for disks: puts the disk on standby, its motor stopped, until its next transfer starts it again (D406).
     * Without it, a disk with a SCSI operation is sent START STOP UNIT with the STANDBY power condition.
     */
    block_status (*standby)(block_device *device);
} block_operations;

struct block_device
{
    char                    name[BLOCK_NAME_MAX];
    block_kind              kind;
    uint32_t                sector_size;
    uint64_t                sectors;
    bool                    removable;
    bool                    ejected;  ///< Removed safely: no drive letters until it is plugged in again.
    bool                    read_only;
    bool                    media_present;
    uint32_t                generation;     ///< Changes whenever the media is changed; caches compare it.
    uint8_t                 cache_mode;     ///< Disks only: DOS64_CACHE_*, how the disk cache keeps its sectors.
    uint64_t                media_checked;  ///< Tick of the last media check, for removable devices.
    const block_operations *operations;
    void                   *driver;

    // Partitions only.
    block_device *parent;
    uint64_t      first_sector;          ///< Of the parent.
    uint8_t       partition_type;        ///< MBR type, or 0xEE for GPT partitions.
    uint8_t       partition_guid[16];    ///< GPT partition type GUID.
    uint8_t       partition_unique[16];  ///< GPT partition identity.
    bool          partition_logical;     ///< In an extended partition.
    bool          partition_active;      ///< MBR boot flag.
    uint32_t      partition_number;      ///< 1-based, in table order: primaries 1-4, logicals from 5, GPT entries.
    uint8_t       foreign;               ///< Drive letters: 0 not checked, 1 FAT, exFAT or empty, 2 another system's.

    // Disks only, filled by block_scan_partitions().
    uint8_t  scheme;        ///< A part_scheme: none, MBR or GPT.
    bool     whole_volume;  ///< No partition table, but a filesystem covers the disk.
    uint32_t mbr_signature;
    uint8_t  disk_guid[16];
    uint32_t security_master;  ///< DR-DOS's system security: the Master Key's hash in the MBR, or 0 (D241).
    bool     security_open;    ///< Its secured partitions may be used: DOS64 started from it, or its key was given.

    // Disks only, for the power timers (D406).
    uint64_t last_transfer;   ///< The tick of the last read or write.
    bool     standing_by;     ///< Put on standby since then.
    bool     standby_failed;  ///< Asked to stand by since then, and could not: not asked again until a transfer.
};

/** Adds a device. Its name must be unique. Returns false when the table is full. */
bool block_register(block_device *device);

/** Removes a device, and its partitions, from the table. */
void block_unregister(block_device *device);

uint32_t      block_count(void);
block_device *block_get(uint32_t index);

/** The number programs know disk @p disk by: from DOS64_DISK_FIRST, in the order DOS64 found the disks. */
uint8_t       block_disk_number(const block_device *disk);
block_device *block_find(const char *name);

/** Does a request, after checking it, on the device or, for a partition, its disk. */
block_status block_submit(block_device *device, const block_request *request);

block_status block_read(block_device *device, uint64_t sector, uint32_t count, void *buffer);
block_status block_write(block_device *device, uint64_t sector, uint32_t count, const void *buffer);
block_status block_flush(block_device *device);

/**
 * Puts a disk on standby (D406), after writing its cache: through its driver's standby operation, or START STOP UNIT
 * with the STANDBY power condition. BLOCK_UNSUPPORTED for other devices, partitions, and disks that can do neither.
 */
block_status block_standby(block_device *disk);

/** Called with the disk's tick after each read or write it does: the power timers' disk activity. Set once. */
extern void (*block_on_transfer)(uint64_t tick);

/** Checks removable media; for fixed devices returns BLOCK_OK at once. */
block_status block_check_media(block_device *device);

/**
 * Passes a SCSI command through to the device or, for a partition, its disk. BLOCK_ERROR when the command failed,
 * with its status and sense in @p request. The media is checked again before its next use, as the command may have
 * changed or ejected it.
 */
block_status block_scsi(block_device *device, block_scsi_request *request);

/** A floppy drive's information; BLOCK_UNSUPPORTED for other devices and partitions. */
block_status block_get_floppy_info(block_device *device, block_floppy_info *info);

/** Formats a track of a floppy drive; BLOCK_UNSUPPORTED for other devices and partitions. */
block_status block_format_track(block_device *device, const block_format_request *request);

/** A raw floppy sector read or write; BLOCK_UNSUPPORTED on drives other than the floppy controller's. */
block_status block_raw_sector_io(block_device *device, const block_raw_sector *request, bool write);

/** A raw floppy track format; BLOCK_UNSUPPORTED on drives other than the floppy controller's. */
block_status block_raw_format_track(block_device *device, const block_raw_format *request);

/**
 * Creates and registers a partition of @p parent named <parent>p<number>.
 * @return The partition, or NULL when it does not fit in the disk or memory is short.
 */
block_device *block_add_partition(block_device *parent, uint32_t number, uint64_t first_sector, uint64_t sectors);

/**
 * Reads the partition table of a disk and registers its partitions, named <disk>p<number>. Disks without a table
 * but with a filesystem boot sector in sector 0, or a UDF or btrfs volume over the whole disk, are marked
 * whole_volume.
 */
void block_scan_partitions(block_device *disk);

/** A short English description of a status. */
const char *block_status_text(block_status status);

/**
 * The DOS error a program gets for a status, as DOS's critical errors gave it: DOS64_E_NOT_READY without media or
 * when the device did not answer, DOS64_E_WRITE_PROTECT, DOS64_E_SEEK for sectors past the end,
 * DOS64_E_NOT_SUPPORTED, and DOS64_E_GENERAL_FAILURE for a device error; 0 for BLOCK_OK.
 */
uint16_t block_status_error(block_status status);

#endif  // DOS64_KERNEL_BLOCK_BLOCK_H
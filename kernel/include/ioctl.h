// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ioctl.h
 * @brief DOS64's IOCTL functions: their numbers, the bits they give and the structures they take (D302).
 *
 * A program asks them with dos64_ioctl() of <dos64.h>, or with DOS64_SYS_IOCTL of <dos64/syscalls.h>: a handle, the
 * function, and its argument, which is a number or a pointer to the function's structure. Devices' functions take a
 * handle; drive functions take a drive instead, 0 for the current one, 1 for A:, or a disk from DOS64_DISK_FIRST on.
 * Each returns 0 or what it gives, or a negated DOS64_E_* error code, as every call.
 */

#ifndef DOS64_IOCTL_H
#define DOS64_IOCTL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DOS64_IOCTL_GET_INFO 0x00  ///< Returns DOS64_DEVICE_* bits, or the drive number for files.
#define DOS64_IOCTL_SET_INFO 0x01  ///< (bits): sets DOS64_DEVICE_RAW on a device.

/**
 * (dos64_control_request *): reads from and writes to a character device's control channel, as INT 21h AX=4402h and
 * AX=4403h did: what the bytes mean is the device's, as its driver documents them. They give the bytes moved;
 * DOS64_E_INVALID_FUNCTION for a file, or for a device without DOS64_DEVICE_IOCTL in its information.
 */
#define DOS64_IOCTL_READ_CONTROL  0x02
#define DOS64_IOCTL_WRITE_CONTROL 0x03  ///< (dos64_control_request *): see DOS64_IOCTL_READ_CONTROL.

#define DOS64_IOCTL_INPUT  0x06  ///< Returns 1 when input is ready.
#define DOS64_IOCTL_OUTPUT 0x07  ///< Returns 1 when output can be written.

/**
 * (dos64_scsi_request *): passes a SCSI command through to a drive's device, such as an ATAPI CD drive. As with DOS's
 * drive IOCTLs, the handle argument is a drive instead: 0 for the current one, 1 for A:. DOS64_E_NOT_SUPPORTED when
 * the device takes no SCSI commands; DOS64_E_GENERAL_FAILURE when the command failed, with its status and sense
 * filled in.
 */
#define DOS64_IOCTL_SCSI 0x10

/**
 * Drive IOCTLs (D037) take a drive where the others take a handle: 0 for the current drive, 1 for A: to 26 for Z:,
 * or a physical disk from DOS64_DISK_FIRST on, in the order DOS64 found them.
 */
#define DOS64_DISK_FIRST 0x80

#define DOS64_IOCTL_DISK_INFO     0x11  ///< (dos64_disk_info *): the drive's or disk's information.
#define DOS64_IOCTL_READ_SECTORS  0x12  ///< (dos64_sector_request *): reads sectors, at most 1 MiB.
#define DOS64_IOCTL_WRITE_SECTORS 0x13  ///< (dos64_sector_request *): writes; a volume must be locked by the caller.
#define DOS64_IOCTL_LOCK_VOLUME   0x14  ///< (): dismounts a volume and keeps other programs off it until unlocked.
#define DOS64_IOCTL_UNLOCK_VOLUME 0x15  ///< (): ends the lock; the volume is mounted again when next used.

/**
 * (): removes the disk a drive is on safely, as before unplugging a USB flash drive: every volume on it is written
 * out and dismounted, the disk is told to stop and eject its media, and its drive letters go until it is plugged in
 * again. DOS64_E_ACCESS_DENIED, with nothing done, for the disk DOS64 started from, or when files are open on one of
 * its volumes or a program has one locked.
 */
#define DOS64_IOCTL_REMOVE_DISK 0x16

/**
 * (dos64_disk_identity *): what the drive's or disk's device says of itself (D203), as its driver read it when it
 * found the device: ATA's or ATAPI's IDENTIFY data, NVMe's identify controller data, or a SCSI device's INQUIRY data.
 * DOS64_E_NOT_SUPPORTED for a device that says nothing, as a RAM disk.
 */
#define DOS64_IOCTL_IDENTIFY 0x17

#define DOS64_IDENTITY_ATA   1  ///< IDENTIFY DEVICE's 512 bytes.
#define DOS64_IDENTITY_ATAPI 2  ///< IDENTIFY PACKET DEVICE's 512 bytes.
#define DOS64_IDENTITY_NVME  3  ///< The controller's 4096 bytes.
#define DOS64_IDENTITY_SCSI  4  ///< INQUIRY's data.

/**
 * (dos64_disk_smart *): the drive's or disk's health, read from the device now (D203): ATA's SMART data and
 * thresholds, or NVMe's SMART / health log. DOS64_E_NOT_SUPPORTED for a device without SMART, or with it off.
 */
#define DOS64_IOCTL_SMART 0x18

/**
 * (char[DOS64_DISK_MODEL_SIZE]): the drive's or disk's model, as its device names itself in what DOS64_IOCTL_IDENTIFY
 * gives: ATA's and NVMe's model number, or a SCSI device's vendor and product, without their padding. Programs that
 * list disks, as SETUP and FDISK, name them by it. DOS64_E_NOT_SUPPORTED as for DOS64_IOCTL_IDENTIFY.
 */
#define DOS64_IOCTL_DISK_MODEL 0x19
#define DOS64_DISK_MODEL_SIZE  48  ///< Bytes of the model DOS64_IOCTL_DISK_MODEL writes, its terminating NUL included.

/**
 * (dos64_file_extents *): on a file's handle, where its data is on its drive: runs of the drive's sectors, as the
 * drive IOCTLs number them, in the file's order (D195). DOS64_E_NOT_SUPPORTED on drives whose filesystem cannot tell.
 */
#define DOS64_IOCTL_FILE_EXTENTS 0x20

    /** A run of consecutive sectors of a drive. */
    typedef struct
    {
        uint64_t sector;
        uint64_t count;
    } dos64_extent;

    /** What DOS64_IOCTL_FILE_EXTENTS takes: the file's runs from run first on, at most max, into extents. */
    typedef struct
    {
        uint64_t      first;    ///< The first run to give, from 0.
        uint32_t      max;      ///< How many runs extents has room for; more than 4096 count as 4096.
        uint32_t      count;    ///< Set: how many runs it gave, fewer than max when the file's runs end.
        dos64_extent *extents;  ///< The runs, in the file's order.
    } dos64_file_extents;

    /** What DOS64_IOCTL_IDENTIFY gives. */
    typedef struct
    {
        uint8_t  kind;  ///< DOS64_IDENTITY_*.
        uint8_t  reserved[3];
        uint32_t length;  ///< Bytes of identify.
        uint8_t  identify[4096];
    } dos64_disk_identity;

    /** What DOS64_IOCTL_SMART gives. */
    typedef struct
    {
        uint8_t kind;              ///< DOS64_IDENTITY_ATA or DOS64_IDENTITY_NVME, which says what data holds.
        uint8_t thresholds_valid;  ///< ATA: 1 when thresholds holds the thresholds, which some drives do not give.
        uint8_t reserved[2];
        uint8_t data[512];        ///< ATA's SMART READ DATA, or NVMe's SMART / health log page.
        uint8_t thresholds[512];  ///< ATA's SMART READ THRESHOLDS.
    } dos64_disk_smart;

    typedef struct
    {
        char     name[16];       ///< The kernel's name for the device, such as hd0 or hd0p1.
        uint8_t  kind;           ///< DOS64_DRIVE_*.
        uint8_t  removable;      ///< 1 for removable media.
        uint8_t  read_only;      ///< 1 when it cannot be written.
        uint8_t  media_present;  ///< 0 for an empty removable drive.
        uint32_t sector_size;
        uint64_t sectors;
        uint64_t first_sector;      ///< A volume's first sector on its disk; 0 for a disk.
        uint32_t partition_number;  ///< A volume's partition: 1-4 primary, 5 on logical, GPT entries; 0 for none.
        uint8_t  partition_type;    ///< Its MBR type, or 0xEE for a GPT partition.
        uint8_t  disk;              ///< The DOS64_DISK_FIRST number of the disk the drive or volume is on.
        uint8_t  locked;            ///< 1 when a program has locked the volume.
        uint8_t  reserved;
    } dos64_disk_info;

    typedef struct
    {
        uint64_t sector;  ///< The first sector, from the start of the drive or disk.
        uint32_t count;
        uint32_t reserved;
        void    *buffer;  ///< count sectors.
    } dos64_sector_request;

/**
 * Floppy drive IOCTLs (D069), for FORMAT. They take a drive as the drive IOCTLs do, and work with floppy drives of any
 * kind, the floppy controller's and USB ones; DOS64_E_NOT_SUPPORTED on other drives.
 */
#define DOS64_IOCTL_FLOPPY_INFO 0x0770  ///< (dos64_floppy_info *): the drive, its media's format, what it can write.

/**
 * (const dos64_format_track *): formats a track, and reads it back with DOS64_FORMAT_VERIFY. The disk takes the
 * geometry given, which may differ from the one it had: its sectors are those of the new format from then on. A
 * volume must be locked by the caller. DOS64_E_WRITE_PROTECT, DOS64_E_NOT_READY, DOS64_E_NOT_SUPPORTED for a
 * geometry the drive cannot write, and DOS64_E_GENERAL_FAILURE for a track that cannot be formatted or read back.
 */
#define DOS64_IOCTL_FORMAT_TRACK 0x0771

#define DOS64_FORMAT_VERIFY 0x01

/**
 * Raw floppy IOCTLs, for formats that are not one size of sector numbered from 1, as IBM's XDF (D227): a sector by
 * its ID field, of any size, and a track formatted with any list of IDs. Only the floppy controller's drives take
 * them; USB floppy drives, whose UFI commands address blocks, give DOS64_E_NOT_SUPPORTED. Writing and formatting a
 * volume's disk need its lock, as sector writes do; after them the disk is looked at again, as if it was changed.
 */
#define DOS64_IOCTL_FLOPPY_READ_RAW   0x0772  ///< (dos64_raw_sector *): reads a sector by its ID.
#define DOS64_IOCTL_FLOPPY_WRITE_RAW  0x0773  ///< (const dos64_raw_sector *): writes a sector by its ID.
#define DOS64_IOCTL_FLOPPY_FORMAT_RAW 0x0774  ///< (const dos64_raw_format *): formats a track as it says.

/// Data rates of the raw floppy IOCTLs.
#define DOS64_FLOPPY_RATE_500K     0  ///< High density: 1.2M and 1.44M disks.
#define DOS64_FLOPPY_RATE_300K     1  ///< Double density in a 5.25" high density drive.
#define DOS64_FLOPPY_RATE_250K     2  ///< Double density.
#define DOS64_FLOPPY_RATE_1M       3  ///< Extra-high density: 2.88M disks.
/// Extra-high density's rate with high density's short gap after the ID fields, 22 bytes and not 41: XDF's 3.68M disks.
#define DOS64_FLOPPY_RATE_1M_SHORT 4

#define DOS64_RAW_FORMAT_SECTORS 128  ///< Most sectors DOS64_IOCTL_FLOPPY_FORMAT_RAW formats a track with.

    /** A sector by its ID field: cylinder, head, number and size code. */
    typedef struct
    {
        uint8_t cylinder;   ///< Where the head goes, and the cylinder of the ID field.
        uint8_t head;       ///< The head, and the head of the ID field.
        uint8_t id;         ///< The sector's number in its ID field.
        uint8_t size_code;  ///< Its size: 128 bytes shifted left by it, 0 (128 bytes) to 7 (16 KB).
        uint8_t rate;       ///< DOS64_FLOPPY_RATE_*.
        uint8_t reserved[3];
        void   *buffer;  ///< 128 << size_code bytes.
    } dos64_raw_sector;

    /** A track to format with FORMAT TRACK's own parameters. */
    typedef struct
    {
        uint8_t        cylinder;
        uint8_t        head;
        uint8_t        size_code;  ///< Of the data fields written, whatever the IDs say.
        uint8_t        sectors;    ///< Up to DOS64_RAW_FORMAT_SECTORS.
        uint8_t        gap;        ///< GAP3.
        uint8_t        fill;       ///< What the sectors hold.
        uint8_t        rate;       ///< DOS64_FLOPPY_RATE_*.
        uint8_t        reserved;
        const uint8_t *ids;  ///< 4 bytes a sector, in the order they pass the head: cylinder, head, number, size code.
    } dos64_raw_format;

    /** The shape of a floppy disk. */
    typedef struct
    {
        uint16_t cylinders;
        uint8_t  heads;
        uint8_t  sectors;  ///< Per track.
        uint16_t sector_size;
        uint16_t reserved;
    } dos64_floppy_geometry;

    typedef struct
    {
        uint16_t              drive_kib;    ///< The drive's own capacity: 360, 1200, 720, 1440 or 2880.
        uint8_t               drive_type;   ///< As CMOS register 10h numbers them (1 to 5); 0 for other drives.
        uint8_t               count;        ///< The entries of formats.
        dos64_floppy_geometry media;        ///< The media's format; zeros when it is unknown or there is no disk.
        dos64_floppy_geometry formats[16];  ///< What the drive can write, its own format first.
    } dos64_floppy_info;

    typedef struct
    {
        dos64_floppy_geometry geometry;  ///< The format of the whole disk.
        uint16_t              cylinder;
        uint8_t               head;
        uint8_t               flags;  ///< DOS64_FORMAT_*.
    } dos64_format_track;

#define DOS64_SCSI_NONE 0  ///< The command moves no data.
#define DOS64_SCSI_IN   1  ///< Data comes from the device.
#define DOS64_SCSI_OUT  2  ///< Data goes to the device.

    typedef struct
    {
        uint8_t  cdb[16];  ///< The command descriptor block; ATAPI devices take 12 bytes.
        uint8_t  cdb_length;
        uint8_t  direction;     ///< DOS64_SCSI_*.
        uint8_t  status;        ///< Set: the SCSI status, 0 good, 2 check condition.
        uint8_t  sense_length;  ///< Set: the bytes of sense data.
        uint32_t length;        ///< The data's size, at most 64 KiB.
        uint32_t timeout;       ///< Milliseconds, or 0 for the driver's own.
        void    *buffer;
        uint32_t transferred;  ///< Set: the bytes moved.
        uint8_t  sense[18];    ///< Set: fixed-format sense data after a check condition.
    } dos64_scsi_request;

#define DOS64_DEVICE_STDIN  0x0001  ///< The console's input.
#define DOS64_DEVICE_STDOUT 0x0002  ///< The console's output.
#define DOS64_DEVICE_NUL    0x0004
#define DOS64_DEVICE_CLOCK  0x0008
#define DOS64_DEVICE_RAW    0x0020
#define DOS64_DEVICE_EOF    0x0040  ///< No more input.
#define DOS64_DEVICE_CHAR   0x0080  ///< A character device, not a file.
#define DOS64_DEVICE_IOCTL  0x4000  ///< The device takes DOS64_IOCTL_READ_CONTROL and DOS64_IOCTL_WRITE_CONTROL.

    /** What DOS64_IOCTL_READ_CONTROL and DOS64_IOCTL_WRITE_CONTROL take: the bytes to read into or to write. */
    typedef struct
    {
        void    *buffer;
        uint32_t length;  ///< Bytes of buffer, at most 64 KiB.
        uint32_t reserved;
    } dos64_control_request;

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IOCTL_H
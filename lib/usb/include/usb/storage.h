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
 * @file storage.h
 * @brief USB mass storage: Bulk-Only Transport wrappers, and the SCSI commands its disks understand.
 *
 * A Bulk-Only command goes out as a 31 byte Command Block Wrapper on the bulk OUT endpoint, its data follows on the
 * bulk IN or OUT endpoint, and a 13 byte Command Status Wrapper comes back on bulk IN. The commands inside are SCSI's
 * (SPC and SBC), which USB floppies (UFI) and flash drives share in the subset used here.
 */

#ifndef DOS64_USB_STORAGE_H
#define DOS64_USB_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Interface subclasses and protocols of the mass storage class.
#define USB_STORAGE_SUBCLASS_RBC     0x01
#define USB_STORAGE_SUBCLASS_MMC     0x02  ///< ATAPI CD and DVD drives.
#define USB_STORAGE_SUBCLASS_UFI     0x04  ///< Floppy drives.
#define USB_STORAGE_SUBCLASS_SFF8070 0x05
#define USB_STORAGE_SUBCLASS_SCSI    0x06
#define USB_STORAGE_PROTOCOL_CBI     0x00  ///< Control/Bulk/Interrupt, with command completion interrupts.
#define USB_STORAGE_PROTOCOL_CB      0x01  ///< Control/Bulk, without them.
#define USB_STORAGE_PROTOCOL_BOT     0x50
#define USB_STORAGE_PROTOCOL_UAS     0x62

/// Bulk-Only class requests.
#define USB_BOT_REQUEST_RESET   0xFF
#define USB_BOT_REQUEST_MAX_LUN 0xFE

/// Control/Bulk/Interrupt class request: Accept Device-Specific Command, which carries a command block.
#define USB_CBI_REQUEST_ADSC 0x00

#define USB_BOT_CBW_LENGTH 31
#define USB_BOT_CSW_LENGTH 13

/// SCSI operation codes.
#define SCSI_TEST_UNIT_READY   0x00
#define SCSI_REQUEST_SENSE     0x03
#define SCSI_FORMAT_UNIT       0x04
#define SCSI_INQUIRY           0x12
#define SCSI_MODE_SENSE_6      0x1A
#define SCSI_START_STOP        0x1B
#define SCSI_SEND_DIAGNOSTIC   0x1D
#define SCSI_PREVENT_REMOVAL   0x1E
#define SCSI_READ_FORMAT_CAPS  0x23
#define SCSI_READ_CAPACITY_10  0x25
#define SCSI_READ_10           0x28
#define SCSI_WRITE_10          0x2A
#define SCSI_VERIFY_10         0x2F
#define SCSI_SYNCHRONIZE_CACHE 0x35
#define SCSI_MODE_SENSE_10     0x5A
#define SCSI_READ_16           0x88
#define SCSI_WRITE_16          0x8A
#define SCSI_SERVICE_ACTION_IN 0x9E  ///< With service action 0x10: READ CAPACITY (16).
#define SCSI_REPORT_LUNS       0xA0
#define SCSI_READ_12           0xA8
#define SCSI_WRITE_12          0xAA

/// Sense keys.
#define SCSI_SENSE_NONE            0x0
#define SCSI_SENSE_RECOVERED       0x1
#define SCSI_SENSE_NOT_READY       0x2
#define SCSI_SENSE_MEDIUM_ERROR    0x3
#define SCSI_SENSE_HARDWARE_ERROR  0x4
#define SCSI_SENSE_ILLEGAL_REQUEST 0x5
#define SCSI_SENSE_UNIT_ATTENTION  0x6
#define SCSI_SENSE_DATA_PROTECT    0x7

/// Peripheral device types, from INQUIRY.
#define SCSI_TYPE_DISK    0x00
#define SCSI_TYPE_CDROM   0x05
#define SCSI_TYPE_OPTICAL 0x07
#define SCSI_TYPE_RBC     0x0E

    /** How a Bulk-Only command ended, from its status wrapper. */
    typedef enum
    {
        USB_BOT_PASSED,       ///< The command succeeded.
        USB_BOT_FAILED,       ///< The command failed: REQUEST SENSE says why.
        USB_BOT_PHASE_ERROR,  ///< The device lost track: it needs a reset recovery.
        USB_BOT_INVALID       ///< Not a valid status wrapper for this command: reset recovery too.
    } usb_bot_status;

    /**
     * Writes the Command Block Wrapper of a command: @p tag to match its status, @p length data bytes, coming in
     * when @p in, for logical unit @p lun, and the @p cdb_length (1 to 16) bytes of the command.
     */
    void usb_bot_cbw(uint8_t cbw[USB_BOT_CBW_LENGTH], uint32_t tag, uint32_t length, bool in, uint8_t lun,
                     const uint8_t *cdb, uint8_t cdb_length);

    /**
     * Checks the @p got bytes of a Command Status Wrapper against the command's @p tag, and gives the data bytes the
     * device did not move in @p residue.
     */
    usb_bot_status usb_bot_csw(const uint8_t *csw, size_t got, uint32_t tag, uint32_t *residue);

    /**
     * Writes a READ or WRITE command for @p count blocks from @p lba into @p cdb (16 bytes, zeroed past the
     * command): READ (10) while the blocks fit in it, READ (16) beyond. Returns the command's length, at least
     * @p min_length, as UFI devices take every command padded to 12 bytes.
     */
    uint8_t scsi_read_write(uint8_t cdb[16], bool write, uint64_t lba, uint32_t count, uint8_t min_length);

    /** What READ CAPACITY says: the number of blocks and their size. */
    typedef struct
    {
        uint64_t blocks;
        uint32_t block_size;
    } scsi_capacity;

    /**
     * Parses READ CAPACITY (10)'s 8 bytes. False when the last block does not fit in 32 bits, as READ CAPACITY (16)
     * must then be asked, or the block size is not one a disk has (512 to 64 KiB, a power of two).
     */
    bool scsi_capacity_10(const uint8_t data[8], scsi_capacity *capacity);

    /** Parses READ CAPACITY (16)'s first 12 bytes. */
    bool scsi_capacity_16(const uint8_t data[12], scsi_capacity *capacity);

    /** What INQUIRY says about a logical unit. */
    typedef struct
    {
        uint8_t type;       ///< SCSI_TYPE_*.
        bool    removable;  ///< Its medium can be removed.
        char    vendor[9];  ///< Trimmed of trailing blanks.
        char    product[17];
    } scsi_inquiry;

    /** Parses at least the first 36 bytes of standard INQUIRY data. False when the unit is not there. */
    bool scsi_parse_inquiry(const uint8_t *data, size_t length, scsi_inquiry *inquiry);

    /** The sense key, additional sense code and its qualifier, from fixed or descriptor format sense data. */
    typedef struct
    {
        uint8_t key;
        uint8_t asc;
        uint8_t ascq;
    } scsi_sense;

    /** Parses sense data; false when it holds none (no valid response code). */
    bool scsi_parse_sense(const uint8_t *data, size_t length, scsi_sense *sense);

    /** A capacity from READ FORMAT CAPACITIES. */
    typedef struct
    {
        uint32_t blocks;
        uint32_t block_size;
        uint8_t  kind;  ///< For the first, the media's: 1 unformatted, 2 formatted, 3 none. 0 for the others.
    } scsi_format_capacity;

    /**
     * Parses READ FORMAT CAPACITIES' data: the current or largest capacity first, then those the drive can format.
     * Returns how many were written to @p out (at most @p max).
     */
    size_t scsi_parse_format_capacities(const uint8_t *data, size_t length, scsi_format_capacity *out, size_t max);

    /**
     * Writes UFI's FORMAT UNIT for one track: the 12 byte command and its 12 byte parameter list (the defect list
     * header, then the format descriptor of the whole disk: @p blocks of @p block_size bytes).
     */
    void ufi_format_track(uint8_t cdb[12], uint8_t parameters[12], uint8_t track, uint8_t head, uint32_t blocks,
                          uint32_t block_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_STORAGE_H
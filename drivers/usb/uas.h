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
 * @file uas.h
 * @brief USB Attached SCSI: its information units, its pipes, its tags and the devices whose UAS is not used.
 *
 * UAS (T10's UAS-2, the USB-IF's UASP) carries SCSI commands on four bulk pipes, each named by a pipe usage descriptor:
 * command IUs go out on the command pipe, sense and response IUs come back on the status pipe, and the data moves on
 * the data-in and data-out pipes. Each command has a tag; on USB 3 the tag is the stream of its status and data. What
 * is here touches no device, and is tested on the host.
 */

#ifndef DOS64_DRIVERS_USB_UAS_H
#define DOS64_DRIVERS_USB_UAS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <usb/usb.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Information unit IDs.
#define UAS_IU_COMMAND     0x01
#define UAS_IU_SENSE       0x03
#define UAS_IU_RESPONSE    0x04
#define UAS_IU_TASK        0x05
#define UAS_IU_READ_READY  0x06
#define UAS_IU_WRITE_READY 0x07

/// Pipe IDs, in the pipe usage descriptors.
#define UAS_PIPE_COMMAND  1
#define UAS_PIPE_STATUS   2
#define UAS_PIPE_DATA_IN  3
#define UAS_PIPE_DATA_OUT 4

/// Task management functions.
#define UAS_TASK_ABORT     0x01
#define UAS_TASK_LUN_RESET 0x08

/// Response codes of a response IU.
#define UAS_RESPONSE_COMPLETE      0x00
#define UAS_RESPONSE_INVALID_IU    0x02
#define UAS_RESPONSE_NOT_SUPPORTED 0x04
#define UAS_RESPONSE_FAILED        0x05
#define UAS_RESPONSE_SUCCEEDED     0x08
#define UAS_RESPONSE_INCORRECT_LUN 0x09
#define UAS_RESPONSE_OVERLAPPED    0x0A

#define UAS_COMMAND_IU_LENGTH 32  ///< With a CDB of up to 16 bytes.
#define UAS_TASK_IU_LENGTH    16
#define UAS_STATUS_LENGTH     268  ///< The longest status IU: a sense IU with 252 bytes of sense data.

/// Tags a uas_tags hands out at most.
#define UAS_MAX_TAGS 64

    /**
     * Writes a command IU: @p tag, simple task attribute, logical unit @p lun, and the @p cdb_length (up to 16) bytes
     * of the command, padded with zeros.
     */
    void uas_command_iu(uint8_t iu[UAS_COMMAND_IU_LENGTH], uint16_t tag, uint8_t lun, const uint8_t *cdb,
                        uint8_t cdb_length);

    /** Writes a task management IU: its own @p tag, the @p function, the tag of the task it manages, and the unit. */
    void uas_task_iu(uint8_t iu[UAS_TASK_IU_LENGTH], uint16_t tag, uint8_t function, uint16_t task_tag, uint8_t lun);

    /** An IU from the status pipe. */
    typedef struct
    {
        uint8_t        id;  ///< UAS_IU_*.
        uint16_t       tag;
        uint8_t        status;        ///< Sense IU: the command's SCSI status, 0 GOOD.
        const uint8_t *sense;         ///< Sense IU: its sense data, within the IU.
        uint16_t       sense_length;  ///< Its bytes, as far as the IU has them.
        uint8_t        response;      ///< Response IU: UAS_RESPONSE_*.
    } uas_status;

    /**
     * Parses the @p length bytes of an IU from the status pipe: a sense, response, read ready or write ready IU. False
     * when it is none of them or too short.
     */
    bool uas_parse_status(const uint8_t *iu, size_t length, uas_status *out);

    /** The endpoint addresses of the four pipes. */
    typedef struct
    {
        uint8_t command, status, in, out;
    } uas_pipes;

    /**
     * Finds the four pipes of an interface's UAS setting by their pipe usage descriptors, each a bulk endpoint of the
     * right direction. False when one is missing.
     */
    bool uas_find_pipes(const usb_interface *setting, uas_pipes *pipes);

    /**
     * The tags of the commands and task management functions under way: 1 to count, handed out in turn so that the
     * tag of a command that was given up on comes back as late as it can. On USB 3 the tag is the stream.
     */
    typedef struct
    {
        uint16_t count;
        uint16_t next;
        uint64_t used;  ///< Bit n - 1 for tag n.
    } uas_tags;

    /** Tags 1 to @p count, at most UAS_MAX_TAGS. */
    void uas_tags_init(uas_tags *tags, uint16_t count);

    /** A free tag, now used; 0 when all are. */
    uint16_t uas_tag_get(uas_tags *tags);

    /** Frees a tag. */
    void uas_tag_put(uas_tags *tags, uint16_t tag);

    /**
     * Parses REPORT LUNS' data: the logical units below 16 that it lists, as peripheral or flat space addresses, into
     * @p luns. How many there are, at most @p max.
     */
    size_t uas_parse_report_luns(const uint8_t *data, size_t length, uint8_t *luns, size_t max);

    /** Whether a device's UAS is known not to work, so that it is driven through Bulk-Only Transport. */
    bool uas_broken(uint16_t vendor, uint16_t product);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_USB_UAS_H
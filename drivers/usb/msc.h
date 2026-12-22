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
 * @file msc.h
 * @brief USB mass storage: what the SCSI layer and its transports share.
 *
 * The SCSI layer, in storage.c, makes each logical unit a block device and sends it SCSI's commands (UFI's for floppy
 * drives) through the device's transport: Bulk-Only, Control/Bulk/Interrupt, also there, or USB Attached SCSI, in
 * uas.c.
 */

#ifndef DOS64_DRIVERS_USB_MSC_H
#define DOS64_DRIVERS_USB_MSC_H

#include <usb/storage.h>

#include "block/block.h"
#include "core.h"
#include "quirks.h"
#include "uas.h"

#define STORAGE_MAX_LUNS 16

typedef struct storage_unit storage_unit;

/** A mass storage interface that the driver took. */
typedef struct storage
{
    usb_driver_instance instance;
    usb_device         *device;
    uint8_t             interface;
    uint8_t             in, out;    ///< Bulk endpoint addresses.
    uint8_t             interrupt;  ///< CBI's status endpoint address, 0 for CB.
    uint8_t             protocol;   ///< USB_STORAGE_PROTOCOL_*.
    bool                ufi;        ///< A floppy drive, speaking UFI.
    uint32_t            tag;
    volatile bool       gone;
    uint8_t             luns;
    storage_unit       *units[STORAGE_MAX_LUNS];
    uint32_t            quirks;       ///< USB_QUIRK_*: what the device needs that the specifications do not say.
    bool                user_quirks;  ///< They are the user's, from LOADER.INI (D346).

    // USB Attached SCSI.
    uas_pipes pipes;
    bool      streams;  ///< On USB 3: each command's status and data go in the stream of its tag.
    uas_tags  tags;
} storage;

/** Waits @p milliseconds without running deferred work, which could take the device away under its command. */
void storage_delay(uint32_t milliseconds);

/**
 * Starts USB Attached SCSI on the interface's setting @p setting: its pipes, with streams on USB 3, then the setting
 * itself. False when it cannot, the device then being driven through Bulk-Only Transport when it has it.
 */
bool uas_start(storage *s, const usb_interface *setting);

/**
 * Runs one command through USB Attached SCSI: the command IU, @p length bytes of data in or out, and the status IU
 * back, the bytes moved going to @p moved. BLOCK_OK when the command passed; BLOCK_ERROR when it failed, with
 * @p failed set and, when the sense IU had sense data, @p sense filled and @p sensed set; BLOCK_ERROR when the
 * transport failed; BLOCK_TIMEOUT once the command has been aborted; BLOCK_NO_MEDIA when the device is gone.
 */
block_status uas_command(storage *s, uint8_t lun, const uint8_t *cdb, uint8_t cdb_length, void *data, uint32_t length,
                         bool in, uint32_t timeout, uint32_t *moved, bool *failed, scsi_sense *sense, bool *sensed);

#endif  // DOS64_DRIVERS_USB_MSC_H
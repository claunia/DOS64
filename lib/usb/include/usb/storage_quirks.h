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
 * @file storage_quirks.h
 * @brief USB mass storage quirks: DOS64's quirks, their names, and the user's own quirks of LOADER.INI.
 *
 * The meanings of the quirks, and what the mass storage driver does for each, are DOS64's own (drivers/usb/quirks.h
 * has the table of the devices that need them). Their names are what the start-up log shows, and what LOADER.INI's
 * usb-storage.quirks= takes beside Linux's letters; the kernel and CONFIGURE both read the setting with
 * usb_quirk_parse().
 */

#ifndef DOS64_USB_STORAGE_QUIRKS_H
#define DOS64_USB_STORAGE_QUIRKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// How the device is driven.
#define USB_QUIRK_NO_UAS         (1u << 0)  ///< Its UAS does not work: its Bulk-Only setting is used instead.
#define USB_QUIRK_IGNORE         (1u << 1)  ///< It says it is mass storage but is not one to drive: left alone.
#define USB_QUIRK_SINGLE_LUN     (1u << 2)  ///< Logical unit 0 alone: GET MAX LUN and REPORT LUNS are not asked.
#define USB_QUIRK_NO_REPORT_LUNS (1u << 3)  ///< UAS: REPORT LUNS is not sent, and unit 0 is the only one.
#define USB_QUIRK_SLOW           (1u << 4)  ///< A millisecond's pause before each command.
#define USB_QUIRK_CBW_32         (1u << 5)  ///< Bulk-Only: its Command Block Wrapper is sent as 32 bytes, not 31.
#define USB_QUIRK_ANY_TAG        (1u << 6)  ///< Bulk-Only: the status wrapper's tag is not the command's.
#define USB_QUIRK_NO_RESIDUE     (1u << 7)  ///< Bulk-Only: the residue is wrong. DOS64 never trusts it anyway.

/// The size of the media.
#define USB_QUIRK_CAPACITY_COUNT (1u << 8)   ///< READ CAPACITY gives the count of blocks, not the last one.
#define USB_QUIRK_CAPACITY_ODD   (1u << 9)   ///< An odd count of blocks from READ CAPACITY is one too many.
#define USB_QUIRK_CAPACITY_OK    (1u << 10)  ///< READ CAPACITY is right: DOS64 has no guess to turn off.
#define USB_QUIRK_NO_CAPACITY_16 (1u << 11)  ///< READ CAPACITY (16) is not sent.
#define USB_QUIRK_CAPACITY_16    (1u << 12)  ///< READ CAPACITY (16) is asked first, (10) only when it fails.

/// The commands the driver sends of its own.
#define USB_QUIRK_NO_MODE_SENSE (1u << 13)  ///< MODE SENSE is not sent for write protection: the media is writable.
#define USB_QUIRK_FIRST_READ    (1u << 14)  ///< The first READ (10) of new media fails or is wrong: one is sent first.
#define USB_QUIRK_NO_INQUIRY    (1u << 15)  ///< INQUIRY is not sent: the unit is taken as a removable disk.
#define USB_QUIRK_SYNC_WRITES   (1u << 16)  ///< Each write is followed by SYNCHRONIZE CACHE.
#define USB_QUIRK_WRITE_CACHE   (1u << 17)  ///< It caches writes: DOS64 sends SYNCHRONIZE CACHE on each flush anyway.
#define USB_QUIRK_SENSE_AFTER_SYNC (1u << 18)  ///< REQUEST SENSE follows each SYNCHRONIZE CACHE.
#define USB_QUIRK_SENSE_ANY        (1u << 19)  ///< Gives any length of sense: DOS64 asks for 18 bytes.
#define USB_QUIRK_SENSE_18         (1u << 20)  ///< Gives 18 bytes of sense at most, which DOS64 asks for.

/// Transfer sizes.
#define USB_QUIRK_MAX_64   (1u << 21)  ///< At most 64 blocks a READ or WRITE.
#define USB_QUIRK_MAX_240  (1u << 22)  ///< At most 240.
#define USB_QUIRK_MAX_PAGE (1u << 23)  ///< At most 4 KiB.

/// Commands from programs, through the block layer's SCSI pass-through.
#define USB_QUIRK_NO_LOCK           (1u << 24)  ///< PREVENT ALLOW MEDIUM REMOVAL is answered without the device.
#define USB_QUIRK_NO_FUA            (1u << 25)  ///< A write's FUA is cleared and SYNCHRONIZE CACHE follows it.
#define USB_QUIRK_NO_ATA_PASS       (1u << 26)  ///< ATA PASS-THROUGH (12) and (16) are refused.
#define USB_QUIRK_NO_REPORT_OPCODES (1u << 27)  ///< REPORT SUPPORTED OPERATION CODES is refused.
#define USB_QUIRK_NO_WRITE_SAME     (1u << 28)  ///< WRITE SAME (10) and (16) are refused.
#define USB_QUIRK_NO_DISC_INFO      (1u << 29)  ///< READ DISC INFORMATION is refused.

/// The entry's subclass and transport are needed: only a note, since DOS64 always takes them.
#define USB_QUIRK_OVERRIDE (1u << 30)

/// The most devices LOADER.INI's usb-storage.quirks= gives quirks to.
#define USB_QUIRK_USER_MAX 16

    /** A device's quirks from LOADER.INI's usb-storage.quirks=. */
    typedef struct
    {
        uint16_t vendor, product;
        uint32_t flags;  ///< USB_QUIRK_*.
        bool     add;    ///< Added to the table's quirks for the device; otherwise they take their place.
    } usb_quirk_user;

    /** Writes the names of the quirks of @p flags into @p buffer, separated by commas: "none" when there are none. */
    void usb_quirk_names(uint32_t flags, char *buffer, size_t size);

    /** The quirk named @p name, of @p length characters, in any case: 0 when there is none of that name. */
    uint32_t usb_quirk_named(const char *name, size_t length);

    /**
     * The quirks of one of the letters of Linux's usb-storage.quirks=, in either case, as Linux documents them for
     * the user: 0 for one it has not.
     */
    uint32_t usb_quirk_letter(char letter);

    /**
     * Reads the value of LOADER.INI's usb-storage.quirks=: devices separated by commas, each VID:PID:QUIRKS, the
     * vendor and product in hexadecimal, and the quirks as Linux's letters (such as "su"), DOS64's names (such as
     * "SLOW") or both, separated by +; nothing for none. Quirks that begin with + are added to those the table gives
     * the device, others take their place. Blanks around the devices and their parts are allowed.
     *
     * @return The devices read, at most @p most, into @p entries. A device that cannot be read is left out, and
     * @p error, when given, says what was wrong with the first one; it is empty when nothing was.
     */
    size_t usb_quirk_parse(const char *text, usb_quirk_user *entries, size_t most, char *error, size_t error_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_STORAGE_QUIRKS_H
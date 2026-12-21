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
 * @file quirks.h
 * @brief USB mass storage quirks: what a device needs that the class specifications do not say, and who needs it.
 *
 * The devices come from Linux's lists of unusual devices (third_party/linux-usb-storage), which tools/usb/mkquirks.py
 * turns into the table quirks.c searches. The lists name their quirks; the quirks here, their meanings and what the
 * driver does for each, are DOS64's own, written from the SCSI (SPC, SBC, MMC) and USB mass storage specifications
 * and from what the lists' entries say of their devices. What is here touches no device, and is tested on the host.
 */

#ifndef DOS64_DRIVERS_USB_QUIRKS_H
#define DOS64_DRIVERS_USB_QUIRKS_H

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

/// The subclass or transport of an entry that leaves the interface's own.
#define USB_QUIRK_OWN 0xFF

    /** An entry of the table. */
    typedef struct
    {
        uint16_t vendor, product;
        uint16_t release_min, release_max;  ///< The range of bcdDevice it covers, both included.
        uint8_t  subclass;                  ///< USB_STORAGE_SUBCLASS_* to use, or USB_QUIRK_OWN.
        uint8_t  protocol;                  ///< USB_STORAGE_PROTOCOL_* to use, or USB_QUIRK_OWN.
        bool     uas;                       ///< From the list of UAS devices.
        uint32_t flags;                     ///< USB_QUIRK_*.
    } usb_quirk_entry;

    /** A quirk name of the lists and its entries: for the tests. */
    typedef struct
    {
        const char *name;
        unsigned    kept, skipped;  ///< Entries in the table, and left out of it.
        bool        known;          ///< DOS64 has a quirk for it.
    } usb_quirk_statistic;

    /** The generator's counts of the lists' entries: for the tests. */
    typedef struct
    {
        unsigned entries;            ///< UNUSUAL_DEV and COMPLIANT_DEV entries.
        unsigned kept;               ///< Of them, those in the table.
        unsigned uas;                ///< Of those, the UAS list's.
        unsigned class_entries;      ///< USUAL_DEV entries, of the class itself, left out.
        unsigned skipped_init;       ///< Left out for a vendor-specific initialisation.
        unsigned skipped_subclass;   ///< For a vendor-specific subclass.
        unsigned skipped_transport;  ///< For a vendor-specific transport.
    } usb_quirk_counts;

    /** What a device needs. */
    typedef struct
    {
        uint32_t flags;               ///< USB_QUIRK_*.
        uint8_t  subclass, protocol;  ///< As in usb_quirk_entry.
    } usb_quirk;

    /**
     * Finds the quirks of a device by its vendor, product and bcdDevice: those of the first entry that covers it,
     * among all of them, or among the UAS list's alone when @p uas, for a device driven through UAS. False, with no
     * quirks, when no entry covers it.
     */
    bool usb_quirk_find(uint16_t vendor, uint16_t product, uint16_t release, bool uas, usb_quirk *quirk);

    /** Whether the device's UAS is set aside: an entry covering it, in either list, says so. */
    bool usb_quirk_no_uas(uint16_t vendor, uint16_t product, uint16_t release);

    /** The table's entries, and how many. */
    const usb_quirk_entry *usb_quirk_table(size_t *count);

#ifdef USB_QUIRK_STATISTICS
    /** The lists' quirk names, each with its entries, and the counts of the entries: built for the tests alone. */
    const usb_quirk_statistic *usb_quirk_statistics(size_t *count, usb_quirk_counts *counts);
#endif

    /** Writes the names of the quirks of @p flags into @p buffer, separated by commas: "none" when there are none. */
    void usb_quirk_names(uint32_t flags, char *buffer, size_t size);

    /** Whether a command from a program is answered without the device; then @p refused says if it was refused. */
    bool usb_quirk_answers(uint32_t flags, const uint8_t *cdb, uint8_t length, bool *refused);

    /**
     * Clears the FUA bit of a WRITE (10), (12) or (16) when the device does not honour it: true when it was set, and
     * SYNCHRONIZE CACHE is then to follow the write.
     */
    bool usb_quirk_clear_fua(uint32_t flags, uint8_t *cdb, uint8_t length);

    /** The count of blocks that READ CAPACITY's @p blocks means for the device. */
    uint64_t usb_quirk_capacity(uint32_t flags, uint64_t blocks);

    /** The bytes a READ or WRITE may move, from @p most, for blocks of @p block_size. */
    uint32_t usb_quirk_max_transfer(uint32_t flags, uint32_t most, uint32_t block_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_USB_QUIRKS_H
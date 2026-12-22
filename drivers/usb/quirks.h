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
 * turns into the table quirks.c searches. The lists name their quirks; DOS64's quirks, USB_QUIRK_* of lib/usb's
 * <usb/storage_quirks.h> with their names, their meanings and what the driver does for each, are DOS64's own, written
 * from the SCSI (SPC, SBC, MMC) and USB mass storage specifications and from what the lists' entries say of their
 * devices. What is here touches no device, and is tested on the host.
 */

#ifndef DOS64_DRIVERS_USB_QUIRKS_H
#define DOS64_DRIVERS_USB_QUIRKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <usb/storage_quirks.h>

#ifdef __cplusplus
extern "C"
{
#endif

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
        bool     user;                ///< The user's own quirks, from LOADER.INI, took the table's place or were added.
    } usb_quirk;

    /**
     * The user's own quirks, LOADER.INI's usb-storage.quirks= as usb_quirk_parse() read it (D346), which
     * usb_quirk_find() applies from now on: copied, @p count at most USB_QUIRK_USER_MAX.
     */
    void usb_quirk_set_user(const usb_quirk_user *entries, size_t count);

    /**
     * Finds the quirks of a device by its vendor, product and bcdDevice: those of the first entry that covers it,
     * among all of them, or among the UAS list's alone when @p uas, for a device driven through UAS; then the user's
     * first entry for the device takes their place, or is added to them. False, with no quirks, when no entry covers
     * it.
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
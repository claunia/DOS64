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
 * @file hwmatch.h
 * @brief The drivers' hardware, as their .hwids sections declare it (D175), matched to the machine's (D174): what
 * INSTALLHW and CONFIGURE offer.
 */

#ifndef DOS64_HWMATCH_H
#define DOS64_HWMATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/hwids.h>
#include <dos64/syscalls.h>

#define HW_DRIVERS  64
#define HW_MATCHES  2048
#define HW_HARDWARE 256
#define HW_DEVICES  64

#ifdef __cplusplus
extern "C"
{
#endif

    /// A driver's hardware, as its .hwids section declares it (D175).

    /** One entry of a driver's tables. */
    typedef struct
    {
        uint16_t kind;  ///< DOS64_HWIDS_*.

        union
        {
            dos64_pci_match pci;

            struct
            { uint16_t vendor, product; } usb;

            dos64_usb_class_match usb_class;
            char                  acpi[16];
        };
    } hw_match;

    /** Reads @p length bytes at @p offset of a driver's file into @p buffer: false when they are not all there. */
    typedef bool (*hw_reader)(void *context, uint32_t offset, void *buffer, uint32_t length);

    /**
     * Reads the hardware a driver's PE file declares into @p out, at most @p max entries, through @p read: their
     * number, 0 for a file that declares none or is not a PE image. Entries of zeros, which end tables, are left out.
     */
    unsigned hw_read_driver(hw_reader read, void *context, hw_match *out, unsigned max);

    /** Whether the entry @p match fits the PCI function, the USB device or the ACPI device. */
    bool hw_fits_pci(const hw_match *match, const dos64_pci_function *function);
    bool hw_fits_usb(const hw_match *match, const dos64_usb_device_info *device);
    bool hw_fits_acpi(const hw_match *match, const dos64_acpi_device_info *device);

    /// The drivers and the machine.

    /** A driver that declares hardware. */
    typedef struct
    {
        char     name[13];      ///< Its file's name, in capitals, as "HDA.SYS".
        unsigned first, count;  ///< Its entries in the catalog's matches.
        bool     usb;           ///< Every entry is a USB one: its device may just not be plugged in.
    } hw_driver;

    /** The drivers, their hardware, and the machine's hardware. */
    typedef struct
    {
        hw_driver drivers[HW_DRIVERS];
        unsigned  driver_count;
        hw_match  matches[HW_MATCHES];
        unsigned  match_count;

        dos64_pci_function     pci[HW_HARDWARE];
        unsigned               pci_count;
        dos64_usb_device_info  usb[HW_DEVICES];
        unsigned               usb_count;
        dos64_acpi_device_info acpi[HW_HARDWARE];
        unsigned               acpi_count;
    } hw_catalog;

    /** Adds the driver @p name, read through @p read, when it declares hardware: false when it declares none. */
    bool hw_catalog_add(hw_catalog *catalog, const char *name, hw_reader read, void *context);

    /** Describes the first hardware of the machine the driver @p driver fits into @p out: false when it fits none. */
    bool hw_catalog_fits(const hw_catalog *catalog, unsigned driver, char *out, size_t size);

    /** The driver called @p name, as "HDA.SYS" in any case: its index, or -1. */
    int hw_catalog_find(const hw_catalog *catalog, const char *name);

    /**
     * Fills @p catalog with the drivers, the .SYS files in @p directory that declare hardware, in their name's order,
     * and with the hardware the kernel lists. DOS64 only.
     */
    void hw_catalog_read(hw_catalog *catalog, const char *directory);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_HWMATCH_H */
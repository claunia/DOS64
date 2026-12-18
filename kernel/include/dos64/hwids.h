// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file hwids.h
 * @brief The hardware a loadable driver drives, as its .SYS declares it in its .hwids section (D175).
 *
 * INSTALLHW reads it from the file without loading the driver. Each DOS64_DRIVER_HWIDS() puts a record in the .hwids
 * section naming one of the driver's tables of IDs, which stays as the driver has it: a program finds the table from
 * the record's address, the image's base and its sections.
 */

#ifndef DOS64_HWIDS_H
#define DOS64_HWIDS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DOS64_HWIDS_MAGIC 0x53444948u  ///< "HIDS".

/// What a record's table holds.
#define DOS64_HWIDS_PCI       1  ///< Entries starting with a dos64_pci_match, as Linux's pci_device_id.
#define DOS64_HWIDS_USB_ID    2  ///< Entries starting with a USB vendor and product ID, two uint16_t.
#define DOS64_HWIDS_USB_CLASS 3  ///< dos64_usb_class_match entries: an interface's class, subclass and protocol.
#define DOS64_HWIDS_ACPI      4  ///< Entries of a _HID or _CID string, 16 characters with its zero.

#define DOS64_HWIDS_ANY 0xFFFFFFFFu  ///< A dos64_pci_match's ID that any matches.

    /** A record of the .hwids section. */
    typedef struct
    {
        uint32_t    magic;
        uint16_t    kind;        ///< DOS64_HWIDS_*.
        uint16_t    entry_size;  ///< Of each entry of the table.
        uint32_t    count;       ///< Entries; those of zeros, as tables end, match nothing.
        uint32_t    reserved;
        const void *table;
    } dos64_hwids;

    /** A PCI function a driver drives: its IDs, DOS64_HWIDS_ANY for any, and its class under the mask. */
    typedef struct
    {
        uint32_t vendor, device;
        uint32_t subvendor, subdevice;
        uint32_t class_code;  ///< Class, subclass and interface, as 0x040300.
        uint32_t class_mask;  ///< The bits of class_code that must match; 0 for any class.
    } dos64_pci_match;

    /** A USB interface a driver drives: its class, subclass and protocol. */
    typedef struct
    {
        uint8_t interface_class;
        uint8_t subclass;
        uint8_t protocol;
        uint8_t reserved;
    } dos64_usb_class_match;

/** Declares the table @p table, of DOS64_HWIDS_* @p kind, as hardware the driver drives (D175). */
#define DOS64_DRIVER_HWIDS(kind, table)                                                       \
    __attribute__((section(".hwids"), used)) static const dos64_hwids dos64_hwids_##table = { \
        DOS64_HWIDS_MAGIC, (kind), sizeof((table)[0]), sizeof(table) / sizeof((table)[0]), 0, (table)}

#ifdef __cplusplus
}
#endif

#endif  // DOS64_HWIDS_H
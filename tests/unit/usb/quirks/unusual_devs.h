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
 * @file unusual_devs.h
 * @brief A made-up list of unusual devices, in the form of Linux's, for the tests of tools/usb/mkquirks.py.
 *
 * The IDs are not real devices'. It has each form the generator reads: comments, strings with comment marks in them,
 * entries over several lines, conditional blocks, an included UAS list, quirk names it does not know, entries with a
 * vendor-specific initialisation, subclass or transport, and USUAL_DEV entries.
 */

// clang-format off

#if !defined(CONFIG_USB_STORAGE_SDDR09) && \
        !defined(CONFIG_USB_STORAGE_SDDR09_MODULE)
#define NO_SDDR09
#endif

/* A device of one bcdDevice, with two quirks. */
UNUSUAL_DEV(  0xF001, 0x0001, 0x0100, 0x0100,
        "Vendor /* not a comment */",
        "Product // nor this",
        USB_SC_DEVICE, USB_PR_DEVICE, NULL,
        US_FL_IGNORE_RESIDUE | US_FL_FIX_CAPACITY ),

// A range of releases, the subclass and transport forced, and a quirk DOS64 does not know.
UNUSUAL_DEV(  0xF001, 0x0002, 0x0000, 0x0199,
        "Vendor", "Old",
        USB_SC_SCSI, USB_PR_BULK, NULL,
        US_FL_SINGLE_LUN | US_FL_MADE_UP ),

UNUSUAL_DEV(  0xF001, 0x0002, 0x0200, 0x9999,
        "Vendor", "New",
        USB_SC_UFI, USB_PR_CBI, NULL, 0),

#ifdef NO_SDDR09
UNUSUAL_DEV(  0xF001, 0x0003, 0x0000, 0x9999,
        "Vendor", "Without its driver",
        USB_SC_8070, USB_PR_CB, NULL,
        US_FL_MAX_SECTORS_64 ),
#else
UNUSUAL_DEV(  0xF001, 0x0004, 0x0000, 0x9999,
        "Vendor", "With its driver",
        USB_SC_DEVICE, USB_PR_DEVICE, NULL, 0),
#endif

#ifdef CONFIG_USB_STORAGE_SOMETHING
UNUSUAL_DEV(  0xF001, 0x0005, 0x0000, 0x9999,
        "Vendor", "Not configured",
        USB_SC_DEVICE, USB_PR_DEVICE, NULL, 0),
#endif

/* Left out: a vendor's initialisation, subclass and transport. */
UNUSUAL_DEV(  0xF002, 0x0001, 0x0000, 0x9999,
        "Vendor", "Modem",
        USB_SC_DEVICE, USB_PR_DEVICE, vendor_modem_init,
        US_FL_IGNORE_DEVICE ),

UNUSUAL_DEV(  0xF002, 0x0002, 0x0000, 0x9999,
        "Vendor", "Bridge",
        USB_SC_MADE_UP, USB_PR_DEVICE, NULL, 0),

UNUSUAL_DEV(  0xF002, 0x0003, 0x0000, 0x9999,
        "Vendor", "Reader",
        USB_SC_DEVICE, USB_PR_MADE_UP, NULL, US_FL_GO_SLOW),

COMPLIANT_DEV(0xF003, 0x0001, 0x0000, 0x9999,
        "Vendor", "Compliant",
        USB_SC_DEVICE, USB_PR_DEVICE, NULL,
        US_FL_CAPACITY_OK ),

/* The device is in both lists: this entry comes first for Bulk-Only. */
UNUSUAL_DEV(  0xF004, 0x0001, 0x0000, 0x9999,
        "Vendor", "Both",
        USB_SC_DEVICE, USB_PR_DEVICE, NULL,
        US_FL_IGNORE_UAS | US_FL_NO_WP_DETECT ),

#if IS_ENABLED(CONFIG_USB_UAS)
#include "unusual_uas.h"
#endif

USUAL_DEV(USB_SC_SCSI, USB_PR_CB),
USUAL_DEV(USB_SC_SCSI, USB_PR_BULK),
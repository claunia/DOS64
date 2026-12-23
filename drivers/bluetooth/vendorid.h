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
 * @file vendorid.h
 * @brief The USB Bluetooth controllers that need their vendor's setup before they answer the standard commands, and
 * whether one already had it (D377). Touches no controller.
 *
 * The lists are FreeBSD's (ng_ubt_intel.c and ng_ubt_rtl.c, BSD-2-Clause), which keeps those controllers from its
 * driver until iwmbtfw or rtlbtfw has loaded their firmware.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_VENDORID_H
#define DOS64_DRIVERS_BLUETOOTH_VENDORID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Whose setup a controller needs. */
    typedef enum
    {
        BT_VENDOR_NONE,     ///< None: it answers the standard commands as it is.
        BT_VENDOR_INTEL,    ///< Intel's bootloader, which loads ibt-* firmware: BTINTEL.SYS.
        BT_VENDOR_REALTEK,  ///< Realtek's ROM, which takes rtl_bt's patches: BTRTL.SYS.
    } bt_vendor_kind;

#define BT_VENDOR_INTEL_READ_VERSION 0xFC05  ///< Intel Read Version; with a parameter of FFh, its TLVs.
#define BT_VENDOR_INTEL_TLV_IMAGE    0x1C    ///< The TLV of the image running: 1 the bootloader, 3 the firmware.

    /** The setup the controller of USB IDs @p vendor and @p product needs. */
    bt_vendor_kind bt_vendor_kind_of(uint16_t vendor, uint16_t product);

    /** The driver that sets up a controller of @p kind: "BTINTEL.SYS", "BTRTL.SYS", or NULL. */
    const char *bt_vendor_driver(bt_vendor_kind kind);

    /**
     * Whether an Intel controller runs its firmware, from Intel Read Version's return parameters with FFh, the status
     * first: 1 when it does, 0 when it is in its bootloader, -1 when the answer is neither. Older controllers answer
     * with the version of before the TLVs, whose firmware variant 23h is the firmware.
     */
    int bt_vendor_intel_operational(const uint8_t *reply, size_t length);

    /**
     * Whether a Realtek controller runs its ROM's code, which wants a patch, from Read Local Version Information's
     * return parameters, the status first: its LMP subversion is then the chip's ROM's, which the patch changes.
     */
    bool bt_vendor_realtek_rom(const uint8_t *reply, size_t length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_VENDORID_H
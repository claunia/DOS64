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
 * @file discover.h
 * @brief What DOS64 says of itself while it can be found (D387): its local name, class of device and extended inquiry
 * response over BR/EDR, its advertising and scan response over LE, built as the controller's commands take them.
 *
 * Written from the Bluetooth Core Specification 5.4: volume 4, part E, 7.3.11 (Write Local Name), 7.3.26 (Write Class
 * of Device), 7.3.56 (Write Extended Inquiry Response), 7.8.5 to 7.8.9 (LE's legacy advertising); volume 3, part C,
 * 8 and the Core Specification Supplement, part A (the data types: Flags, the local name, Appearance); the Assigned
 * Numbers (the class of device's major and minor classes, the appearance's categories). Pure, without the controller:
 * the kernel's visible.c sends what these build.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_DISCOVER_H
#define DOS64_DRIVERS_BLUETOOTH_DISCOVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define BT_DISCOVER_CLASS      0x000104  ///< The class of device: major class Computer, minor class desktop.
#define BT_DISCOVER_APPEARANCE 0x0080    ///< LE's appearance: a generic computer.

#define BT_LOCAL_NAME_SIZE   248  ///< Write Local Name's parameter: UTF-8, padded with NULs.
#define BT_EIR_SIZE          240  ///< An extended inquiry response's data.
#define BT_ADVERTISING_SIZE  31   ///< Legacy advertising's data, and a scan response's.
#define BT_ADVERTISING_PARAM 15   ///< LE Set Advertising Parameters' parameters.

/// The data types used (the Core Specification Supplement, part A, 1).
#define BT_AD_FLAGS         0x01
#define BT_AD_SHORT_NAME    0x08
#define BT_AD_COMPLETE_NAME 0x09
#define BT_AD_APPEARANCE    0x19

/// Flags' bits.
#define BT_AD_GENERAL_DISCOVERABLE 0x02
#define BT_AD_NO_BREDR             0x04

    /** Write Local Name's 248 bytes: @p name, cut whole characters at 248 bytes, padded with NULs. */
    void bt_discover_local_name(const char *name, uint8_t out[BT_LOCAL_NAME_SIZE]);

    /**
     * Write Extended Inquiry Response's data, the 240 bytes after its FEC_Required byte: the complete local name, or as
     * much of it as fits as a shortened one, padded with 0. Returns the significant part's length.
     */
    size_t bt_discover_eir(const char *name, uint8_t out[BT_EIR_SIZE]);

    /**
     * Legacy advertising's data: Flags (general discoverable, and BR/EDR not supported unless @p bredr), the
     * appearance, and the local name, complete when it fits, else shortened. Returns its length, at most 31; the rest
     * of @p out is 0, as LE Set Advertising Data sends 31 bytes whatever the length.
     */
    size_t bt_discover_advertising(const char *name, bool bredr, uint8_t out[BT_ADVERTISING_SIZE]);

    /** The scan response's data: the local name, complete when it fits in 31 bytes, else shortened. As above. */
    size_t bt_discover_scan_response(const char *name, uint8_t out[BT_ADVERTISING_SIZE]);

    /**
     * LE Set Advertising Parameters': connectable undirected advertising (ADV_IND) every 100 to 150 ms, from the public
     * address, on the three channels, any device allowed to scan and connect.
     */
    void bt_discover_advertising_parameters(uint8_t out[BT_ADVERTISING_PARAM]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_DISCOVER_H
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
 * @file reconnect.h
 * @brief How paired devices come back by themselves (D376): the decisions, pure, that listen.c carries out with a
 * controller.
 *
 * A BR/EDR device paired calls DOS64 back (a keyboard or a mouse switched on, a DualSense's PS button): the controller
 * listens with page scan while it has such a bond, and answers only those devices. An LE device paired advertises: the
 * controller scans passively while it has such a bond, and connects to a device it hears that advertises as
 * connectable and is one of them, by its address, its identity address or the resolvable private address its IRK
 * resolves. A device that does not answer is tried again later, each time later, up to a minute.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_RECONNECT_H
#define DOS64_DRIVERS_BLUETOOTH_RECONNECT_H

#include <stdbool.h>
#include <stdint.h>

#include "keys.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// Write Scan Enable's values (volume 4, part E, 7.3.18).
#define BT_SCAN_NONE    0x00
#define BT_SCAN_INQUIRY 0x01
#define BT_SCAN_PAGE    0x02

#define BT_RETRY_FIRST_MS 2000   ///< The wait after a first failure, doubled after each.
#define BT_RETRY_MAX_MS   60000  ///< The longest wait.

    /** What Write Scan Enable is to be for controller @p controller: page scan while it has a BR/EDR bond. */
    uint8_t bt_reconnect_scan_enable(const bt_bond *bonds, int count, const uint8_t controller[6]);

    /** Whether a BR/EDR device that calls controller @p controller is answered: it is paired, with a link key. */
    bool bt_reconnect_accept(const bt_bond *bonds, int count, const uint8_t controller[6], const uint8_t address[6]);

    /** Whether controller @p controller is to scan for paired LE devices: it has an LE bond with an LTK. */
    bool bt_reconnect_le_wanted(const bt_bond *bonds, int count, const uint8_t controller[6]);

    /**
     * The LE bond (with an LTK) of controller @p controller a device heard advertising is: by its address, its identity
     * address, or, for a resolvable private address, the IRK that resolves it. Its index, or -1.
     */
    int bt_reconnect_advertiser(const bt_bond *bonds, int count, const uint8_t controller[6], const uint8_t address[6],
                                bool random);

    /**
     * The role DOS64 asks for as it answers a BR/EDR device: the peripheral, as the device calls, unless the
     * controller has another connection already and can switch roles, so that it stays the central of one piconet
     * rather than the peripheral of several. HCI_ROLE_*.
     */
    uint8_t bt_reconnect_role(bool role_switch, int other_links);

    /** A device's attempts: how many failed in a row, and when the next may be. */
    typedef struct
    {
        uint8_t  failures;
        uint64_t not_before;  ///< Milliseconds, the caller's clock.
    } bt_retry;

    /** Whether an attempt may be made at @p now. */
    bool bt_retry_allowed(const bt_retry *r, uint64_t now);

    /** An attempt failed at @p now: the next waits twice as long as the one before, from BT_RETRY_FIRST_MS. */
    void bt_retry_failed(bt_retry *r, uint64_t now);

    /** An attempt worked: the next may be at once. */
    void bt_retry_reset(bt_retry *r);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_RECONNECT_H
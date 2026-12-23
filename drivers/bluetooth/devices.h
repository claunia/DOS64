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
 * @file devices.h
 * @brief The devices a Bluetooth controller heard: one entry an address, what each inquiry result and advertising
 * report told added to it, and what each device is (D359). Touches no controller.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_DEVICES_H
#define DOS64_DRIVERS_BLUETOOTH_DEVICES_H

#include <dos64/syscalls.h>

#include "hci.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define BT_DEVICES DOS64_BLUETOOTH_DEVICES_MAX

    /** A device heard. */
    typedef struct
    {
        uint8_t  address[6];  ///< As HCI sends it, its least significant byte first.
        bool     random;      ///< An LE random address: a device of its own, even when it matches a public one.
        bool     name_asked;  ///< A remote name request went to it.
        uint8_t  kind;        ///< DOS64_BLUETOOTH_KIND_*.
        int8_t   rssi;        ///< DOS64_BLUETOOTH_NO_SIGNAL when none was told.
        uint16_t flags;       ///< DOS64_BLUETOOTH_DEVICE_*.
        uint8_t  page_scan_repetition_mode;
        bool     page_known;    ///< The repetition mode and the clock offset were told, by an inquiry.
        uint16_t clock_offset;  ///< As the inquiry result gave it.
        uint16_t appearance;
        uint32_t device_class;
        uint64_t heard;        ///< When it was last heard, in the caller's milliseconds.
        uint64_t connectable;  ///< When it last advertised that it takes connections.
        char     name[BT_NAME_MAX + 1];
    } bt_device;

    typedef struct
    {
        bt_device devices[BT_DEVICES];
        int       count;
    } bt_table;

    /** What a device is, from its appearance, when it told one, or its class of device. */
    uint8_t bt_kind(uint32_t device_class, bool has_class, uint16_t appearance, bool has_appearance);

    /** The entry of an address: its index, or -1. */
    int bt_table_find(const bt_table *table, const uint8_t address[6], bool random);

    /**
     * Adds what a device sent to its entry, making it one, in place of the one heard longest ago when the table is
     * full: its index.
     */
    int bt_table_add(bt_table *table, const bt_heard *heard, uint64_t now);

    /** Sets the name a remote name request gave, which is whole. */
    void bt_table_set_name(bt_table *table, int index, const char *name);

    /** The entries' indexes, the strongest signal first, those without a signal last: their count. */
    int bt_table_order(const bt_table *table, int order[BT_DEVICES]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_DEVICES_H
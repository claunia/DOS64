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
 * @file words.h
 * @brief BLUETOOTH's words and lists, which its command line and its full-screen view share: controllers' and
 * devices' details in words, addresses written and read, and the lists of devices heard and paired.
 *
 * Nothing here calls the system, so the host's tests build it as it is.
 */

#ifndef DOS64_BLUETOOTH_WORDS_H
#define DOS64_BLUETOOTH_WORDS_H

#include <dos64/syscalls.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The characters of an address written as BLUETOOTH writes it, 00:11:22:33:44:55, with its NUL.
#define BT_ADDRESS_TEXT 18

/// Devices a controller lists at most: those it heard, then those paired with it that it did not hear.
#define BT_LIST_MAX (DOS64_BLUETOOTH_DEVICES_MAX + DOS64_BLUETOOTH_PAIRED_MAX)

    /** The Core Specification's version of an HCI or LMP version number: "4.0" for 6; "?" past those known. */
    const char *bt_version_name(uint8_t version);

    /** The maker of a Bluetooth SIG company identifier, for the controllers' makers; NULL for one not known. */
    const char *bt_manufacturer_name(uint16_t id);

    /** A controller's state: Off, Starting, On or Failed. */
    const char *bt_state_name(uint8_t state);

    /** A device's kind in a word: Phone, Headset...; "-" for one not told. */
    const char *bt_kind_name(uint8_t kind);

    /** The kinds of Bluetooth a device was heard on: BR/EDR, LE, "BR/EDR, LE", or "LE random". */
    const char *bt_type_name(uint16_t flags);

    /** A paired device's state: Not connected, Connected, or Connected, encrypted. */
    const char *bt_connection_name(uint16_t flags);

    /** Why a pairing failed, in words that follow "Pairing failed: ". */
    const char *bt_failure_text(uint8_t failure);

    /** Writes @p address into @p text as 00:11:22:33:44:55. */
    void bt_address_text(const uint8_t address[6], char text[BT_ADDRESS_TEXT]);

    /** Reads an address written 00:11:22:33:44:55, or with dashes: false when it is not one. */
    bool bt_parse_address(const char *text, uint8_t address[6]);

    /** A device's signal: "-52 dBm", or "-" when none was told. */
    void bt_signal_text(int8_t signal, char *text, size_t size);

    /** A device's battery level as a list shows it, "75%", or "-" when it told none. */
    void bt_battery_text(const dos64_bluetooth_device *device, char *text, size_t size);

    /** Which devices a list shows. */
    typedef enum
    {
        BT_HEARD,   ///< Those the controller heard, the strongest first.
        BT_PAIRED,  ///< Those paired with it, heard or not.
    } bt_which;

    /**
     * Picks the devices of @p which out of the controller's list, @p total of them: their indexes in @p devices, in
     * the list's order, into @p items. Returns how many.
     */
    unsigned bt_pick(const dos64_bluetooth_device *devices, unsigned total, bt_which which, unsigned *items);

    /** The row of @p items, @p count of them, whose device has @p address: -1 when none has. */
    int bt_find(const dos64_bluetooth_device *devices, const unsigned *items, unsigned count, const uint8_t address[6]);

    /**
     * The item of a key bar that column @p column falls on: the bar starts in column @p start and its items, each such
     * as "F1=Help", are two spaces apart. -1 when the column is on none.
     */
    int bt_bar_item(const char *const *items, unsigned count, int start, int column);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_BLUETOOTH_WORDS_H
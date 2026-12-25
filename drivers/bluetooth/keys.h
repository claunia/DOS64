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
 * @file keys.h
 * @brief The paired devices' keys (D358, D371): \DOS64\BLUETOOTH.INI read from and written to a buffer, and LE's
 * resolvable private addresses resolved with the IRKs kept.
 *
 * The file's I/O is the caller's. A section a device, named by its address, with the address of the controller that
 * paired it: keys belong to that pair, so a device paired with two controllers has two sections of the same name.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_KEYS_H
#define DOS64_DRIVERS_BLUETOOTH_KEYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hci.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define BT_BONDS_MAX 64  ///< Paired devices kept, every controller's together.

/// The keys a bond holds.
#define BT_BOND_LINK_KEY 0x01  ///< BR/EDR's link key and its type.
#define BT_BOND_LTK      0x02  ///< LE's long-term key, with its EDIV, Rand and size.
#define BT_BOND_IRK      0x04  ///< LE's identity resolving key.
#define BT_BOND_IDENTITY 0x08  ///< LE's identity address.

/// Flags of a bond's LTK.
#define BT_LTK_AUTHENTICATED 0x01  ///< Paired with MITM protection: not Just Works.
#define BT_LTK_SECURE        0x02  ///< From LE Secure Connections.
#define BT_LTK_PERIPHERAL    0x04  ///< Legacy pairing's LTK DOS64 gave as the peripheral: used only as the peripheral.

    /** A paired device. Addresses are kept as HCI sends them, their least significant byte first. */
    typedef struct
    {
        uint8_t  address[6];
        bool     random;         ///< An LE random address (a static one: a resolvable one is never kept).
        uint8_t  controller[6];  ///< The controller that paired it.
        char     name[BT_NAME_MAX + 1];
        uint8_t  kind;           ///< DOS64_BLUETOOTH_KIND_*.
        uint8_t  keys;           ///< BT_BOND_*: which of the following are known.
        uint8_t  link_key[16];   ///< As HCI's Link Key Notification gives it.
        uint8_t  link_key_type;  ///< HCI's link key type: 4 and 5 P-192, 7 and 8 P-256, the odd ones unauthenticated.
        uint8_t  ltk[16];
        uint16_t ediv;
        uint8_t  rand[8];
        uint8_t  key_size;   ///< The LTK's size in bytes, 7 to 16.
        uint8_t  ltk_flags;  ///< BT_LTK_*.
        uint8_t  irk[16];
        uint8_t  identity[6];
        bool     identity_random;  ///< A static random identity address.
        bool     has_battery;      ///< The device told its battery's level since DOS64 started: not in the file.
        uint8_t  battery;          ///< That level, 0 to 100 %.
    } bt_bond;

    /**
     * Reads BLUETOOTH.INI's @p length bytes into @p bonds, at most @p max of them: their count. Lines end with CR LF
     * or LF; comments start with ';' or '#'; names and values are trimmed, names compared without case. A section
     * whose name or Controller is not an address is dropped, and so is a key whose value is not one; unknown names
     * are passed over.
     */
    int bt_keys_parse(const char *text, size_t length, bt_bond *bonds, int max);

    /**
     * Writes @p count bonds as BLUETOOTH.INI, lines ending with CR LF, into @p out: the length the whole file needs,
     * of which at most @p size bytes are written; more than @p size means it was cut. No NUL is written.
     */
    size_t bt_keys_write(const bt_bond *bonds, int count, char *out, size_t size);

    /** The bond of @p address with @p controller, or with any controller when @p controller is NULL: its index, or -1.
     */
    int bt_keys_find(const bt_bond *bonds, int count, const uint8_t *controller, const uint8_t address[6]);

    /** Whether an LE random address is a resolvable private one: its two most significant bits 01. */
    bool bt_address_resolvable(const uint8_t address[6]);

    /**
     * The bond with @p controller whose IRK resolves the resolvable private address @p address (its hash, the 24
     * least significant bits, is ah(IRK, prand), prand the 24 most significant): its index, or -1.
     */
    int bt_keys_resolve(const bt_bond *bonds, int count, const uint8_t *controller, const uint8_t address[6]);

    /** The name BLUETOOTH.INI gives a kind, DOS64_BLUETOOTH_KIND_*. */
    const char *bt_kind_name(uint8_t kind);

#ifdef __cplusplus
}
#endif

#endif
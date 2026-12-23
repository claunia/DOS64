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
 * @file hidhost.h
 * @brief The Bluetooth layer's HID host (D376), as its other files see it: keyboards, mice and gamepads over BR/EDR's
 * HID profile and LE's HID over GATT, fed to the kernel's keyboard, mouse and joysticks.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_HIDHOST_H
#define DOS64_DRIVERS_BLUETOOTH_HIDHOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Takes HID's channels (PSMs 11h and 13h) and LE's ATT channel. */
void bt_hid_init(void);

/** A connection was encrypted: a HID device's record or services are read from now on. From deferred work. */
void bt_hid_secured(uint32_t link);

/** A connection went: its devices are taken away, their keys and buttons up. From deferred work. */
void bt_hid_link_down(uint32_t link);

/** Whether the HID host uses a connection: a device's record or services are being read, or it is in use. */
bool bt_hid_holds(uint32_t link);

/**
 * ATT for another client of the LE connections, a loadable driver's (D386): the ATT channel is the HID host's, which
 * answers the device's requests to DOS64's GATT server and runs HID over GATT's set-up on it; once that is done (or
 * found no HID service), the responses it does not wait for go to @p tap, and so do every notification and indication,
 * which the HID host confirms. NULL to stop.
 */
void bt_hid_att_tap(void (*tap)(uint32_t link, const uint8_t *pdu, size_t length));

/**
 * The ATT_MTU another client may use on an LE connection: 0 while the HID host still uses ATT on it (the link not
 * encrypted yet, HID over GATT being set up, a request of its own waiting), the default 23 when it has no session for
 * it.
 */
int bt_hid_att_mtu(uint32_t link);

#endif  // DOS64_DRIVERS_BLUETOOTH_HIDHOST_H
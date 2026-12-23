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
 * @file visible.h
 * @brief DOS64 being found (D387), as the layer's other files ask of it: whether a controller is visible, whether a
 * user answers the pairings devices start, and what a device that called said it is.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_VISIBLE_H
#define DOS64_DRIVERS_BLUETOOTH_VISIBLE_H

#include <stdbool.h>
#include <stdint.h>

#include "controller.h"

/// HCI commands of being found and of the peripheral's pairing, which hci.h does not have.
#define HCI_WRITE_EXTENDED_INQUIRY_RESPONSE HCI_OPCODE(0x03, 0x0052)
#define HCI_LE_SET_ADVERTISING_PARAMETERS   HCI_OPCODE(0x08, 0x0006)
#define HCI_LE_SET_ADVERTISING_DATA         HCI_OPCODE(0x08, 0x0008)
#define HCI_LE_SET_SCAN_RESPONSE_DATA       HCI_OPCODE(0x08, 0x0009)
#define HCI_LE_SET_ADVERTISING_ENABLE       HCI_OPCODE(0x08, 0x000A)
#define HCI_LE_LTK_REQUEST_REPLY            HCI_OPCODE(0x08, 0x001A)

/** Whether controller @p c is visible now: discoverable, and devices that are not paired are answered. */
bool bt_visible(const controller *c);

/** Whether a pairing a device starts with @p c is shown to a user, who answers: visible, and a program polls. */
bool bt_visible_user(const controller *c);

/** A device that is not paired called while @p c is visible: its class of device kept, for its kind. */
void bt_visible_called(const controller *c, const uint8_t address[6], uint32_t device_class);

/** The kind of a device that called while visible, from its class of device: DOS64_BLUETOOTH_KIND_UNKNOWN if none. */
uint8_t bt_visible_kind(const controller *c, const uint8_t address[6]);

/** The controller was reset, as it starts or is turned off: no longer visible. The controller held. */
void bt_visible_reset(controller *c);

/** Registers DOS64_SYS_BLUETOOTH_VISIBLE and DOS64_SYS_BLUETOOTH_VISIBLE_TIME. */
void bt_visible_init(void);

#endif  // DOS64_DRIVERS_BLUETOOTH_VISIBLE_H
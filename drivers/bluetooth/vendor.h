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
 * @file vendor.h
 * @brief Bluetooth controllers' vendor setups (D377): the drivers' setups registered, a controller that needs one left
 * alone until it has run, and the HCI access a setup has.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_VENDOR_H
#define DOS64_DRIVERS_BLUETOOTH_VENDOR_H

#include "controller.h"

/**
 * Whether the layer may start @p c now: true when it needs no vendor's setup, or has had it. Otherwise it queues the
 * setup registered for it, or logs which driver it waits for, and the layer leaves it alone. As the controller
 * starts, the caller having marked it busy.
 */
bool bt_vendor_ready(controller *c);

/**
 * Takes a packet the controller sent while its setup runs, from the transport's interrupt: true when it was the
 * setup's, which the layer then leaves.
 */
bool bt_vendor_receive(int slot, uint8_t type, const uint8_t *packet, size_t length);

/** bluetooth.c's: starts controller @p c again, from deferred work, once its setup has run. */
void bt_controller_start(controller *c);

#endif  // DOS64_DRIVERS_BLUETOOTH_VENDOR_H
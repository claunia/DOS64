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
 * @file sco.h
 * @brief The synchronous links' hooks in the layer's connections (D383): what connection.c hands sco.c.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_SCO_H
#define DOS64_DRIVERS_BLUETOOTH_SCO_H

#include "controller.h"

/// The bit a synchronous link's number has, so that the commands queued for it are told apart from a connection's.
#define BT_SCO_ID 0x80000000u

/** Whether an event is a synchronous link's: Synchronous Connection Complete or Changed. From the interrupt. */
bool bt_sco_wants(const uint8_t *event, size_t length);

/** A synchronous link's event, from deferred work. */
void bt_sco_event(controller *c, const uint8_t *event, size_t length);

/** A Disconnection Complete of @p handle: true when it was a synchronous link's. From deferred work. */
bool bt_sco_disconnected(controller *c, uint16_t handle, uint8_t reason);

/** A Connection Request of a synchronous link: true when it was one, answered. From deferred work. */
bool bt_sco_request(controller *c, const uint8_t address[6], uint8_t link_type);

/** A command queued for a synchronous link (@p id) failed with @p status, or had no answer (-1, -2). */
void bt_sco_command_failed(controller *c, uint16_t opcode, uint32_t id, int status);

/** A BR/EDR connection went: its synchronous links with it. */
void bt_sco_link_down(uint32_t acl);

/** Every synchronous link of the controller dropped, as it is reset, turned off or unplugged. */
void bt_sco_reset(controller *c);

/** A SCO packet the controller sent, from the transport's interrupt. */
void bt_sco_receive(controller *c, const uint8_t *packet, size_t length);

#endif  // DOS64_DRIVERS_BLUETOOTH_SCO_H
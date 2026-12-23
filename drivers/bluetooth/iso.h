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
 * @file iso.h
 * @brief LE's isochronous channels in the kernel's Bluetooth layer (D386): a controller's ISO buffers and features,
 * the CISes its clients set up, and their ISO data both ways.
 *
 * The kernel does not set a CIG up itself: a loadable driver (BTAUDIO.SYS, for LE Audio) sends the commands of
 * isochronous channels through bt_iso_command(), whose results the kernel watches to learn the CISes' handles, so that
 * their ISO data, which comes on the bulk endpoints with the ACL data, is told apart and handed to the client that set
 * them up, with their events and their end. ISO data sent goes in the controller's ISO buffers, which Number of
 * Completed Packets gives back as it does ACL's.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_ISO_H
#define DOS64_DRIVERS_BLUETOOTH_ISO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controller.h"

/// LE's feature bits (volume 6, part B, 4.6).
#define BT_LE_FEATURE_CIS_CENTRAL    28
#define BT_LE_FEATURE_CIS_PERIPHERAL 29
#define BT_LE_FEATURE_ISO_HOST       32

/** A controller's LE side, as bt_iso_info() describes it. */
typedef struct
{
    uint8_t  features[8];
    uint16_t iso_mtu, iso_packets;
    bool     iso_host;
} bt_iso_controller;

/** Reads LE's features and ISO buffers, and takes isochronous channels, as the controller starts: it is held. */
void bt_iso_start(controller *c);

/** Forgets the CISes and the ISO data of a controller reset or gone: from deferred work. */
void bt_iso_reset(controller *c);

/** The interrupt's: true when @p packet, from the bulk endpoint, is a CIS's ISO data, which it then takes. */
bool bt_iso_receive(controller *c, const uint8_t *packet, size_t length);

/** The interrupt's: a CIS's packets completed, true when @p handle is a CIS's. */
bool bt_iso_completed(controller *c, uint16_t handle, uint16_t count);

/** Whether an LE Meta event is one of the isochronous channels', for deferred work. */
bool bt_iso_wants(const uint8_t *event, size_t length);

/** Deferred work: an LE Meta event of the isochronous channels, handed to the client of its CIS. */
void bt_iso_event(controller *c, const uint8_t *event, size_t length);

/** Deferred work: a Disconnection Complete of no ACL connection: true when it was a CIS's, which ends. */
bool bt_iso_disconnected(controller *c, const uint8_t *event, size_t length, uint16_t handle);

/** Sends the ISO data queued, from the connections' sending work, which holds the transport. */
void bt_iso_pump(controller *c);

/** Whether ISO data waits that the controller's buffers can take now. */
bool bt_iso_pending(controller *c);

/**
 * Queues a command of the isochronous channels for client @p owner, its result told with @p tag: 0, or -DOS64_E_*:
 * not one of those commands (invalid parameter), the queue full (would block).
 */
int bt_iso_command(controller *c, int owner, uint16_t opcode, const uint8_t *parameters, uint8_t length, uint32_t tag);

/** Queues an SDU on a CIS: 0, or -DOS64_E_*: no such CIS (not connected), the queue full (would block), too long. */
int bt_iso_send(controller *c, uint16_t handle, uint16_t sequence, const uint8_t *sdu, size_t length);

/** A controller's LE features and ISO buffers. */
void bt_iso_info(const controller *c, bt_iso_controller *out);

/** A client gone: its CISes are no one's. */
void bt_iso_forget_owner(int owner);

// export.c's, for iso.c: what goes to the clients. @p owner -1 for every client.

/** Whether a loadable driver's client holds a connection, so that it is not let go as unused (listen.c). */
bool bt_export_holds(uint32_t link);

void bt_export_iso_command(int owner, uint32_t tag, int status, const uint8_t *reply, size_t length);
void bt_export_iso_event(int owner, int controller, const uint8_t *event, size_t length);
void bt_export_iso_data(int owner, int controller, uint16_t handle, uint16_t sequence, uint8_t status,
                        const uint8_t *sdu, size_t length);

#endif  // DOS64_DRIVERS_BLUETOOTH_ISO_H
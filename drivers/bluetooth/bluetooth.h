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
 * @file bluetooth.h
 * @brief The kernel's Bluetooth layer, as its transports and the kernel's start-up see it (D358, D359).
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BLUETOOTH_H
#define DOS64_DRIVERS_BLUETOOTH_BLUETOOTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** A controller's transport: what it is, and how a packet goes to it. */
typedef struct
{
    const char *name;  ///< The device's, as the log names it: "xhci0:3". Copied.
    uint16_t    vendor, product;
    void       *context;

    /**
     * Sends a packet, HCI_COMMAND_PACKET or HCI_ACL_PACKET, without its type's byte, waiting until it is sent: 0, or
     * -1 when it could not be. Called from system calls and deferred work, never from an interrupt.
     */
    int (*send)(void *context, uint8_t type, const uint8_t *packet, size_t length);
} bt_transport;

/** Adds a controller, which the layer then starts from deferred work: its slot, or -1 when there is no room. */
int bt_controller_add(const bt_transport *transport);

/** Takes a controller away, as it is unplugged: the layer calls its transport no more once this returns. */
void bt_controller_remove(int slot);

/**
 * Hands the layer a whole packet the controller sent, HCI_EVENT_PACKET or HCI_ACL_PACKET, without its type's byte. From
 * the transport's interrupt: the layer copies what it keeps.
 */
void bt_receive(int slot, uint8_t type, const uint8_t *packet, size_t length);

/** Registers the Bluetooth system calls. */
void bluetooth_syscalls_init(void);

#endif  // DOS64_DRIVERS_BLUETOOTH_BLUETOOTH_H
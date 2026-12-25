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
 * @file port.h
 * @brief VIOCON.SYS's ports: their device names, their receive rings and the control messages (D401).
 *
 * What does not touch the hardware, so that the host's unit tests compile it: the name each port's character device
 * gets, the ring a port's received bytes wait in until a program reads them, and the control messages of virtio's
 * console device (virtio 1.x, 5.3.6.2).
 */

#ifndef DOS64_DRIVERS_SERIAL_VIOCON_PORT_H
#define DOS64_DRIVERS_SERIAL_VIOCON_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// The control messages' events (virtio 1.x, 5.3.6.2).
#define VIOCON_DEVICE_READY 0
#define VIOCON_PORT_ADD     1
#define VIOCON_PORT_REMOVE  2
#define VIOCON_PORT_READY   3
#define VIOCON_CONSOLE_PORT 4
#define VIOCON_RESIZE       5
#define VIOCON_PORT_OPEN    6
#define VIOCON_PORT_NAME    7

#define VIOCON_CONTROL_SIZE 8   ///< struct virtio_console_control: le32 id, le16 event, le16 value.
#define VIOCON_NAME_MAX     64  ///< A port's name, as the host gives it, kept at most.

/// The port name of QEMU's guest agent, which libvirt and Proxmox give it, and the device it becomes.
#define VIOCON_AGENT_PORT   "org.qemu.guest_agent.0"
#define VIOCON_AGENT_DEVICE "QEMUGA$"

/** A control message, read from or for the device. */
typedef struct
{
    uint32_t    id;
    uint16_t    event;
    uint16_t    value;
    const char *name;  ///< PORT_NAME's name, after the message; not ended by a zero.
    size_t      name_length;
} viocon_control;

/** Reads a control message the device sent: false when it is shorter than one. */
bool viocon_control_parse(const uint8_t *buffer, size_t length, viocon_control *message);

/** Writes a control message for the device in @p buffer, VIOCON_CONTROL_SIZE bytes. */
void viocon_control_make(uint8_t *buffer, uint32_t id, uint16_t event, uint16_t value);

/**
 * The name of port @p id's character device, at most 8 characters and a zero, in @p device: QEMUGA$ for the guest
 * agent's port, else VCOM and the port's number, VCOM0 to VCOM99. False when @p id has no name.
 */
bool viocon_device_name(uint32_t id, const char *name, size_t name_length, char device[9]);

/** A port's received bytes, in a ring of a power of two. */
typedef struct
{
    uint8_t *data;
    size_t   size;
    size_t   head, tail;  ///< Written at head, read at tail; both only grow.
} viocon_ring;

void   viocon_ring_init(viocon_ring *ring, uint8_t *data, size_t size);
size_t viocon_ring_count(const viocon_ring *ring);
size_t viocon_ring_room(const viocon_ring *ring);

/** Puts @p length bytes in, only when they all fit: false when they do not. */
bool viocon_ring_put(viocon_ring *ring, const uint8_t *data, size_t length);

/** Takes up to @p length bytes out: how many. */
size_t viocon_ring_get(viocon_ring *ring, uint8_t *data, size_t length);

#endif  // DOS64_DRIVERS_SERIAL_VIOCON_PORT_H
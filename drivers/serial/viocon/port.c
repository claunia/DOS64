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
 * @file port.c
 * @brief VIOCON.SYS's ports: their device names, their receive rings and the control messages (D401).
 */

#include <string.h>

#include "port.h"

bool viocon_control_parse(const uint8_t *buffer, size_t length, viocon_control *message)
{
    if(length < VIOCON_CONTROL_SIZE) return false;

    message->id =
        (uint32_t)buffer[0] | (uint32_t)buffer[1] << 8 | (uint32_t)buffer[2] << 16 | (uint32_t)buffer[3] << 24;
    message->event = (uint16_t)(buffer[4] | buffer[5] << 8);
    message->value = (uint16_t)(buffer[6] | buffer[7] << 8);
    message->name  = (const char *)buffer + VIOCON_CONTROL_SIZE;

    // The name ends at its zero, or at the end of the buffer.
    size_t n = 0;

    while(VIOCON_CONTROL_SIZE + n < length && message->name[n]) n++;

    message->name_length = n;
    return true;
}

void viocon_control_make(uint8_t *buffer, uint32_t id, uint16_t event, uint16_t value)
{
    buffer[0] = (uint8_t)id;
    buffer[1] = (uint8_t)(id >> 8);
    buffer[2] = (uint8_t)(id >> 16);
    buffer[3] = (uint8_t)(id >> 24);
    buffer[4] = (uint8_t)event;
    buffer[5] = (uint8_t)(event >> 8);
    buffer[6] = (uint8_t)value;
    buffer[7] = (uint8_t)(value >> 8);
}

bool viocon_device_name(uint32_t id, const char *name, size_t name_length, char device[9])
{
    size_t agent = sizeof(VIOCON_AGENT_PORT) - 1;

    bool same = name && name_length == agent;

    for(size_t i = 0; same && i < agent; i++) same = name[i] == VIOCON_AGENT_PORT[i];

    if(same)
    {
        memcpy(device, VIOCON_AGENT_DEVICE, sizeof(VIOCON_AGENT_DEVICE));
        return true;
    }

    if(id > 99) return false;

    size_t at = 0;

    memcpy(device, "VCOM", 4);
    at = 4;

    if(id >= 10) device[at++] = (char)('0' + id / 10);

    device[at++] = (char)('0' + id % 10);
    device[at]   = '\0';
    return true;
}

void viocon_ring_init(viocon_ring *ring, uint8_t *data, size_t size)
{
    ring->data = data;
    ring->size = size;
    ring->head = 0;
    ring->tail = 0;
}

size_t viocon_ring_count(const viocon_ring *ring) { return ring->head - ring->tail; }

size_t viocon_ring_room(const viocon_ring *ring) { return ring->size - viocon_ring_count(ring); }

bool viocon_ring_put(viocon_ring *ring, const uint8_t *data, size_t length)
{
    if(length > viocon_ring_room(ring)) return false;

    for(size_t i = 0; i < length; i++) ring->data[(ring->head + i) & (ring->size - 1)] = data[i];

    ring->head += length;
    return true;
}

size_t viocon_ring_get(viocon_ring *ring, uint8_t *data, size_t length)
{
    size_t n = viocon_ring_count(ring);

    if(n > length) n = length;

    for(size_t i = 0; i < n; i++) data[i] = ring->data[(ring->tail + i) & (ring->size - 1)];

    ring->tail += n;
    return n;
}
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
 * @file ps2_packet.c
 * @brief Decoding the packets of PS/2 mice.
 */

#include "dev/ps2_packet.h"
#include "dev/mouse_state.h"

#define FIRST_ALWAYS_SET 0x08
#define X_SIGN           0x10
#define Y_SIGN           0x20
#define X_OVERFLOW       0x40
#define Y_OVERFLOW       0x80

void mouse_ps2_init(mouse_ps2 *decoder, uint8_t id)
{
    decoder->id      = id;
    decoder->size    = id == MOUSE_PS2_INTELLIMOUSE || id == MOUSE_PS2_EXPLORER ? 4 : 3;
    decoder->count   = 0;
    decoder->last    = 0;
    decoder->dropped = 0;
}

bool mouse_ps2_byte(mouse_ps2 *decoder, uint8_t byte, uint64_t now, mouse_packet *packet)
{
    // A packet's bytes come together: a long wait in the middle of one means a byte was lost.
    if(decoder->count && now - decoder->last > MOUSE_PS2_GAP)
    {
        decoder->dropped += decoder->count;
        decoder->count = 0;
    }

    decoder->last = now;

    if(decoder->count == 0 && !(byte & FIRST_ALWAYS_SET))
    {
        decoder->dropped++;
        return false;
    }

    decoder->bytes[decoder->count++] = byte;

    if(decoder->count < decoder->size) return false;

    decoder->count = 0;

    const uint8_t *b     = decoder->bytes;
    uint8_t        first = b[0];

    packet->buttons = first & (MOUSE_LEFT | MOUSE_RIGHT | MOUSE_MIDDLE);
    packet->dx      = first & X_OVERFLOW ? 0 : (int32_t)b[1] - (first & X_SIGN ? 256 : 0);
    packet->dy      = first & Y_OVERFLOW ? 0 : -((int32_t)b[2] - (first & Y_SIGN ? 256 : 0));  // The mouse counts up.
    packet->dz      = 0;

    if(decoder->id == MOUSE_PS2_INTELLIMOUSE)
        packet->dz = (int8_t)b[3];
    else if(decoder->id == MOUSE_PS2_EXPLORER)
    {
        packet->dz = (int32_t)(b[3] & 0x0F) - (b[3] & 0x08 ? 16 : 0);

        if(b[3] & 0x10) packet->buttons |= MOUSE_BUTTON4;
        if(b[3] & 0x20) packet->buttons |= MOUSE_BUTTON5;
    }

    return true;
}
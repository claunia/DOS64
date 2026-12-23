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
 * @file avrcp.c
 * @brief AVRCP's absolute volume for BTAUDIO.SYS (D358, D372), and the device's button (D383).
 *
 * Written from AVRCP 1.6. A packet is AVCTP's header (transaction label, single packet, command or response, and the
 * IPID bit), AVRCP's profile identifier, then the AV/C frame: the command type or response code, the panel subunit
 * (type 9, identifier 0), the vendor dependent opcode, the Bluetooth SIG's company identifier 001958h, and AVRCP's
 * PDU: its identifier, its packet type (single) and its parameters' length.
 */

#include "avrcp.h"

#define PANEL            0x48  ///< Subunit type 9 (panel), identifier 0.
#define VENDOR_DEPENDENT 0x00
#define PASS_THROUGH     0x7C

static size_t build(uint8_t *out, size_t size, uint8_t label, uint8_t ctype, uint8_t pdu, const uint8_t *params,
                    size_t length)
{
    if(size < AVRCP_HEADER + length) return 0;

    out[0]  = (uint8_t)((label & 0x0F) << 4);  // Single packet, command.
    out[1]  = AVRCP_PID >> 8;
    out[2]  = AVRCP_PID & 0xFF;
    out[3]  = ctype & 0x0F;
    out[4]  = PANEL;
    out[5]  = VENDOR_DEPENDENT;
    out[6]  = 0x00;
    out[7]  = 0x19;
    out[8]  = 0x58;
    out[9]  = pdu;
    out[10] = 0;
    out[11] = (uint8_t)(length >> 8);
    out[12] = (uint8_t)length;

    for(size_t i = 0; i < length; i++) out[AVRCP_HEADER + i] = params[i];

    return AVRCP_HEADER + length;
}

size_t avrcp_set_absolute_volume(uint8_t *out, size_t size, uint8_t label, uint8_t volume)
{
    uint8_t param = volume & AVRCP_VOLUME_MAX;

    return build(out, size, label, AVRCP_CONTROL, AVRCP_SET_ABSOLUTE_VOLUME, &param, 1);
}

size_t avrcp_register_volume_changed(uint8_t *out, size_t size, uint8_t label)
{
    // The event, then a playback interval that this event ignores.
    uint8_t params[5] = {AVRCP_EVENT_VOLUME_CHANGED, 0, 0, 0, 0};

    return build(out, size, label, AVRCP_NOTIFY, AVRCP_REGISTER_NOTIFICATION, params, 5);
}

size_t avrcp_get_events(uint8_t *out, size_t size, uint8_t label)
{
    uint8_t param = AVRCP_EVENTS_SUPPORTED;

    return build(out, size, label, AVRCP_STATUS, AVRCP_GET_CAPABILITIES, &param, 1);
}

bool avrcp_parse(const uint8_t *packet, size_t length, avrcp_message *message)
{
    if(length < AVRCP_HEADER || (packet[0] >> 2 & 3) != 0 || (packet[0] & 1) ||
       (packet[1] << 8 | packet[2]) != AVRCP_PID)
        return false;

    if(packet[4] != PANEL || packet[5] != VENDOR_DEPENDENT || packet[6] != 0x00 || packet[7] != 0x19 ||
       packet[8] != 0x58 || (packet[10] & 3) != 0)
        return false;

    size_t params = (size_t)(packet[11] << 8 | packet[12]);

    if(params > length - AVRCP_HEADER) return false;

    message->label    = packet[0] >> 4;
    message->response = (packet[0] & 2) != 0;
    message->ctype    = packet[3] & 0x0F;
    message->pdu      = packet[9];
    message->params   = packet + AVRCP_HEADER;
    message->length   = params;
    return true;
}

bool avrcp_volume(const avrcp_message *message, uint8_t *volume)
{
    if(!message->response) return false;

    if(message->pdu == AVRCP_SET_ABSOLUTE_VOLUME && message->ctype == AVRCP_ACCEPTED && message->length >= 1)
    {
        *volume = message->params[0] & AVRCP_VOLUME_MAX;
        return true;
    }

    if(message->pdu == AVRCP_REGISTER_NOTIFICATION &&
       (message->ctype == AVRCP_INTERIM || message->ctype == AVRCP_CHANGED) && message->length >= 2 &&
       message->params[0] == AVRCP_EVENT_VOLUME_CHANGED)
    {
        *volume = message->params[1] & AVRCP_VOLUME_MAX;
        return true;
    }

    return false;
}

bool avrcp_supports_volume(const avrcp_message *message)
{
    if(!message->response || message->pdu != AVRCP_GET_CAPABILITIES || message->ctype != AVRCP_STABLE ||
       message->length < 2 || message->params[0] != AVRCP_EVENTS_SUPPORTED)
        return false;

    for(size_t i = 0; i < message->params[1] && 2 + i < message->length; i++)
        if(message->params[2 + i] == AVRCP_EVENT_VOLUME_CHANGED) return true;

    return false;
}

size_t avrcp_not_implemented(const uint8_t *command, size_t length, uint8_t *out, size_t size)
{
    if(length < 3 || (command[0] & 2) || (command[0] >> 2 & 3) != 0) return 0;

    // Another profile's identifier: AVCTP answers with the IPID bit set and no message.
    if((command[1] << 8 | command[2]) != AVRCP_PID)
    {
        if(size < 3) return 0;

        out[0] = (uint8_t)(command[0] | 3);
        out[1] = command[1];
        out[2] = command[2];
        return 3;
    }

    if(length < 6 || size < length) return 0;

    for(size_t i = 0; i < length; i++) out[i] = command[i];

    out[0] |= 2;
    out[3] = AVRCP_NOT_IMPLEMENTED;
    return length;
}

bool avrcp_button_command(avrcp_button *button, const uint8_t *command, size_t length, uint64_t now, uint8_t *out,
                          size_t size, size_t *answer)
{
    *answer = 0;

    // A single packet's command of AVRCP: CONTROL, the panel, PASS THROUGH, then the operation and its data's length.
    if(length < 8 || (command[0] & 3) || (command[0] >> 2 & 3) != 0 || (command[1] << 8 | command[2]) != AVRCP_PID ||
       (command[3] & 0x0F) != AVRCP_CONTROL || command[4] != PANEL || command[5] != PASS_THROUGH)
        return false;

    uint8_t operation = command[6] & (uint8_t)~AVRCP_RELEASED;

    if((operation != AVRCP_PLAY && operation != AVRCP_PAUSE) || size < length) return false;

    for(size_t i = 0; i < length; i++) out[i] = command[i];

    out[0] |= 2;
    out[3]  = AVRCP_ACCEPTED;
    *answer = length;

    if(command[6] & AVRCP_RELEASED)
    {
        button->down = false;
        return false;
    }

    bool repeated = button->down && now - button->pressed < AVRCP_BUTTON_REPEAT_MS;

    button->down    = true;
    button->pressed = now;
    return !repeated;
}

uint8_t avrcp_volume_of_percent(unsigned percent)
{
    if(percent > 100) percent = 100;

    return (uint8_t)((percent * AVRCP_VOLUME_MAX + 50) / 100);
}

unsigned avrcp_percent_of_volume(uint8_t volume)
{
    volume &= AVRCP_VOLUME_MAX;

    return (volume * 100u + AVRCP_VOLUME_MAX / 2) / AVRCP_VOLUME_MAX;
}
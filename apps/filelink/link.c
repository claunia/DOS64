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
 * @file link.c
 * @brief FILELINK's link: frames, acknowledgements and resynchronization (D245).
 */

#include "link.h"

#include <string.h>

uint16_t fl_crc(uint16_t crc, const uint8_t *bytes, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        crc ^= (uint16_t)(bytes[i] << 8);

        for(int bit = 0; bit < 8; bit++) crc = crc & 0x8000 ? (uint16_t)(crc << 1 ^ 0x1021) : (uint16_t)(crc << 1);
    }

    return crc;
}

size_t fl_frame(uint8_t sequence, uint8_t command, const void *data, uint16_t length, uint8_t *out)
{
    out[0] = FL_SOH;
    out[1] = sequence;
    out[2] = command;
    out[3] = (uint8_t)(length >> 8);
    out[4] = (uint8_t)length;

    if(length) memcpy(out + 5, data, length);

    uint16_t crc = fl_crc(0, out + 1, 4u + length);

    out[5 + length] = (uint8_t)(crc >> 8);
    out[6 + length] = (uint8_t)crc;

    return 7u + length;
}

void fl_init(fl_link *link, fl_io io, bool slave)
{
    memset(link, 0, sizeof(*link));
    link->io    = io;
    link->slave = slave;
}

static void put(fl_link *link, uint8_t byte) { link->io.write(link->io.context, &byte, 1); }

void fl_drain(fl_link *link)
{
    while(link->io.read(link->io.context, 0) >= 0) {}
}

/** Three SYNs: a slave starts its numbers again and acknowledges them; a master has lost its slave. */
static fl_status synchronized(fl_link *link)
{
    if(!link->slave) return FL_LOST;

    link->sent = link->expected = 0;
    put(link, FL_ACK);
    return FL_RESYNC;
}

/** Waits for the answer to a frame: true for ACK, false for NAK or nothing in time. */
static fl_status answer(fl_link *link, uint32_t milliseconds, bool *acknowledged)
{
    unsigned syns = 0;

    for(;;)
    {
        int byte = link->io.read(link->io.context, milliseconds);

        if(byte == FL_BREAK) return FL_BROKEN;

        if(byte == FL_ACK || byte == FL_NAK || byte == FL_TIMEOUT)
        {
            *acknowledged = byte == FL_ACK;
            return FL_OK;
        }

        if(byte == FL_SYN && ++syns == 3) return synchronized(link);
    }
}

fl_status fl_send(fl_link *link, uint8_t command, const void *data, uint16_t length)
{
    static uint8_t frame[FL_DATA_MAX + 7];

    if(length > FL_DATA_MAX) length = FL_DATA_MAX;

    size_t size = fl_frame(link->sent, command, data, length, frame);

    for(;;)
    {
        bool      acknowledged;
        fl_status status;

        fl_drain(link);
        link->io.write(link->io.context, frame, size);

        if((status = answer(link, FL_ANSWER_WAIT, &acknowledged)) != FL_OK) return status;

        if(acknowledged)
        {
            link->sent++;
            return FL_OK;
        }
    }
}

/** A broken frame, or one whose next byte did not come: what came is dropped, and NAK asks for it again. */
static void refuse(fl_link *link)
{
    fl_drain(link);
    put(link, FL_NAK);
}

fl_status fl_receive(fl_link *link)
{
    enum
    {
        WAIT,
        SEQUENCE,
        COMMAND,
        LENGTH_HIGH,
        LENGTH_LOW,
        DATA,
        CRC_HIGH,
        CRC_LOW
    } state = WAIT;

    unsigned syns = 0;
    uint8_t  header[4];
    uint16_t at  = 0;
    uint16_t crc = 0;

    for(;;)
    {
        int byte = link->io.read(link->io.context, FL_BYTE_WAIT);

        if(byte == FL_BREAK) return FL_BROKEN;

        if(byte == FL_TIMEOUT)
        {
            // Between frames the wait goes on; in one, the sender is asked for it again.
            if(state != WAIT)
            {
                refuse(link);
                state = WAIT;
                syns  = 0;
            }

            continue;
        }

        switch(state)
        {
            case WAIT:
                if(byte == FL_SOH)
                {
                    state = SEQUENCE;
                    syns  = 0;
                }
                else if(byte == FL_SYN && ++syns == 3)
                    return synchronized(link);

                break;
            case SEQUENCE:
                header[0] = (uint8_t)byte;
                state     = COMMAND;
                break;
            case COMMAND:
                header[1] = (uint8_t)byte;
                state     = LENGTH_HIGH;
                break;
            case LENGTH_HIGH:
                header[2] = (uint8_t)byte;
                state     = LENGTH_LOW;
                break;
            case LENGTH_LOW:
                header[3]    = (uint8_t)byte;
                link->length = (uint16_t)(header[2] << 8 | header[3]);
                at           = 0;

                if(link->length > FL_DATA_MAX)
                {
                    refuse(link);
                    state = WAIT;
                }
                else
                    state = link->length ? DATA : CRC_HIGH;

                break;
            case DATA:
                link->data[at++] = (uint8_t)byte;

                if(at == link->length) state = CRC_HIGH;

                break;
            case CRC_HIGH:
                crc   = (uint16_t)(byte << 8);
                state = CRC_LOW;
                break;
            case CRC_LOW:
                crc |= (uint16_t)byte;
                state = WAIT;

                if(fl_crc(fl_crc(0, header, 4), link->data, link->length) != crc)
                {
                    refuse(link);
                    break;
                }

                put(link, FL_ACK);

                // A frame sent again because its ACK was lost: acknowledged, and dropped.
                if(header[0] < link->expected || header[0] > link->expected + FL_WINDOW) break;

                link->expected++;
                link->command = header[1];
                return FL_OK;
        }
    }
}

bool fl_connect(fl_link *link)
{
    static const uint8_t syns[3] = {FL_SYN, FL_SYN, FL_SYN};
    bool                 acknowledged;

    fl_drain(link);
    link->io.write(link->io.context, syns, sizeof(syns));

    if(answer(link, FL_CONNECT_WAIT, &acknowledged) != FL_OK || !acknowledged) return false;

    link->sent = link->expected = 0;
    return true;
}

void fl_hang_up(fl_link *link)
{
    static const uint8_t syns[6] = {FL_SYN, FL_SYN, FL_SYN, FL_SYN, FL_SYN, FL_SYN};

    fl_drain(link);
    link->io.write(link->io.context, syns, sizeof(syns));
}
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
 * @file guestrpc.c
 * @brief VMware's backdoor and its guest RPC channel (RPCI), written from VMware's public description of the backdoor
 * and the message protocol (D399).
 */

#include "guestrpc.h"

#include <base/string.h>

/** A MESSAGE step of @p type on @p channel, @p bx its argument: the answer's status, ECX's high half. */
static uint16_t step(guestrpc_channel *channel, uint16_t type, uint32_t bx, guestrpc_regs *r)
{
    base_memset(r, 0, sizeof(*r));
    r->ax = GUESTRPC_MAGIC;
    r->bx = bx;
    r->cx = (uint32_t)type << 16 | GUESTRPC_CMD_MSG;
    r->dx = (uint32_t)channel->id << 16 | GUESTRPC_PORT;
    r->si = channel->cookie_high;
    r->di = channel->cookie_low;
    channel->port->in(channel->port->context, r);
    return (uint16_t)(r->cx >> 16);
}

bool guestrpc_present(const guestrpc_port *port)
{
    guestrpc_regs r;

    base_memset(&r, 0, sizeof(r));
    r.ax = GUESTRPC_MAGIC;
    r.bx = ~(uint64_t)GUESTRPC_MAGIC & 0xFFFFFFFFu;
    r.cx = GUESTRPC_CMD_VER;
    r.dx = GUESTRPC_PORT;
    port->in(port->context, &r);
    return (uint32_t)r.bx == GUESTRPC_MAGIC && (uint32_t)r.ax != 0xFFFFFFFFu;
}

bool guestrpc_open(const guestrpc_port *port, uint32_t protocol, guestrpc_channel *channel)
{
    guestrpc_regs r;

    base_memset(channel, 0, sizeof(*channel));
    channel->port = port;

    // With cookies first, which keep other channels' steps out of this one's; without them where they are refused.
    for(int cookies = 1; cookies >= 0; cookies--)
    {
        if(!(step(channel, GUESTRPC_OPEN, protocol | (cookies ? GUESTRPC_COOKIE : 0), &r) & GUESTRPC_SUCCESS)) continue;

        channel->id          = (uint16_t)(r.dx >> 16);
        channel->cookie_high = cookies ? (uint32_t)r.si : 0;
        channel->cookie_low  = cookies ? (uint32_t)r.di : 0;
        channel->open        = true;
        return true;
    }

    return false;
}

void guestrpc_close(guestrpc_channel *channel)
{
    guestrpc_regs r;

    if(channel->open) step(channel, GUESTRPC_CLOSE, 0, &r);

    channel->open = false;
}

bool guestrpc_send(guestrpc_channel *channel, const void *data, size_t length)
{
    guestrpc_regs  r;
    const uint8_t *bytes = data;

    if(!channel->open || length > 0xFFFFFFFFu) return false;

    for(int tries = 0; tries < 4; tries++)
    {
        uint16_t status = step(channel, GUESTRPC_SENDSIZE, (uint32_t)length, &r);

        if(!(status & GUESTRPC_SUCCESS)) return false;

        if(!length) return true;

        if(status & GUESTRPC_HB)
        {
            // All of it at once: BX the command and the status so far, BP and EDI the cookies, RSI the bytes.
            base_memset(&r, 0, sizeof(r));
            r.ax = GUESTRPC_MAGIC;
            r.bx = (uint32_t)GUESTRPC_SUCCESS << 16 | GUESTRPC_HB_MSG;
            r.cx = length;
            r.dx = (uint32_t)channel->id << 16 | GUESTRPC_HB_PORT;
            r.si = (uint64_t)(uintptr_t)bytes;
            r.di = channel->cookie_low;
            r.bp = channel->cookie_high;
            channel->port->hb_out(channel->port->context, &r);
            status = (uint16_t)(r.bx >> 16);

            if(status & GUESTRPC_SUCCESS) return true;

            if(status & GUESTRPC_CPT) continue;

            return false;
        }

        // Four bytes at a time in EBX, the last piece's bytes those that are left.
        size_t done  = 0;
        bool   again = false;

        while(done < length)
        {
            uint32_t piece = 0;
            size_t   n     = length - done < 4 ? length - done : 4;

            for(size_t i = 0; i < n; i++) piece |= (uint32_t)bytes[done + i] << (8 * i);

            status = step(channel, GUESTRPC_SENDPAYLOAD, piece, &r);

            if(!(status & GUESTRPC_SUCCESS))
            {
                if(!(status & GUESTRPC_CPT)) return false;

                again = true;
                break;
            }

            done += n;
        }

        if(!again) return true;
    }

    return false;
}

/** Tells the virtual machine the message could not be taken: @p type the step it waits for. */
static void refuse(guestrpc_channel *channel, uint16_t type)
{
    guestrpc_regs r;

    step(channel, type, 0, &r);
}

bool guestrpc_receive(guestrpc_channel *channel, void *buffer, size_t size, size_t *length)
{
    guestrpc_regs r;
    uint8_t      *bytes = buffer;

    *length = 0;

    if(!channel->open) return false;

    for(int tries = 0; tries < 4; tries++)
    {
        uint16_t status = step(channel, GUESTRPC_RECVSIZE, 0, &r);

        if(!(status & GUESTRPC_SUCCESS) || !(status & GUESTRPC_DORECV)) return false;

        // The virtual machine answers with its own SENDSIZE, in DX's high half, and the size in EBX.
        if((uint16_t)(r.dx >> 16) != GUESTRPC_SENDSIZE) return false;

        size_t total = (uint32_t)r.bx;

        if(total > size)
        {
            refuse(channel, total ? GUESTRPC_RECVPAYLOAD : GUESTRPC_RECVSTATUS);
            return false;
        }

        bool again = false;

        if(status & GUESTRPC_HB)
        {
            if(total)
            {
                base_memset(&r, 0, sizeof(r));
                r.ax = GUESTRPC_MAGIC;
                r.bx = (uint32_t)GUESTRPC_SUCCESS << 16 | GUESTRPC_HB_MSG;
                r.cx = total;
                r.dx = (uint32_t)channel->id << 16 | GUESTRPC_HB_PORT;
                r.si = channel->cookie_high;
                r.di = (uint64_t)(uintptr_t)bytes;
                r.bp = channel->cookie_low;
                channel->port->hb_in(channel->port->context, &r);
                status = (uint16_t)(r.bx >> 16);

                if(!(status & GUESTRPC_SUCCESS))
                {
                    if(status & GUESTRPC_CPT) continue;

                    refuse(channel, GUESTRPC_RECVPAYLOAD);
                    return false;
                }
            }
        }
        else
            for(size_t done = 0; done < total;)
            {
                // Each step tells that the previous one was taken, and brings four more bytes in EBX.
                status = step(channel, GUESTRPC_RECVPAYLOAD, GUESTRPC_SUCCESS, &r);

                if(!(status & GUESTRPC_SUCCESS))
                {
                    if(status & GUESTRPC_CPT)
                    {
                        again = true;
                        break;
                    }

                    refuse(channel, GUESTRPC_RECVPAYLOAD);
                    return false;
                }

                if((uint16_t)(r.dx >> 16) != GUESTRPC_SENDPAYLOAD)
                {
                    refuse(channel, GUESTRPC_RECVPAYLOAD);
                    return false;
                }

                size_t n = total - done < 4 ? total - done : 4;

                for(size_t i = 0; i < n; i++) bytes[done + i] = (uint8_t)(r.bx >> (8 * i));

                done += n;
            }

        if(again) continue;

        // The message was taken whole.
        status = step(channel, GUESTRPC_RECVSTATUS, GUESTRPC_SUCCESS, &r);

        if(!(status & GUESTRPC_SUCCESS))
        {
            if(status & GUESTRPC_CPT) continue;

            return false;
        }

        *length = total;
        return true;
    }

    return false;
}

bool guestrpc_call(guestrpc_channel *channel, const void *request, size_t request_length, void *reply, size_t size,
                   size_t *length)
{
    uint8_t *bytes = reply;

    *length = 0;

    if(!guestrpc_send(channel, request, request_length) || !guestrpc_receive(channel, reply, size, length))
        return false;

    if(*length < 2 || bytes[0] != '1' || bytes[1] != ' ') return false;

    *length -= 2;
    base_memmove(bytes, bytes + 2, *length);
    return true;
}
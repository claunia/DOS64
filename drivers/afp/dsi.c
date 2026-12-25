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
 * @file dsi.c
 * @brief DSI's messages and session over a transport of send and receive callbacks (D398).
 */

#include "dsi.h"

#include <base/string.h>

#define DSI_GATHER_MAX \
    2048  ///< The longest request sent with its header in one piece: every AFP request but writes' data.

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

void dsi_put_header(uint8_t header[DSI_HEADER_SIZE], uint8_t flags, uint8_t command, uint16_t id, uint32_t code,
                    uint32_t length)
{
    header[0] = flags;
    header[1] = command;
    header[2] = (uint8_t)(id >> 8);
    header[3] = (uint8_t)id;

    for(int i = 0; i < 4; i++)
    {
        header[4 + i]  = (uint8_t)(code >> (24 - 8 * i));
        header[8 + i]  = (uint8_t)(length >> (24 - 8 * i));
        header[12 + i] = 0;
    }
}

void dsi_init(dsi_session *session, const dsi_transport *transport, void *buffer, size_t size, uint16_t first)
{
    base_memset(session, 0, sizeof(*session));
    session->transport      = transport;
    session->id             = first;
    session->server_quantum = DSI_DEFAULT_QUANTUM;
    session->buffer         = buffer;
    session->size           = size;
}

/** The connection is lost: every later request fails. */
static dsi_status lost(dsi_session *session, dsi_status status)
{
    session->closed = true;
    return status;
}

/** Reads and drops @p length bytes, through the session's buffer. */
static bool discard(dsi_session *session, uint32_t length)
{
    while(length)
    {
        size_t piece = length < session->size ? length : session->size;

        if(!session->transport->receive(session->transport->context, session->buffer, piece)) return false;

        length -= (uint32_t)piece;
    }

    return true;
}

/** Sends a header and up to two pieces after it. */
static bool send_message(dsi_session *session, const uint8_t header[DSI_HEADER_SIZE], const void *first,
                         size_t first_length, const void *second, size_t second_length)
{
    const dsi_transport *t = session->transport;
    uint8_t              message[DSI_HEADER_SIZE + DSI_GATHER_MAX];

    // The header and the AFP request go in one send: Mac OS 9's File Sharing reads a request only when its header and
    // its bytes come together, and refuses it otherwise (kFPCallNotSupported, kFPParamErr). A write's data may follow.
    if(first_length <= DSI_GATHER_MAX)
    {
        base_memcpy(message, header, DSI_HEADER_SIZE);
        if(first_length) base_memcpy(message + DSI_HEADER_SIZE, first, first_length);
        return t->send(t->context, message, DSI_HEADER_SIZE + first_length) &&
               (!second_length || t->send(t->context, second, second_length));
    }

    return t->send(t->context, header, DSI_HEADER_SIZE) &&
           (!first_length || t->send(t->context, first, first_length)) &&
           (!second_length || t->send(t->context, second, second_length));
}

/**
 * Waits for the reply of @p command and @p id, taking the server's own messages as they come, and puts its data in
 * the session's buffer.
 */
static dsi_status await_reply(dsi_session *session, uint8_t command, uint16_t id)
{
    const dsi_transport *t = session->transport;

    for(;;)
    {
        uint8_t header[DSI_HEADER_SIZE];

        if(!t->receive(t->context, header, sizeof(header))) return lost(session, DSI_E_TRANSPORT);

        uint8_t  flags  = header[0];
        uint8_t  what   = header[1];
        uint16_t rid    = (uint16_t)(header[2] << 8 | header[3]);
        uint32_t code   = get32(header + 4);
        uint32_t length = get32(header + 8);

        if(flags == DSI_FLAG_REQUEST)
        {
            if(what == DSI_TICKLE)
            {
                if(!discard(session, length)) return lost(session, DSI_E_TRANSPORT);

                continue;
            }

            if(what == DSI_ATTENTION)
            {
                uint8_t attention[2] = {0, 0};
                size_t  kept         = length < 2 ? length : 2;

                if(kept && !t->receive(t->context, attention, kept)) return lost(session, DSI_E_TRANSPORT);
                if(!discard(session, length - (uint32_t)kept)) return lost(session, DSI_E_TRANSPORT);

                session->attention = (uint16_t)(attention[0] << 8 | attention[1]);
                session->attentions++;

                uint8_t reply[DSI_HEADER_SIZE];

                dsi_put_header(reply, DSI_FLAG_REPLY, DSI_ATTENTION, rid, 0, 0);

                if(!send_message(session, reply, NULL, 0, NULL, 0)) return lost(session, DSI_E_TRANSPORT);

                continue;
            }

            if(what == DSI_CLOSE_SESSION)
            {
                discard(session, length);
                return lost(session, DSI_E_CLOSED);
            }

            return lost(session, DSI_E_BAD_REPLY);
        }

        if(flags != DSI_FLAG_REPLY) return lost(session, DSI_E_BAD_REPLY);

        if(what != command || rid != id)
        {
            if(!discard(session, length)) return lost(session, DSI_E_TRANSPORT);

            continue;
        }

        session->error  = (int32_t)code;
        session->length = 0;

        if(length > session->size)
        {
            if(!discard(session, length)) return lost(session, DSI_E_TRANSPORT);

            return DSI_E_TOO_LARGE;
        }

        if(length && !t->receive(t->context, session->buffer, length)) return lost(session, DSI_E_TRANSPORT);

        session->length = length;
        return DSI_OK;
    }
}

/** Sends a request of @p command, @p code its error or offset field, and waits for its reply. */
static dsi_status request(dsi_session *session, uint8_t command, uint32_t code, const void *first, size_t first_length,
                          const void *second, size_t second_length)
{
    if(session->closed) return DSI_E_TRANSPORT;

    uint8_t  header[DSI_HEADER_SIZE];
    uint16_t id = session->id++;

    dsi_put_header(header, DSI_FLAG_REQUEST, command, id, code, (uint32_t)(first_length + second_length));

    if(!send_message(session, header, first, first_length, second, second_length))
        return lost(session, DSI_E_TRANSPORT);

    return await_reply(session, command, id);
}

dsi_status dsi_open_session(dsi_session *session, uint32_t attention_quantum)
{
    uint8_t option[6] = {DSI_OPTION_ATTENTION_QUANTUM,       4,
                         (uint8_t)(attention_quantum >> 24), (uint8_t)(attention_quantum >> 16),
                         (uint8_t)(attention_quantum >> 8),  (uint8_t)attention_quantum};

    dsi_status status = request(session, DSI_OPEN_SESSION, 0, option, attention_quantum ? sizeof(option) : 0, NULL, 0);

    if(status != DSI_OK || session->error) return status;

    // The server's options, each a type, a length and its data.
    for(size_t at = 0; at + 2 <= session->length;)
    {
        uint8_t type = session->buffer[at], length = session->buffer[at + 1];

        if(at + 2 + length > session->length) return lost(session, DSI_E_BAD_REPLY);

        if(length == 4 && type == DSI_OPTION_SERVER_QUANTUM) session->server_quantum = get32(session->buffer + at + 2);
        if(length == 4 && type == DSI_OPTION_REPLAY_CACHE) session->replay_cache = get32(session->buffer + at + 2);

        at += 2 + (size_t)length;
    }

    if(session->server_quantum < 32) return lost(session, DSI_E_BAD_REPLY);

    return DSI_OK;
}

dsi_status dsi_get_status(dsi_session *session) { return request(session, DSI_GET_STATUS, 0, NULL, 0, NULL, 0); }

dsi_status dsi_command(dsi_session *session, const void *request_data, size_t length)
{
    if(length > session->server_quantum) return DSI_E_TOO_LARGE;

    return request(session, DSI_COMMAND, 0, request_data, length, NULL, 0);
}

dsi_status dsi_write(dsi_session *session, const void *request_data, size_t length, const void *data,
                     size_t data_length)
{
    if(length + data_length > session->server_quantum) return DSI_E_TOO_LARGE;

    return request(session, DSI_WRITE, (uint32_t)length, request_data, length, data, data_length);
}

dsi_status dsi_tickle(dsi_session *session)
{
    if(session->closed) return DSI_E_TRANSPORT;

    uint8_t header[DSI_HEADER_SIZE];

    dsi_put_header(header, DSI_FLAG_REQUEST, DSI_TICKLE, session->id++, 0, 0);

    return send_message(session, header, NULL, 0, NULL, 0) ? DSI_OK : lost(session, DSI_E_TRANSPORT);
}

dsi_status dsi_close_session(dsi_session *session)
{
    if(session->closed) return DSI_E_TRANSPORT;

    uint8_t header[DSI_HEADER_SIZE];

    dsi_put_header(header, DSI_FLAG_REQUEST, DSI_CLOSE_SESSION, session->id++, 0, 0);

    bool sent       = send_message(session, header, NULL, 0, NULL, 0);
    session->closed = true;
    return sent ? DSI_OK : DSI_E_TRANSPORT;
}

const char *dsi_status_name(dsi_status status)
{
    switch(status)
    {
        case DSI_OK:
            return "OK";
        case DSI_E_TRANSPORT:
            return "the connection failed";
        case DSI_E_TOO_LARGE:
            return "too large";
        case DSI_E_BAD_REPLY:
            return "a bad reply";
        case DSI_E_CLOSED:
            return "the server closed the session";
    }

    return "?";
}
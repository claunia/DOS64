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
 * @file dsi.h
 * @brief DSI, the Data Stream Interface that carries AFP over TCP, as Apple's AFP Reference describes it (D398).
 *
 * A session is a TCP connection's: its transport sends and receives bytes, as NFS.IFS's and SMB.IFS's do, so that the
 * tests feed it recorded exchanges. Every message is led by a 16-byte header: flags (request or reply), the command,
 * a request ID, an error code (a write's offset in a DSIWrite), the length of the data that follow, and four reserved
 * bytes, all most significant byte first.
 *
 * One request is outstanding at a time, its ID the next of a sequence that DSIOpenSession starts at the session's
 * first. While its reply is awaited, what the server sends of its own is taken as it comes: DSITickle as a sign of
 * life, DSIAttention acknowledged with an empty reply and its code kept for the caller, DSICloseSession as the end of
 * the session; a reply to another request is passed over. Freestanding, for AFP.IFS and the host's tests.
 */

#ifndef DOS64_AFP_DSI_H
#define DOS64_AFP_DSI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DSI_PORT        548  ///< AFP's TCP port.
#define DSI_HEADER_SIZE 16

/// Flags.
#define DSI_FLAG_REQUEST 0x00
#define DSI_FLAG_REPLY   0x01

/// Commands.
#define DSI_CLOSE_SESSION 1
#define DSI_COMMAND       2
#define DSI_GET_STATUS    3
#define DSI_OPEN_SESSION  4
#define DSI_TICKLE        5
#define DSI_WRITE         6
#define DSI_ATTENTION     8

/// DSIOpenSession's options.
#define DSI_OPTION_SERVER_QUANTUM    0x00  ///< The server's: the largest request it takes.
#define DSI_OPTION_ATTENTION_QUANTUM 0x01  ///< The client's: the largest attention it takes.
#define DSI_OPTION_REPLAY_CACHE      0x02  ///< The server's: its replay cache's size.

#define DSI_DEFAULT_QUANTUM 4624  ///< A server's request quantum when it gives none: ASP's.

    /** What a request came to. */
    typedef enum
    {
        DSI_OK = 0,       ///< The reply came: its error code and data are the session's.
        DSI_E_TRANSPORT,  ///< The connection failed: sending or receiving.
        DSI_E_TOO_LARGE,  ///< The request does not fit the server's quantum, or a reply the session's buffer.
        DSI_E_BAD_REPLY,  ///< What the server sent breaks the protocol; the connection is lost.
        DSI_E_CLOSED,     ///< The server closed the session (DSICloseSession).
    } dsi_status;

    /** The connection's bytes: each call sends or receives all of @p length, or fails. */
    typedef struct
    {
        bool (*send)(void *context, const void *data, size_t length);
        bool (*receive)(void *context, void *data, size_t length);
        void *context;
    } dsi_transport;

    /** A session. */
    typedef struct
    {
        const dsi_transport *transport;
        uint16_t             id;              ///< The next request's ID.
        uint32_t             server_quantum;  ///< The largest request the server takes, past the header.
        uint32_t             replay_cache;    ///< The server's replay cache, 0 when it gave none.
        uint8_t             *buffer;          ///< Where replies are put.
        size_t               size;
        size_t               length;      ///< Bytes of the last reply's data.
        int32_t              error;       ///< The last reply's error code: AFP's result code.
        uint16_t             attention;   ///< The last DSIAttention's code, when @c attentions is not 0.
        uint32_t             attentions;  ///< DSIAttentions received; the caller clears it.
        bool                 closed;      ///< The server closed the session, or the connection failed.
    } dsi_session;

    /**
     * Sets up @p session on @p transport, replies put in @p buffer of @p size bytes, @p first the first request's ID.
     */
    void dsi_init(dsi_session *session, const dsi_transport *transport, void *buffer, size_t size, uint16_t first);

    /**
     * Opens the session, offering @p attention_quantum (0 offers none): the server's quantum and replay cache are read
     * from its reply. A refusal is DSI_OK with the session's error set.
     */
    dsi_status dsi_open_session(dsi_session *session, uint32_t attention_quantum);

    /**
     * DSIGetStatus: the server's FPGetSrvrInfo reply in the session's buffer, without a session; the server closes
     * the connection after it.
     */
    dsi_status dsi_get_status(dsi_session *session);

    /** DSICommand: sends the AFP request @p request and waits for its reply, put in the session's buffer. */
    dsi_status dsi_command(dsi_session *session, const void *request, size_t length);

    /**
     * DSIWrite: sends the AFP request @p request, then @p data, and waits for the reply. The request and the data
     * together must fit the server's quantum.
     */
    dsi_status dsi_write(dsi_session *session, const void *request, size_t length, const void *data,
                         size_t data_length);

    /** DSITickle: tells the server that the client lives; no reply comes. */
    dsi_status dsi_tickle(dsi_session *session);

    /** DSICloseSession: ends the session, waiting for no reply; the caller closes the connection. */
    dsi_status dsi_close_session(dsi_session *session);

    /** Writes a header of @p flags, @p command, @p id, @p code (an error, or a write's offset) and @p length. */
    void dsi_put_header(uint8_t header[DSI_HEADER_SIZE], uint8_t flags, uint8_t command, uint16_t id, uint32_t code,
                        uint32_t length);

    /** A status's name, for the log. */
    const char *dsi_status_name(dsi_status status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_DSI_H
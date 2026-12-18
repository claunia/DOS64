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
 * @file protocol.h
 * @brief The TELNET protocol's client side (RFC 854 and 855): commands, options and their negotiation.
 *
 * The bytes a server sends are split into its data, for the terminal, and its commands, which are answered: options
 * are negotiated as RFC 1143's "Q method" says, so that no request loops. The client takes the server's ECHO,
 * SUPPRESS-GO-AHEAD and BINARY, and offers its own TERMINAL-TYPE (RFC 1091, cycling through the types it was given),
 * NAWS (RFC 1073, the window's size), SUPPRESS-GO-AHEAD and BINARY; it refuses every other option. Answers queue in
 * an output buffer the caller sends. Data to the server has its IAC bytes doubled, and the Enter key is CR LF, or CR
 * alone in binary mode. A CR NUL from the server is a CR.
 */

#ifndef DOS64_TELNET_PROTOCOL_H
#define DOS64_TELNET_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /// Commands.
#define TELNET_SE   240
#define TELNET_NOP  241
#define TELNET_DM   242
#define TELNET_BRK  243
#define TELNET_IP   244
#define TELNET_AO   245
#define TELNET_AYT  246
#define TELNET_EC   247
#define TELNET_EL   248
#define TELNET_GA   249
#define TELNET_SB   250
#define TELNET_WILL 251
#define TELNET_WONT 252
#define TELNET_DO   253
#define TELNET_DONT 254
#define TELNET_IAC  255

    /// Options.
#define TELNET_BINARY 0
#define TELNET_ECHO   1
#define TELNET_SGA    3
#define TELNET_TTYPE  24
#define TELNET_NAWS   31

#define TELNET_TYPES_MAX 4
#define TELNET_SB_MAX    256
#define TELNET_OUT_MAX   1024

    typedef struct
    {
        uint8_t     state;
        uint8_t     option;             ///< The option a WILL, WONT, DO or DONT names.
        uint8_t     us[256], him[256];  ///< Each option's state on each side: NO, YES, WANTNO, WANTYES.
        uint8_t     sb[TELNET_SB_MAX];
        size_t      sb_length;
        bool        after_cr;  ///< The last data byte was a CR: a NUL after it is dropped.
        const char *types[TELNET_TYPES_MAX];
        unsigned    type_count, type_next;
        uint16_t    columns, rows;
        uint8_t     out[TELNET_OUT_MAX];  ///< What to send to the server.
        size_t      out_length;
    } telnet;

    /**
     * Starts a session for a terminal of @p columns by @p rows, which says it is each of the @p count types of
     * @p types in turn when asked (they stay the caller's).
     */
    void telnet_init(telnet *session, const char *const *types, unsigned count, uint16_t columns, uint16_t rows);

    /** Asks for what a terminal wants, as a client does on TELNET's own port: the server's echo, SGA, and offers
     *  of the terminal's type and size. */
    void telnet_negotiate(telnet *session);

    /**
     * Reads @p length bytes from the server: their data goes to @p data, which takes @p length bytes at most, and the
     * answers to its commands to the output buffer. Returns the data's length.
     */
    size_t telnet_receive(telnet *session, const uint8_t *in, size_t length, uint8_t *data);

    /** Queues @p length bytes of data for the server, IAC doubled: false when the output buffer is full. */
    bool telnet_send(telnet *session, const void *data, size_t length);

    /** Queues the Enter key: CR LF, or CR in binary mode. */
    bool telnet_send_enter(telnet *session);

    /** Queues command @p command (TELNET_AYT, _BRK, _IP, _AO, _EC, _EL, _NOP). */
    bool telnet_send_command(telnet *session, uint8_t command);

    /** The window's size changed: the server is told when it asked for NAWS. */
    void telnet_resize(telnet *session, uint16_t columns, uint16_t rows);

    /** Takes up to @p size bytes of what is queued for the server: how many. */
    size_t telnet_take_output(telnet *session, uint8_t *out, size_t size);

    /** Whether the server echoes what is typed: when it does not, the client shows it. */
    bool telnet_remote_echo(const telnet *session);

    /** Whether option @p option is on at the server's side, or at the client's. */
    bool telnet_his(const telnet *session, uint8_t option);
    bool telnet_ours(const telnet *session, uint8_t option);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TELNET_PROTOCOL_H
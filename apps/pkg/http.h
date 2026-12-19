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
 * @file http.h
 * @brief PKG's HTTP client: GET over DOS64's sockets, with TLS for https through the SDK's client, which checks the
 * server's certificate against \DOS64\CERTS.
 */

#ifndef DOS64_PKG_HTTP_H
#define DOS64_PKG_HTTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
    HTTP_OK,
    HTTP_BAD_URL,   ///< Not http:// or https:// with a host.
    HTTP_NO_HOST,   ///< The host's name does not resolve.
    HTTP_CONNECT,   ///< The server does not answer.
    HTTP_TLS,       ///< TLS failed, or the server's certificate was refused (the message says why).
    HTTP_PROTOCOL,  ///< The answer is not HTTP that PKG reads.
    HTTP_STATUS,    ///< The server answered with an error, such as 404.
    HTTP_STOPPED,   ///< The sink stopped it.
    HTTP_NO_MEMORY
} http_status;

/** Takes the body's next bytes; false stops. */
typedef bool (*http_sink)(void *context, const void *data, size_t size);

/** What a GET found. */
typedef struct
{
    int      code;          ///< The HTTP status.
    bool     resumed;       ///< The server sent the body from the offset asked for, not from its start.
    uint64_t length;        ///< The whole body's length, the offset included; 0 when the server did not say.
    char     message[256];  ///< Why it failed, in a sentence.
} http_result;

/**
 * Gets @p url's body into @p sink, from byte @p from (0 for all of it), following redirections. A server that does not
 * resume sends the body from its start: @p result says which.
 */
http_status http_get(const char *url, uint64_t from, http_sink sink, void *context, http_result *result);

/** Whether @p location is a URL, which a repository can be, rather than a directory. */
bool http_is_url(const char *location);

/** Whether the network is set up: an interface has an address. */
bool http_network_up(void);

#endif  // DOS64_PKG_HTTP_H
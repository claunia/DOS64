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
 * @file http.c
 * @brief PKG's HTTP/1.1 client: GET with redirections, lengths and chunks, ranges to resume, and TLS for https.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <dos64/tls.h>

#include "http.h"

#define MAX_REDIRECTIONS 5
#define TIMEOUT_MS       30000
#define BUFFER           (64u * 1024u)

bool http_is_url(const char *location)
{ return !dos64_strnicmp(location, "http://", 7) || !dos64_strnicmp(location, "https://", 8); }

bool http_network_up(void)
{
    for(unsigned i = 0; i < 8; i++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(i, &info) < 0) break;

        if(info.address) return true;
    }

    return false;
}

typedef struct
{
    bool     tls;
    char     host[256];
    uint16_t port;
    char     path[2048];
} url;

static bool parse_url(const char *text, url *u)
{
    memset(u, 0, sizeof(*u));

    if(!dos64_strnicmp(text, "https://", 8))
        u->tls = true, text += 8, u->port = 443;
    else if(!dos64_strnicmp(text, "http://", 7))
        text += 7, u->port = 80;
    else
        return false;

    size_t host = strcspn(text, ":/?#");

    if(!host || host >= sizeof(u->host)) return false;

    memcpy(u->host, text, host);
    text += host;

    if(*text == ':')
    {
        char *end;
        long  port = strtol(text + 1, &end, 10);

        if(port < 1 || port > 65535) return false;

        u->port = (uint16_t)port;
        text    = end;
    }

    snprintf(u->path, sizeof(u->path), "%s", *text == '/' ? text : "/");
    u->path[strcspn(u->path, "#")] = '\0';
    return true;
}

/** A connection, plain or over TLS, with what was received and not yet taken. */
typedef struct
{
    int64_t    socket;
    dos64_tls *tls;
    uint8_t   *buffer;
    size_t     start, end;
} connection;

static int64_t receive(connection *c)
{
    if(c->start == c->end) c->start = c->end = 0;

    if(c->end == BUFFER)
    {
        memmove(c->buffer, c->buffer + c->start, c->end - c->start);
        c->end -= c->start;
        c->start = 0;
    }

    int64_t got = c->tls ? dos64_tls_receive(c->tls, c->buffer + c->end, BUFFER - c->end)
                         : dos64_receive(c->socket, c->buffer + c->end, BUFFER - c->end);

    if(got > 0) c->end += (size_t)got;

    return got;
}

static bool send_all(connection *c, const char *text)
{
    size_t length = strlen(text);

    if(c->tls) return dos64_tls_send(c->tls, text, length) == (int64_t)length;

    for(size_t sent = 0; sent < length;)
    {
        int64_t n = dos64_send(c->socket, text + sent, length - sent);

        if(n <= 0) return false;

        sent += (size_t)n;
    }

    return true;
}

/** A line of the header, without its CR LF, into @p line; false when the connection ends first. */
static bool read_line(connection *c, char *line, size_t size)
{
    for(;;)
    {
        uint8_t *lf = memchr(c->buffer + c->start, '\n', c->end - c->start);

        if(lf)
        {
            size_t n = (size_t)(lf - (c->buffer + c->start));

            if(n && c->buffer[c->start + n - 1] == '\r') n--;

            if(n >= size) n = size - 1;

            memcpy(line, c->buffer + c->start, n);
            line[n]  = '\0';
            c->start = (size_t)(lf - c->buffer) + 1;
            return true;
        }

        if(c->end - c->start >= BUFFER - 1 || receive(c) <= 0) return false;
    }
}

static void disconnect(connection *c)
{
    if(c->tls) dos64_tls_close(c->tls);

    if(c->socket >= 0) dos64_close_socket(c->socket);

    free(c->buffer);
    c->tls    = NULL;
    c->socket = -1;
    c->buffer = NULL;
}

static http_status fail(http_result *r, http_status status, const char *format, const char *detail)
{
    snprintf(r->message, sizeof(r->message), format, detail);
    return status;
}

static http_status open_connection(const url *u, connection *c, http_result *r)
{
    uint32_t address;

    c->socket = -1;
    c->tls    = NULL;
    c->start = c->end = 0;
    c->buffer         = malloc(BUFFER);

    if(!c->buffer) return fail(r, HTTP_NO_MEMORY, "%s", "There is not enough memory");

    if(dos64_net_resolve(u->host, &address, 1) < 1) return fail(r, HTTP_NO_HOST, "%s cannot be found", u->host);

    c->socket = dos64_socket(DOS64_SOCKET_STREAM);

    if(c->socket < 0 || dos64_set_socket_option(c->socket, DOS64_SOCKET_TIMEOUT, TIMEOUT_MS) < 0 ||
       dos64_connect(c->socket, address, u->port) < 0)
        return fail(r, HTTP_CONNECT, "%s does not answer", u->host);

    if(!u->tls) return HTTP_OK;

    int error;

    c->tls = dos64_tls_connect(c->socket, u->host, u->port, NULL, 0, &error);

    if(!c->tls)
    {
        char why[200];

        dos64_tls_error(error, why, sizeof(why));
        return fail(r, HTTP_TLS, "TLS with the server failed: %s", why);
    }

    return HTTP_OK;
}

/** Passes @p length bytes of the body to the sink, or to its end with @p length UINT64_MAX. */
static http_status body(connection *c, uint64_t length, http_sink sink, void *context, http_result *r)
{
    while(length)
    {
        if(c->start == c->end)
        {
            int64_t got = receive(c);

            if(got == 0 && length == UINT64_MAX) return HTTP_OK;

            if(got <= 0) return fail(r, HTTP_PROTOCOL, "%s", "The connection ended before the file did");
        }

        size_t n = c->end - c->start;

        if((uint64_t)n > length) n = (size_t)length;

        if(!sink(context, c->buffer + c->start, n)) return HTTP_STOPPED;

        c->start += n;

        if(length != UINT64_MAX) length -= n;
    }

    return HTTP_OK;
}

static http_status chunked(connection *c, http_sink sink, void *context, http_result *r)
{
    char line[128];

    for(;;)
    {
        if(!read_line(c, line, sizeof(line))) return fail(r, HTTP_PROTOCOL, "%s", "A chunk of the file is cut short");

        char              *end;
        unsigned long long size = strtoull(line, &end, 16);

        if(end == line) return fail(r, HTTP_PROTOCOL, "%s", "A chunk of the file has no size");

        if(!size) return HTTP_OK;  // The trailer, if any, is left unread: the connection closes.

        http_status status = body(c, size, sink, context, r);

        if(status != HTTP_OK) return status;

        if(!read_line(c, line, sizeof(line))) return fail(r, HTTP_PROTOCOL, "%s", "A chunk of the file is cut short");
    }
}

http_status http_get(const char *address, uint64_t from, http_sink sink, void *context, http_result *result)
{
    char *location = malloc(4096);

    memset(result, 0, sizeof(*result));

    if(!location) return fail(result, HTTP_NO_MEMORY, "%s", "There is not enough memory");

    snprintf(location, 4096, "%s", address);

    for(int redirection = 0; redirection <= MAX_REDIRECTIONS; redirection++)
    {
        url        u;
        connection c;
        char       request[3072], line[2048];

        if(!parse_url(location, &u))
        {
            free(location);
            return fail(result, HTTP_BAD_URL, "%s is not an http:// or https:// address", address);
        }

        http_status status = open_connection(&u, &c, result);

        if(status != HTTP_OK)
        {
            disconnect(&c);
            free(location);
            return status;
        }

        int n = snprintf(request, sizeof(request),
                         "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: DOS64-PKG/1.0\r\nAccept: */*\r\n"
                         "Connection: close\r\n",
                         u.path, u.host);

        if(from)
            n += snprintf(request + n, sizeof(request) - (size_t)n, "Range: bytes=%llu-\r\n", (unsigned long long)from);

        snprintf(request + n, sizeof(request) - (size_t)n, "\r\n");

        if(!send_all(&c, request) || !read_line(&c, line, sizeof(line)) || strncmp(line, "HTTP/1.", 7))
        {
            disconnect(&c);
            free(location);
            return fail(result, HTTP_PROTOCOL, "%s did not answer as an HTTP server", u.host);
        }

        result->code = atoi(line + 9);

        // The header's fields that matter.
        uint64_t length = UINT64_MAX, range_total = 0;
        bool     is_chunked = false;
        char     next[2048] = "";

        while(read_line(&c, line, sizeof(line)) && line[0])
        {
            char *value = strchr(line, ':');

            if(!value) continue;

            *value++ = '\0';

            while(*value == ' ' || *value == '\t') value++;

            if(!dos64_stricmp(line, "Content-Length"))
                length = strtoull(value, NULL, 10);
            else if(!dos64_stricmp(line, "Transfer-Encoding") && strstr(value, "chunked"))
                is_chunked = true;
            else if(!dos64_stricmp(line, "Location"))
                snprintf(next, sizeof(next), "%s", value);
            else if(!dos64_stricmp(line, "Content-Range") && strchr(value, '/'))
                range_total = strtoull(strchr(value, '/') + 1, NULL, 10);
        }

        int code = result->code;

        if(code >= 300 && code < 400 && next[0])
        {
            disconnect(&c);

            // A location of the same server, by its path.
            if(next[0] == '/')
            {
                char base[600];

                snprintf(base, sizeof(base), "%s://%s:%u", u.tls ? "https" : "http", u.host, u.port);
                snprintf(location, 4096, "%s%s", base, next);
            }
            else
                snprintf(location, 4096, "%s", next);

            continue;
        }

        // Asked to resume what is whole already.
        if(code == 416 && from)
        {
            disconnect(&c);
            free(location);
            result->resumed = true;
            result->length  = from;
            return HTTP_OK;
        }

        if(code != 200 && code != 206)
        {
            char text[32];

            disconnect(&c);
            free(location);
            snprintf(text, sizeof(text), "%d", code);
            return fail(result, HTTP_STATUS, "The server answered with error %s", text);
        }

        result->resumed = code == 206;
        result->length  = code == 206 ? range_total : length != UINT64_MAX ? length : 0;

        status = is_chunked ? chunked(&c, sink, context, result) : body(&c, length, sink, context, result);
        disconnect(&c);
        free(location);
        return status;
    }

    free(location);
    return fail(result, HTTP_PROTOCOL, "%s redirects too many times", address);
}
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
 * @file nettest.c
 * @brief Checks the socket system calls: NETTEST HTTP host, NETTEST DNS server name, NETTEST ECHO port.
 *
 * HTTP connects to the host's port 80, sends a GET for / and shows the status line and the bytes that came. DNS
 * sends an A query for the name to the server over a UDP socket and shows the addresses in the answer. ECHO listens
 * on the port and sends back what each connection sends until it ends, for three connections, polling with a
 * timeout between them. Each says "NETTEST: passed" or why it failed.
 */

#include <dos64/dos64.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(const char *what, int64_t error)
{
    printf("NETTEST: %s failed, error %lld\n", what, (long long)-error);
    return 1;
}

static bool address_of(const char *name, uint32_t *address)
{
    int64_t n = dos64_net_resolve(name, address, 1);

    if(n != 1) printf("NETTEST: cannot resolve %s (%lld)\n", name, (long long)-n);

    return n == 1;
}

static int http(const char *host)
{
    uint32_t address;

    if(!address_of(host, &address)) return 1;

    int64_t s = dos64_socket(DOS64_SOCKET_STREAM);

    if(s < 0) return fail("socket", s);

    dos64_set_socket_option(s, DOS64_SOCKET_TIMEOUT, 10000);

    int64_t r = dos64_connect(s, address, 80);

    if(r < 0) return fail("connect", r);

    char request[256];
    int  length = snprintf(request, sizeof(request), "GET / HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", host);

    if((r = dos64_send(s, request, (size_t)length)) != length) return fail("send", r);

    static char response[65536];
    size_t      total = 0;

    while((r = dos64_receive(s, response + total, sizeof(response) - 1 - total)) > 0) total += (size_t)r;

    if(r < 0) return fail("receive", r);

    response[total] = '\0';

    char *end = strstr(response, "\r\n");

    if(end) *end = '\0';

    printf("NETTEST: %s answered \"%s\", %u bytes\n", host, response, (unsigned)total);
    dos64_close_socket(s);

    if(strncmp(response, "HTTP/1.", 7) != 0) return fail("HTTP", 0);

    puts("NETTEST: passed");
    return 0;
}

static int dns(const char *server_name, const char *name)
{
    uint32_t server;

    if(!address_of(server_name, &server)) return 1;

    int64_t s = dos64_socket(DOS64_SOCKET_DATAGRAM);

    if(s < 0) return fail("socket", s);

    dos64_set_socket_option(s, DOS64_SOCKET_TIMEOUT, 5000);

    // RFC 1035: a header, then the name's labels, A and IN.
    uint8_t query[300] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    size_t  at         = 12;

    for(const char *p = name; *p;)
    {
        const char *dot   = strchr(p, '.');
        size_t      label = dot ? (size_t)(dot - p) : strlen(p);

        query[at++] = (uint8_t)label;
        memcpy(query + at, p, label);
        at += label;
        p += label + (dot ? 1 : 0);
    }

    query[at++] = 0;
    query[at++] = 0;
    query[at++] = 1;
    query[at++] = 0;
    query[at++] = 1;

    int64_t r = dos64_send_to(s, query, at, server, 53);

    if(r != (int64_t)at) return fail("send_to", r);

    uint8_t        answer[512];
    dos64_net_peer from;

    if((r = dos64_receive_from(s, answer, sizeof(answer), &from)) < 12) return fail("receive_from", r);

    if(from.address != server || from.port != 53 || answer[0] != 0x12 || answer[1] != 0x34)
        return fail("matching the answer", 0);

    printf("NETTEST: %u answers for %s from port %u\n", answer[6] << 8 | answer[7], name, from.port);
    dos64_close_socket(s);

    if((answer[3] & 15) != 0 || (answer[6] << 8 | answer[7]) == 0) return fail("DNS", 0);

    puts("NETTEST: passed");
    return 0;
}

static int echo(uint16_t port)
{
    int64_t listener = dos64_socket(DOS64_SOCKET_STREAM), r;

    if(listener < 0) return fail("socket", listener);

    if((r = dos64_bind(listener, port)) < 0) return fail("bind", r);

    if((r = dos64_listen(listener, 2)) < 0) return fail("listen", r);

    printf("NETTEST: echoing on port %u\n", port);

    for(int served = 0; served < 3;)
    {
        dos64_net_poll wait = {(int32_t)listener, DOS64_POLL_READ, 0};

        if((r = dos64_poll(&wait, 1, 60000)) < 0) return fail("poll", r);

        if(r == 0)
        {
            puts("NETTEST: nobody came for a minute");
            return 1;
        }

        dos64_net_peer peer;
        int64_t        s = dos64_accept(listener, &peer);

        if(s < 0) return fail("accept", s);

        printf("NETTEST: connection from %u.%u.%u.%u:%u\n", peer.address >> 24, peer.address >> 16 & 255,
               peer.address >> 8 & 255, peer.address & 255, peer.port);

        char   buffer[4096];
        size_t total = 0;

        while((r = dos64_receive(s, buffer, sizeof(buffer))) > 0)
        {
            total += (size_t)r;

            int64_t w = dos64_send(s, buffer, (size_t)r);

            if(w != r) return fail("send", w);
        }

        if(r < 0) return fail("receive", r);

        printf("NETTEST: echoed %u bytes\n", (unsigned)total);
        dos64_close_socket(s);
        served++;
    }

    dos64_close_socket(listener);
    puts("NETTEST: passed");
    return 0;
}

int main(int argc, char **argv)
{
    if(argc == 3 && !strcmp(argv[1], "HTTP")) return http(argv[2]);

    if(argc == 4 && !strcmp(argv[1], "DNS")) return dns(argv[2], argv[3]);

    if(argc == 3 && !strcmp(argv[1], "ECHO")) return echo((uint16_t)atoi(argv[2]));

    puts("Usage: NETTEST HTTP host | NETTEST DNS server name | NETTEST ECHO port");
    return 1;
}
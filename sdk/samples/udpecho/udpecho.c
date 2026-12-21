// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file udpecho.c
 * @brief UDP with DOS64's sockets: an echo server, which sends each datagram back to whoever sent it, any number of
 * clients at once; and its client, which sends datagrams and times each answer, trying again when one is lost.
 *
 * UDPECHO /S [port] serves until a key is pressed; UDPECHO host [port] [text] is the client. The port is 7, echo's.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

static int serve(uint16_t port)
{
    int64_t s = dos64_socket(DOS64_SOCKET_DATAGRAM);

    if(s < 0 || dos64_bind(s, port) < 0)
    {
        printf("Cannot use UDP port %u\n", port);
        return 1;
    }

    // A datagram socket needs no connection: each datagram says where it came from, and the answer goes there.
    printf("Echoing on UDP port %u; press a key to stop.\n", port);

    while(!dos64_console_status())
    {
        dos64_net_poll poll = {(int32_t)s, DOS64_POLL_READ, 0};

        if(dos64_poll(&poll, 1, 100) <= 0) continue;

        char           buffer[1500];
        dos64_net_peer from;
        int64_t        got = dos64_receive_from(s, buffer, sizeof(buffer), &from);

        if(got < 0) continue;

        printf("%lld bytes from %u.%u.%u.%u:%u\n", (long long)got, from.address >> 24, from.address >> 16 & 255,
               from.address >> 8 & 255, from.address & 255, from.port);
        dos64_send_to(s, buffer, (size_t)got, from.address, from.port);
    }

    dos64_console_read(0);
    dos64_close_socket(s);

    return 0;
}

static int client(const char *host, uint16_t port, const char *text)
{
    uint32_t address;

    if(dos64_net_resolve(host, &address, 1) <= 0)
    {
        printf("Cannot find %s\n", host);
        return 1;
    }

    // Bound to port 0, the socket gets a port of its own, which the server answers to.
    int64_t s = dos64_socket(DOS64_SOCKET_DATAGRAM);

    dos64_bind(s, 0);

    int answered = 0;

    for(int i = 1; i <= 4; i++)
    {
        char datagram[256];

        snprintf(datagram, sizeof(datagram), "%d: %s", i, text);

        int64_t started = dos64_microseconds();

        dos64_send_to(s, datagram, strlen(datagram), address, port);

        // UDP does not resend what is lost: the client waits a second for the answer, then goes on.
        dos64_net_poll poll = {(int32_t)s, DOS64_POLL_READ, 0};

        if(dos64_poll(&poll, 1, 1000) <= 0)
        {
            printf("%s: no answer\n", datagram);
            continue;
        }

        char           echo[256];
        dos64_net_peer from;
        int64_t        got = dos64_receive_from(s, echo, sizeof(echo) - 1, &from);

        if(got < 0) continue;

        echo[got] = 0;
        printf("%s: answered in %lld microseconds\n", echo, (long long)(dos64_microseconds() - started));
        answered++;
    }

    dos64_close_socket(s);

    return answered ? 0 : 1;
}

int main(int argc, char **argv)
{
    if(argc > 1 && !dos64_stricmp(argv[1], "/S")) return serve((uint16_t)(argc > 2 ? atoi(argv[2]) : 7));

    if(argc > 1)
        return client(argv[1], (uint16_t)(argc > 2 ? atoi(argv[2]) : 7), argc > 3 ? argv[3] : "Hello from DOS64!");

    printf("UDPECHO /S [port]             serves\n");
    printf("UDPECHO host [port] [text]    sends text to a server\n");

    return 0;
}
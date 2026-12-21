// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tcpecho.c
 * @brief TCP with DOS64's sockets: an echo server, which sends back what each client sends it, serving several at
 * once with dos64_poll(); and its client, which sends a line and shows what comes back, and how long it took.
 *
 * TCPECHO /S [port] serves until a key is pressed; TCPECHO host [port] [text] is the client. The port is 7, echo's.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define CLIENTS 8  ///< Served at once at most.

static void show_peer(const char *what, const dos64_net_peer *peer)
{
    printf("%s %u.%u.%u.%u:%u\n", what, peer->address >> 24, peer->address >> 16 & 255, peer->address >> 8 & 255,
           peer->address & 255, peer->port);
}

static int serve(uint16_t port)
{
    int64_t listener = dos64_socket(DOS64_SOCKET_STREAM);

    if(listener < 0 || dos64_bind(listener, port) < 0 || dos64_listen(listener, CLIENTS) < 0)
    {
        printf("Cannot listen on port %u\n", port);
        return 1;
    }

    printf("Echoing on TCP port %u; press a key to stop.\n", port);

    // The sockets polled: the listener first, then a client in each other entry, -1 for none.
    dos64_net_poll polled[1 + CLIENTS];

    polled[0] = (dos64_net_poll){(int32_t)listener, DOS64_POLL_READ, 0};

    for(int i = 1; i <= CLIENTS; i++) polled[i] = (dos64_net_poll){-1, DOS64_POLL_READ, 0};

    while(!dos64_console_status())
    {
        // A tenth of a second at most, to look at the keyboard between waits. Sockets of -1 are left out.
        dos64_net_poll ready[1 + CLIENTS];
        int            slots[1 + CLIENTS], count = 0;

        for(int i = 0; i <= CLIENTS; i++)
            if(polled[i].socket >= 0)
            {
                slots[count]   = i;
                ready[count++] = polled[i];
            }

        if(dos64_poll(ready, (size_t)count, 100) <= 0) continue;

        for(int j = 0; j < count; j++)
        {
            int i = slots[j];

            if(!ready[j].revents) continue;

            if(i == 0)
            {
                // A connection to accept, into a free entry.
                dos64_net_peer peer;
                int64_t        client = dos64_accept(listener, &peer);
                int            slot   = 1;

                while(slot <= CLIENTS && polled[slot].socket >= 0) slot++;

                if(client < 0) continue;

                if(slot > CLIENTS)
                {
                    dos64_close_socket(client);
                    continue;
                }

                polled[slot].socket = (int32_t)client;
                show_peer("Connection from", &peer);
                continue;
            }

            // Data, or the end of the client's stream, which reads as 0 bytes.
            char    buffer[1024];
            int64_t got = dos64_receive(polled[i].socket, buffer, sizeof(buffer));

            if(got <= 0)
            {
                printf("Client %d left\n", i);
                dos64_close_socket(polled[i].socket);
                polled[i].socket = -1;
                continue;
            }

            dos64_send(polled[i].socket, buffer, (size_t)got);
        }
    }

    dos64_console_read(0);

    for(int i = 0; i <= CLIENTS; i++)
        if(polled[i].socket >= 0) dos64_close_socket(polled[i].socket);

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

    int64_t s = dos64_socket(DOS64_SOCKET_STREAM);

    // Calls wait at most 5 seconds for an answer, rather than for ever.
    dos64_set_socket_option(s, DOS64_SOCKET_TIMEOUT, 5000);

    int64_t started = dos64_microseconds();

    if(dos64_connect(s, address, port) < 0)
    {
        printf("Cannot connect to %s port %u\n", host, port);
        return 1;
    }

    dos64_send(s, text, strlen(text));
    printf("Sent:     %s\n", text);

    // What comes back may come in parts: it is read until all of it has.
    char   echo[256];
    size_t length = 0;

    while(length < strlen(text) && length < sizeof(echo) - 1)
    {
        int64_t got = dos64_receive(s, echo + length, sizeof(echo) - 1 - length);

        if(got <= 0) break;

        length += (size_t)got;
    }

    echo[length] = 0;
    printf("Received: %s\n", echo);
    printf("in %lld microseconds\n", (long long)(dos64_microseconds() - started));

    dos64_shutdown(s);
    dos64_close_socket(s);

    return length == strlen(text) ? 0 : 1;
}

int main(int argc, char **argv)
{
    if(argc > 1 && !dos64_stricmp(argv[1], "/S")) return serve((uint16_t)(argc > 2 ? atoi(argv[2]) : 7));

    if(argc > 1)
        return client(argv[1], (uint16_t)(argc > 2 ? atoi(argv[2]) : 7), argc > 3 ? argv[3] : "Hello from DOS64!");

    printf("TCPECHO /S [port]             serves\n");
    printf("TCPECHO host [port] [text]    sends text to a server\n");

    return 0;
}
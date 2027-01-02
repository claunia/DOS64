// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file sdl3nettest.c
 * @brief SDL_net 3's names, datagrams, streams, server and waits on DOS64: SDL3NET host udp-port tcp-port listen-port.
 *
 * The host, at a dotted address, echoes the UDP datagrams sent to udp-port, and on tcp-port a 32-bit length in network
 * order and the bytes after it, then closes. While the test listens on listen-port, the host connects to it, sends
 * "hello" and reads "world". tests/lemu/sdk-libraries/sdl2-net-peer.py is that host, as SDL_net 2's test has it.
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_net/SDL_net.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BULK 300000

#define CHECK(what)                                                                            \
    do                                                                                         \
    {                                                                                          \
        if(!(what))                                                                            \
        {                                                                                      \
            printf("sdl3nettest: line %d failed: %s (%s)\n", __LINE__, #what, SDL_GetError()); \
            return 1;                                                                          \
        }                                                                                      \
    } while(0)

/** Counts the turns it has while the test waits for the network. */
static SDL_AtomicInt turns, counting;

static int SDLCALL count_turns(void *unused)
{
    (void)unused;

    while(SDL_GetAtomicInt(&counting))
    {
        SDL_AddAtomicInt(&turns, 1);
        SDL_Delay(10);
    }

    return 0;
}

typedef struct
{
    NET_StreamSocket *socket;
    Uint8            *bytes;
    int               total;
} reception;

/** Receives BULK bytes on a thread of its own, waiting for them before they are sent. */
static int SDLCALL receive_bulk(void *data)
{
    reception *r = data;

    while(r->total < BULK)
    {
        void *one = r->socket;

        if(NET_WaitUntilInputAvailable(&one, 1, -1) < 0) break;

        int n = NET_ReadFromStreamSocket(r->socket, r->bytes + r->total, BULK - r->total);

        if(n < 0) break;

        r->total += n;
    }

    return 0;
}

/** Resolves a name and waits for it. */
static NET_Address *resolve(const char *name)
{
    NET_Address *address = NET_ResolveHostname(name);

    if(address && NET_WaitUntilResolved(address, 10000) != NET_SUCCESS)
    {
        NET_UnrefAddress(address);
        return NULL;
    }

    return address;
}

/** Waits for the network card's address, which DHCP may still be getting: the address, or NULL. */
static NET_Address *local_address(void)
{
    for(int tries = 0; tries < 300; tries++)
    {
        int           count;
        NET_Address **all = NET_GetLocalAddresses(&count);
        NET_Address  *one = all && count > 0 ? NET_RefAddress(all[0]) : NULL;

        NET_FreeLocalAddresses(all);

        if(one) return one;

        SDL_Delay(100);
    }

    return NULL;
}

static int names(NET_Address *host, const char *text)
{
    int          length = 0;
    const Uint8 *bytes  = NET_GetAddressBytes(host, &length);
    unsigned     a, b, c, d;

    CHECK(sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) == 4);
    CHECK(bytes && length == 4 && bytes[0] == a && bytes[1] == b && bytes[2] == c && bytes[3] == d);
    CHECK(strcmp(NET_GetAddressString(host), text) == 0);

    NET_Address *same = resolve(text), *other = resolve("192.0.2.1");

    CHECK(same && other);
    CHECK(NET_CompareAddresses(host, same) == 0);
    CHECK(NET_CompareAddresses(host, other) != 0);
    NET_UnrefAddress(same);
    NET_UnrefAddress(other);
    return 0;
}

static int datagrams(NET_Address *host, Uint16 port)
{
    SDL_PropertiesID props = SDL_CreateProperties();

    SDL_SetBooleanProperty(props, NET_PROP_DATAGRAM_SOCKET_ALLOW_BROADCAST_BOOLEAN, true);

    NET_DatagramSocket *sock = NET_CreateDatagramSocket(NULL, 0, props);

    SDL_DestroyProperties(props);
    CHECK(sock);

    void         *one  = sock;
    NET_Datagram *came = NULL;

    // Nothing has come: the wait lasts its time, with the other thread running meanwhile.
    SDL_SetAtomicInt(&counting, 1);

    SDL_Thread *counter = SDL_CreateThread(count_turns, "turns", NULL);

    CHECK(counter);

    Uint64 start = SDL_GetTicks();

    CHECK(NET_WaitUntilInputAvailable(&one, 1, 300) == 0);
    // DOS64 counts whole milliseconds, so that a wait can end part of one early by SDL's finer clock.
    CHECK(SDL_GetTicks() - start >= 290);
    CHECK(SDL_GetAtomicInt(&turns) >= 10);
    SDL_SetAtomicInt(&counting, 0);
    SDL_WaitThread(counter, NULL);
    CHECK(NET_ReceiveDatagram(sock, &came) && came == NULL);

    Uint8 sent[1400];

    for(int i = 0; i < 1400; i++) sent[i] = (Uint8)(i * 7);

    CHECK(NET_SendDatagram(sock, host, port, sent, 1400));
    CHECK(NET_WaitUntilInputAvailable(&one, 1, 10000) == 1);
    CHECK(NET_ReceiveDatagram(sock, &came) && came);
    CHECK(came->buflen == 1400 && memcmp(came->buf, sent, 1400) == 0);
    CHECK(came->port == port && NET_CompareAddresses(came->addr, host) == 0);
    NET_DestroyDatagram(came);

    // To every computer of the card's network.
    CHECK(NET_SendDatagram(sock, NULL, port, sent, 100));
    NET_DestroyDatagramSocket(sock);
    return 0;
}

static int client(NET_Address *host, Uint16 port)
{
    NET_StreamSocket *sock = NET_CreateClient(host, port, 0);

    CHECK(sock);
    CHECK(NET_WaitUntilConnected(sock, 10000) == NET_SUCCESS);

    Uint8 *sent = malloc(BULK), *got = malloc(BULK),
          length[4] = {BULK >> 24, BULK >> 16 & 255, BULK >> 8 & 255, BULK & 255};

    CHECK(sent && got);

    for(int i = 0; i < BULK; i++) sent[i] = (Uint8)(i * 31 >> 3);

    // A thread waits for the bytes before they are sent: were the other threads stopped, they never would be.
    reception   r      = {sock, got, 0};
    SDL_Thread *thread = SDL_CreateThread(receive_bulk, "receive", &r);

    CHECK(thread);
    SDL_Delay(100);
    CHECK(r.total == 0);
    CHECK(NET_WriteToStreamSocket(sock, length, 4));
    CHECK(NET_WriteToStreamSocket(sock, sent, BULK));
    CHECK(NET_WaitUntilStreamSocketDrained(sock, 10000) == 0);
    SDL_WaitThread(thread, NULL);
    CHECK(r.total == BULK && memcmp(sent, got, BULK) == 0);

    // The host closed its end.
    void *one = sock;

    CHECK(NET_WaitUntilInputAvailable(&one, 1, 10000) == 1);
    CHECK(NET_ReadFromStreamSocket(sock, got, 1) < 0);
    NET_DestroyStreamSocket(sock);
    free(sent);
    free(got);

    // Nothing listens on port 1.
    CHECK((sock = NET_CreateClient(host, 1, 0)) != NULL);
    CHECK(NET_WaitUntilConnected(sock, 10000) == NET_FAILURE);
    NET_DestroyStreamSocket(sock);
    return 0;
}

static int server(Uint16 port, NET_Address *local)
{
    // An address the card does not have is not widened to every one of them.
    NET_Address *loopback = resolve("127.0.0.1");

    CHECK(loopback);
    CHECK(NET_CreateServer(loopback, port, 0) == NULL);
    CHECK(NET_CreateDatagramSocket(loopback, 0, 0) == NULL);
    NET_UnrefAddress(loopback);

    NET_Server       *listener = NET_CreateServer(local, port, 0);
    NET_StreamSocket *sock     = NULL;

    CHECK(listener);
    CHECK(NET_AcceptClient(listener, &sock) && sock == NULL);

    void *one = listener;

    CHECK(NET_WaitUntilInputAvailable(&one, 1, 60000) == 1);
    CHECK(NET_AcceptClient(listener, &sock) && sock);

    NET_Address *peer = NET_GetStreamSocketAddress(sock);

    CHECK(peer && NET_GetAddressString(peer));
    NET_UnrefAddress(peer);

    char word[5];
    int  total = 0;

    one = sock;

    while(total < 5)
    {
        CHECK(NET_WaitUntilInputAvailable(&one, 1, 10000) == 1);

        int n = NET_ReadFromStreamSocket(sock, word + total, 5 - total);

        CHECK(n >= 0);
        total += n;
    }

    CHECK(memcmp(word, "hello", 5) == 0);
    CHECK(NET_WriteToStreamSocket(sock, "world", 5));
    CHECK(NET_WaitUntilStreamSocketDrained(sock, 10000) == 0);
    NET_DestroyStreamSocket(sock);
    NET_DestroyServer(listener);

    // A server can start again at once: once the host has closed too, only TIME-WAIT holds the port.
    SDL_Delay(1000);
    CHECK((listener = NET_CreateServer(NULL, port, 0)) != NULL);
    NET_DestroyServer(listener);
    return 0;
}

int main(int argc, char **argv)
{
    if(argc != 5)
    {
        puts("Usage: SDL3NET host udp-port tcp-port listen-port");
        return 2;
    }

    CHECK(NET_Init());

    NET_Address *local = local_address();

    CHECK(local);

    int version = NET_Version();

    printf("sdl3nettest: SDL_net %d.%d.%d at %s\n", SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version),
           SDL_VERSIONNUM_MICRO(version), NET_GetAddressString(local));

    NET_Address *host = resolve(argv[1]);

    CHECK(host);

    if(names(host, argv[1]) || datagrams(host, (Uint16)atoi(argv[2])) || client(host, (Uint16)atoi(argv[3])) ||
       server((Uint16)atoi(argv[4]), local))
        return 1;

    NET_UnrefAddress(host);
    NET_UnrefAddress(local);
    NET_Quit();
    puts("sdl3nettest: ok");
    return 0;
}
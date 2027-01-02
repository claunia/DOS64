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
 * @file sdl2nettest.c
 * @brief SDL_net's names, TCP, UDP and socket sets on DOS64: SDL2NET host udp-port tcp-port listen-port.
 *
 * The host, at a dotted address, echoes the UDP datagrams sent to udp-port, and on tcp-port a 32-bit length in network
 * order and the bytes after it, then closes. While the test listens on listen-port, the host connects to it, sends
 * "hello" and reads "world". tests/lemu/sdk-libraries/sdl2-net-peer.py is that host.
 */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <SDL2/SDL_net.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BULK 300000

#define CHECK(what)                                                                               \
    do                                                                                            \
    {                                                                                             \
        if(!(what))                                                                               \
        {                                                                                         \
            printf("sdl2nettest: line %d failed: %s (%s)\n", __LINE__, #what, SDLNet_GetError()); \
            return 1;                                                                             \
        }                                                                                         \
    } while(0)

/** Waits for the network card's address, which DHCP may still be getting. */
static int local_address(IPaddress *address)
{
    IPaddress found[4];

    for(int tries = 0; tries < 300; tries++)
    {
        if(SDLNet_GetLocalAddresses(found, 4) > 0)
        {
            *address = found[0];
            return 1;
        }

        SDL_Delay(100);
    }

    return 0;
}

/** Counts the turns it has while the test waits for the network. */
static SDL_atomic_t turns, counting;

static int SDLCALL count_turns(void *unused)
{
    (void)unused;

    while(SDL_AtomicGet(&counting))
    {
        SDL_AtomicAdd(&turns, 1);
        SDL_Delay(10);
    }

    return 0;
}

typedef struct
{
    TCPsocket socket;
    Uint8    *bytes;
    int       total;
} reception;

/** Receives BULK bytes on a thread of its own, waiting for them before they are sent. */
static int SDLCALL receive_bulk(void *data)
{
    reception *r = data;
    int        n;

    while(r->total < BULK && (n = SDLNet_TCP_Recv(r->socket, r->bytes + r->total, BULK - r->total)) > 0) r->total += n;

    return 0;
}

static int names(const char *host)
{
    IPaddress ip;

    CHECK(SDLNet_ResolveHost(&ip, host, 0x1234) == 0);
    CHECK(SDL_SwapBE16(ip.port) == 0x1234);
    CHECK(strcmp(SDLNet_ResolveIP(&ip), host) == 0);
    CHECK(SDLNet_ResolveHost(&ip, NULL, 80) == 0 && ip.host == INADDR_ANY);
    return 0;
}

static int udp(const char *host, Uint16 port)
{
    UDPsocket        sock = SDLNet_UDP_Open(0);
    SDLNet_SocketSet set  = SDLNet_AllocSocketSet(1);
    UDPpacket       *out = SDLNet_AllocPacket(1400), *in = SDLNet_AllocPacket(1400);
    IPaddress        peer;

    CHECK(sock && set && out && in);
    CHECK(SDLNet_UDP_GetPeerAddress(sock, -1)->port != 0);
    CHECK(SDLNet_UDP_AddSocket(set, sock) == 1);
    CHECK(SDLNet_ResolveHost(&peer, host, port) == 0);

    // Nothing has come: the set waits its time out, and nothing is received.
    SDL_AtomicSet(&counting, 1);

    SDL_Thread *counter = SDL_CreateThread(count_turns, "turns", NULL);

    CHECK(counter);

    Uint32 start = SDL_GetTicks();

    CHECK(SDLNet_CheckSockets(set, 300) == 0);
    // DOS64 counts whole milliseconds, so that a wait can end part of one early by SDL's finer clock.
    CHECK(SDL_GetTicks() - start >= 290);
    // The other thread ran meanwhile.
    CHECK(SDL_AtomicGet(&turns) >= 10);
    SDL_AtomicSet(&counting, 0);
    SDL_WaitThread(counter, NULL);
    CHECK(SDLNet_UDP_Recv(sock, in) == 0);

    int channel = SDLNet_UDP_Bind(sock, -1, &peer);

    CHECK(channel >= 0);

    for(int i = 0; i < 1400; i++) out->data[i] = (Uint8)(i * 7);

    out->len = 1400;
    CHECK(SDLNet_UDP_Send(sock, channel, out) == 1 && out->status == 1400);
    CHECK(SDLNet_CheckSockets(set, 10000) == 1);
    CHECK(SDLNet_SocketReady(sock));
    CHECK(SDLNet_UDP_Recv(sock, in) == 1);
    CHECK(in->channel == channel && in->len == 1400 && memcmp(in->data, out->data, 1400) == 0);
    CHECK(in->address.host == peer.host && in->address.port == peer.port);
    CHECK(!SDLNet_SocketReady(sock));

    // By the packet's own address, with no channel.
    out->address = peer;
    out->len     = 5;
    CHECK(SDLNet_UDP_Send(sock, -1, out) == 1);
    CHECK(SDLNet_CheckSockets(set, 10000) == 1);
    CHECK(SDLNet_UDP_Recv(sock, in) == 1 && in->len == 5);

    CHECK(SDLNet_UDP_DelSocket(set, sock) == 0);
    SDLNet_FreePacket(out);
    SDLNet_FreePacket(in);
    SDLNet_FreeSocketSet(set);
    SDLNet_UDP_Close(sock);
    return 0;
}

static int client(const char *host, Uint16 port)
{
    IPaddress ip;

    CHECK(SDLNet_ResolveHost(&ip, host, port) == 0);

    TCPsocket        sock = SDLNet_TCP_Open(&ip);
    SDLNet_SocketSet set  = SDLNet_AllocSocketSet(1);
    Uint8           *sent = malloc(BULK), *got = malloc(BULK), length[4];

    CHECK(sock && set && sent && got);
    CHECK(SDLNet_TCP_GetPeerAddress(sock)->host == ip.host && SDLNet_TCP_GetPeerAddress(sock)->port == ip.port);
    CHECK(SDLNet_TCP_AddSocket(set, sock) == 1);

    for(int i = 0; i < BULK; i++) sent[i] = (Uint8)(i * 31 >> 3);

    // A thread waits for the bytes before they are sent: were the other threads stopped, they never would be.
    reception   r      = {sock, got, 0};
    SDL_Thread *thread = SDL_CreateThread(receive_bulk, "receive", &r);

    CHECK(thread);
    SDL_Delay(100);
    CHECK(r.total == 0);
    SDLNet_Write32(BULK, length);
    CHECK(SDLNet_TCP_Send(sock, length, 4) == 4);
    CHECK(SDLNet_TCP_Send(sock, sent, BULK) == BULK);
    SDL_WaitThread(thread, NULL);
    CHECK(r.total == BULK);

    CHECK(memcmp(sent, got, BULK) == 0);

    // The host closed its end: the socket is ready to be read, and gives nothing.
    CHECK(SDLNet_CheckSockets(set, 10000) == 1);
    CHECK(SDLNet_TCP_Recv(sock, got, 1) == 0);

    SDLNet_FreeSocketSet(set);
    SDLNet_TCP_Close(sock);
    free(sent);
    free(got);

    // Nothing listens on port 1.
    CHECK(SDLNet_ResolveHost(&ip, host, 1) == 0);
    CHECK(SDLNet_TCP_Open(&ip) == NULL);
    return 0;
}

static int server(Uint16 port, const IPaddress *local)
{
    IPaddress ip;

    // An address the card does not have is not widened to every one of them.
    ip.host = SDL_SwapBE32(INADDR_LOOPBACK);
    ip.port = SDL_SwapBE16(port);
    CHECK(SDLNet_TCP_OpenServer(&ip) == NULL);

    ip.host = local->host;

    TCPsocket        listener = SDLNet_TCP_OpenServer(&ip);
    SDLNet_SocketSet set      = SDLNet_AllocSocketSet(2);

    CHECK(listener && set);
    CHECK(SDLNet_TCP_GetPeerAddress(listener) == NULL);
    CHECK(SDLNet_TCP_Accept(listener) == NULL);
    CHECK(SDLNet_TCP_AddSocket(set, listener) == 1);
    CHECK(SDLNet_CheckSockets(set, 60000) == 1 && SDLNet_SocketReady(listener));

    TCPsocket sock = SDLNet_TCP_Accept(listener);
    char      word[5];
    int       total = 0, n;

    CHECK(sock && SDLNet_TCP_GetPeerAddress(sock)->port != 0);

    while(total < 5)
    {
        n = SDLNet_TCP_Recv(sock, word + total, 5 - total);
        CHECK(n > 0);
        total += n;
    }

    CHECK(memcmp(word, "hello", 5) == 0);
    CHECK(SDLNet_TCP_Send(sock, "world", 5) == 5);

    SDLNet_TCP_Close(sock);
    SDLNet_TCP_Close(listener);
    SDLNet_FreeSocketSet(set);

    // A server can start again at once: once the host has closed too, only TIME-WAIT holds the port.
    SDL_Delay(1000);
    listener = SDLNet_TCP_OpenServer(&ip);
    CHECK(listener);
    SDLNet_TCP_Close(listener);
    return 0;
}

int main(int argc, char **argv)
{
    IPaddress local;

    if(argc != 5)
    {
        puts("Usage: SDL2NET host udp-port tcp-port listen-port");
        return 2;
    }

    CHECK(SDLNet_Init() == 0);

    const SDLNet_version *version = SDLNet_Linked_Version();

    CHECK(local_address(&local));
    printf("sdl2nettest: SDL_net %u.%u.%u at %s\n", version->major, version->minor, version->patch,
           SDLNet_ResolveIP(&local));

    if(names(argv[1]) || udp(argv[1], (Uint16)atoi(argv[2])) || client(argv[1], (Uint16)atoi(argv[3])) ||
       server((Uint16)atoi(argv[4]), &local))
        return 1;

    SDLNet_Quit();
    puts("sdl2nettest: ok");
    return 0;
}
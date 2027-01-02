// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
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
 * @brief Checks the network system calls: NETTEST HTTP host, DNS server name, ECHO port, PORT, LOOPBACK address,
 * MANY, MULTICAST, PACKET address.
 *
 * HTTP connects to the host's port 80, sends a GET for / and shows the status line and the bytes that came. DNS
 * sends an A query for the name to the server over a UDP socket and shows the addresses in the answer. ECHO listens
 * on the port and sends back what each connection sends until it ends, for three connections, polling with a
 * timeout between them. PORT binds two stream sockets to port 0 and listens on each, and each must have a port of its
 * own. LOOPBACK talks to itself at the address, one of this computer's or localhost: a stream and datagrams each way,
 * and a connection to a port nobody listens on, which is refused. MANY holds 300 connections to itself open and waits
 * for all of them at once. MULTICAST joins 239.1.2.3 on port 7200, sends to it,
 * and receives its own datagram and that of tests/lemu/m15-network/multicast-peer.py, then leaves. PACKET opens a
 * packet channel on the first card and asks with ARP, as 10.0.2.16, for the address's card: the host's through the
 * wire, or DOS64's own, whose stack answers inside the computer. Each says "NETTEST: passed" or why it failed.
 */

#include <dos64.h>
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

static int any_port(void)
{
    uint16_t ports[2];

    for(int i = 0; i < 2; i++)
    {
        int64_t s = dos64_socket(DOS64_SOCKET_STREAM), r;

        if(s < 0) return fail("socket", s);

        if((r = dos64_bind(s, 0)) < 0) return fail("bind", r);

        if((r = dos64_listen(s, 2)) < 0) return fail("listen", r);

        dos64_net_socket_info info = {.size = sizeof(info)};

        if((r = dos64_socket_info(s, &info)) < 0) return fail("socket_info", r);

        ports[i] = info.local.port;
    }

    printf("NETTEST: given ports %u and %u\n", ports[0], ports[1]);

    if(!ports[0] || !ports[1] || ports[0] == ports[1]) return fail("a port of its own", 0);

    puts("NETTEST: passed");
    return 0;
}

static int loopback(const char *name)
{
    uint32_t address;

    if(!address_of(name, &address)) return 1;

    static uint8_t sent[100000], got[100000];

    for(size_t i = 0; i < sizeof(sent); i++) sent[i] = (uint8_t)(i * 31 >> 3);

    int64_t listener = dos64_socket(DOS64_SOCKET_STREAM), client = dos64_socket(DOS64_SOCKET_STREAM), r;

    if(listener < 0 || client < 0) return fail("socket", listener < 0 ? listener : client);

    if((r = dos64_bind(listener, 7100)) < 0) return fail("bind", r);

    if((r = dos64_listen(listener, 2)) < 0) return fail("listen", r);

    dos64_set_socket_option(client, DOS64_SOCKET_TIMEOUT, 10000);

    if((r = dos64_connect(client, address, 7100)) < 0) return fail("connect", r);

    dos64_net_peer peer;
    int64_t        server = dos64_accept(listener, &peer);

    if(server < 0) return fail("accept", server);

    dos64_set_socket_option(server, DOS64_SOCKET_TIMEOUT, 10000);

    if((r = dos64_send(client, sent, sizeof(sent))) != (int64_t)sizeof(sent)) return fail("send", r);

    size_t total = 0;

    while(total < sizeof(got) && (r = dos64_receive(server, got + total, sizeof(got) - total)) > 0) total += (size_t)r;

    if(total != sizeof(sent) || memcmp(sent, got, total)) return fail("receiving the stream", r);

    printf("NETTEST: %u bytes by TCP from %u.%u.%u.%u\n", (unsigned)total, peer.address >> 24, peer.address >> 16 & 255,
           peer.address >> 8 & 255, peer.address & 255);
    dos64_close_socket(server);
    dos64_close_socket(client);
    dos64_close_socket(listener);

    // Nobody listens on this one.
    if((client = dos64_socket(DOS64_SOCKET_STREAM)) < 0) return fail("socket", client);

    dos64_set_socket_option(client, DOS64_SOCKET_TIMEOUT, 10000);

    if((r = dos64_connect(client, address, 7101)) != -DOS64_E_CONNECTION_REFUSED) return fail("being refused", r);

    dos64_close_socket(client);

    int64_t one = dos64_socket(DOS64_SOCKET_DATAGRAM), other = dos64_socket(DOS64_SOCKET_DATAGRAM);

    if(one < 0 || other < 0) return fail("socket", one < 0 ? one : other);

    if((r = dos64_bind(other, 7102)) < 0) return fail("bind", r);

    dos64_set_socket_option(one, DOS64_SOCKET_TIMEOUT, 5000);
    dos64_set_socket_option(other, DOS64_SOCKET_TIMEOUT, 5000);

    // Larger than any card's MTU.
    if((r = dos64_send_to(one, sent, 40000, address, 7102)) != 40000) return fail("send_to", r);

    if((r = dos64_receive_from(other, got, sizeof(got), &peer)) != 40000 || memcmp(sent, got, 40000))
        return fail("receive_from", r);

    if((r = dos64_send_to(other, "back", 4, peer.address, peer.port)) != 4) return fail("answering", r);

    if((r = dos64_receive_from(one, got, sizeof(got), &peer)) != 4 || memcmp(got, "back", 4) || peer.port != 7102)
        return fail("the answer", r);

    puts("NETTEST: 40000 bytes by UDP and an answer");
    puts("NETTEST: passed");
    return 0;
}

/* Hundreds of connections of the program to itself, open at once and waited for in one call. */
static int many(void)
{
    enum
    {
        PAIRS = 300
    };

    static int64_t        client[PAIRS], server[PAIRS];
    static dos64_net_poll waits[PAIRS];

    uint32_t address;
    int64_t  listener = dos64_socket(DOS64_SOCKET_STREAM), r;

    if(!address_of("127.0.0.1", &address)) return 1;

    if(listener < 0) return fail("socket", listener);

    if((r = dos64_bind(listener, 7102)) < 0) return fail("bind", r);

    if((r = dos64_listen(listener, 2)) < 0) return fail("listen", r);

    for(int i = 0; i < PAIRS; i++)
    {
        dos64_net_peer peer;

        if((client[i] = dos64_socket(DOS64_SOCKET_STREAM)) < 0) return fail("socket", client[i]);

        dos64_set_socket_option(client[i], DOS64_SOCKET_TIMEOUT, 10000);

        if((r = dos64_connect(client[i], address, 7102)) < 0) return fail("connect", r);

        if((server[i] = dos64_accept(listener, &peer)) < 0) return fail("accept", server[i]);

        waits[i].socket = (int32_t)server[i];
        waits[i].events = DOS64_POLL_READ;
    }

    for(int i = 0; i < PAIRS; i++)
    {
        uint16_t number = (uint16_t)i;

        if((r = dos64_send(client[i], &number, sizeof(number))) != (int64_t)sizeof(number)) return fail("send", r);
    }

    for(int left = PAIRS; left;)
    {
        if((r = dos64_poll(waits, PAIRS, 10000)) <= 0) return fail("poll", r);

        for(int i = 0; i < PAIRS; i++)
        {
            uint16_t number = 0;

            if(!(waits[i].revents & DOS64_POLL_READ)) continue;

            if((r = dos64_receive(server[i], &number, sizeof(number))) != (int64_t)sizeof(number) || number != i)
                return fail("receive", r);

            waits[i].events = 0;
            --left;
        }
    }

    for(int i = 0; i < PAIRS; i++)
    {
        dos64_close_socket(client[i]);
        dos64_close_socket(server[i]);
    }

    dos64_close_socket(listener);
    printf("NETTEST: %d connections at once\n", PAIRS);
    puts("NETTEST: passed");

    return 0;
}

static int multicast(void)
{
    const uint32_t group = 0xEF010203;  // 239.1.2.3
    int64_t        s     = dos64_socket(DOS64_SOCKET_DATAGRAM), r;

    if(s < 0) return fail("socket", s);

    dos64_set_socket_option(s, DOS64_SOCKET_TIMEOUT, 10000);

    if((r = dos64_bind(s, 7200)) < 0) return fail("bind", r);

    if((r = dos64_set_socket_option(s, DOS64_SOCKET_JOIN_GROUP, group)) < 0) return fail("joining", r);

    if(dos64_set_socket_option(s, DOS64_SOCKET_JOIN_GROUP, group) != -DOS64_E_ADDRESS_IN_USE)
        return fail("joining twice", 0);

    if((r = dos64_send_to(s, "hello", 5, group, 7200)) != 5) return fail("send_to", r);

    bool own = false, peer = false;

    while(!own || !peer)
    {
        char           got[16];
        dos64_net_peer from;

        if((r = dos64_receive_from(s, got, sizeof(got), &from)) != 5) return fail("receive_from", r);

        printf("NETTEST: \"%.5s\" from %u.%u.%u.%u\n", got, from.address >> 24, from.address >> 16 & 255,
               from.address >> 8 & 255, from.address & 255);

        if(!memcmp(got, "hello", 5)) own = true;

        if(!memcmp(got, "world", 5)) peer = true;
    }

    // Time for the reports the peer's query asks for.
    dos64_sleep(2000);

    if((r = dos64_set_socket_option(s, DOS64_SOCKET_LEAVE_GROUP, group)) < 0) return fail("leaving", r);

    if(dos64_set_socket_option(s, DOS64_SOCKET_LEAVE_GROUP, group) != -DOS64_E_INVALID_PARAMETER)
        return fail("leaving twice", 0);

    dos64_close_socket(s);
    puts("NETTEST: passed");
    return 0;
}

static int packet(const char *name)
{
    uint32_t address;

    if(!address_of(name, &address)) return 1;

    dos64_net_packet_info info    = {.size = sizeof(info)};
    int64_t               channel = dos64_packet_open(0, &info);

    if(channel < 0) return fail("opening a channel", channel);

    printf("NETTEST: channel %lld, address %02X:%02X:%02X:%02X:%02X:%02X, MTU %u\n", (long long)channel, info.mac[0],
           info.mac[1], info.mac[2], info.mac[3], info.mac[4], info.mac[5], info.mtu);

    // An ARP request, from 10.0.2.16, for the address.
    static const uint8_t sender[4] = {10, 0, 2, 16};
    uint8_t              frame[60] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

    memcpy(frame + 6, info.mac, 6);
    memcpy(frame + 12, "\x08\x06\x00\x01\x08\x00\x06\x04\x00\x01", 10);
    memcpy(frame + 22, info.mac, 6);
    memcpy(frame + 28, sender, 4);
    memset(frame + 32, 0, 6);
    uint8_t wanted[4] = {(uint8_t)(address >> 24), (uint8_t)(address >> 16), (uint8_t)(address >> 8), (uint8_t)address};

    memcpy(frame + 38, wanted, 4);

    int64_t r = dos64_packet_send(channel, frame, sizeof(frame));

    if(r < 0) return fail("sending", r);

    int64_t start = dos64_ticks();
    int     seen  = 0;

    while(dos64_ticks() - start < 3000)
    {
        uint8_t reply[1600];
        int64_t n = dos64_packet_receive(channel, reply, sizeof(reply));

        if(n < 0) return fail("receiving", n);

        if(n == 0)
        {
            dos64_sleep(10);
            continue;
        }

        seen++;

        // An ARP reply to this channel, from the address asked for.
        if(n >= 42 && !memcmp(reply, info.mac, 6) && reply[12] == 8 && reply[13] == 6 && reply[21] == 2 &&
           !memcmp(reply + 28, wanted, 4))
        {
            printf("NETTEST: %s is at %02X:%02X:%02X:%02X:%02X:%02X, after %d frames\n", name, reply[22], reply[23],
                   reply[24], reply[25], reply[26], reply[27], seen);
            dos64_packet_close(channel);
            puts("NETTEST: passed");
            return 0;
        }
    }

    dos64_packet_close(channel);
    printf("NETTEST: no ARP reply in 3 seconds, %d other frames\n", seen);
    return 1;
}

int main(int argc, char **argv)
{
    if(argc == 3 && !strcmp(argv[1], "HTTP")) return http(argv[2]);

    if(argc == 4 && !strcmp(argv[1], "DNS")) return dns(argv[2], argv[3]);

    if(argc == 3 && !strcmp(argv[1], "ECHO")) return echo((uint16_t)atoi(argv[2]));

    if(argc == 2 && !strcmp(argv[1], "PORT")) return any_port();

    if(argc == 3 && !strcmp(argv[1], "LOOPBACK")) return loopback(argv[2]);

    if(argc == 2 && !strcmp(argv[1], "MANY")) return many();

    if(argc == 2 && !strcmp(argv[1], "MULTICAST")) return multicast();

    if(argc == 3 && !strcmp(argv[1], "PACKET")) return packet(argv[2]);

    puts("Usage: NETTEST HTTP host | NETTEST DNS server name | NETTEST ECHO port | NETTEST PORT | "
         "NETTEST LOOPBACK address | NETTEST MANY | NETTEST MULTICAST | NETTEST PACKET address");
    return 1;
}
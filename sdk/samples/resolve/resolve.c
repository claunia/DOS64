// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file resolve.c
 * @brief The network as a program sees it: the interfaces with their addresses, the routes they make and their DNS
 * servers, and host names resolved to addresses through DNS, and addresses back to names.
 *
 * RESOLVE [name or address...] resolves the names given, or a few well-known ones. A name is resolved to its
 * addresses, and each address back to its name; an address, to its name. dos64_net_resolve() gives a name's
 * addresses; the way back, DNS's PTR records, the sample asks the DNS server for itself, over UDP, to show a protocol
 * spoken with the socket calls.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** An IPv4 address, which DOS64's calls give as a number, first byte highest, as dotted text. */
static const char *dotted(uint32_t address, char text[16])
{
    snprintf(text, 16, "%u.%u.%u.%u", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255);
    return text;
}

/** The bits set in a netmask: 24 for 255.255.255.0. */
static int prefix(uint32_t netmask)
{
    int bits = 0;

    while(netmask & 0x80000000u)
    {
        bits++;
        netmask <<= 1;
    }

    return bits;
}

/** The first DNS server of an interface that has one, as dos64_net_resolve() asks it: 0 for none. */
static uint32_t dns_server(void)
{
    for(unsigned index = 0;; index++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(index, &info) < 0) return 0;

        if(info.dns[0]) return info.dns[0];
    }
}

/**
 * Reads a name of a DNS message at @p at, following its compression pointers, into @p name as dotted text. Returns
 * where the name ends in the message, past the first pointer when there was one, or 0 when it is damaged.
 */
static size_t read_name(const uint8_t *message, size_t length, size_t at, char *name, size_t size)
{
    size_t end = 0, out = 0;
    int    jumps = 0;

    name[0] = 0;

    while(at < length)
    {
        uint8_t label = message[at];

        if(label == 0)
        {
            if(out) name[out - 1] = 0;  // The last dot.
            return end ? end : at + 1;
        }

        // Two bits set: the rest of the name is elsewhere, at an offset of 14 bits.
        if((label & 0xC0) == 0xC0)
        {
            if(at + 1 >= length || ++jumps > 16) return 0;

            if(!end) end = at + 2;

            at = (size_t)(label & 0x3F) << 8 | message[at + 1];
            continue;
        }

        if(at + 1 + label > length || out + label + 2 > size) return 0;

        memcpy(name + out, message + at + 1, label);
        out += label;
        name[out++] = '.';
        name[out]   = 0;
        at += 1 + label;
    }

    return 0;
}

/**
 * The name of @p address, from DNS's PTR record of 4.3.2.1.in-addr.arpa for 1.2.3.4, asked of @p server over UDP:
 * 1 with the name, 0 when it has none, -1 when no answer came.
 */
static int reverse(uint32_t server, uint32_t address, char *name, size_t size)
{
    uint8_t query[512], answer[512];
    size_t  length = 12;
    char    labels[32];

    // The header: an ID, recursion desired, one question.
    static const uint8_t header[12] = {0x64, 0x05, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};

    memcpy(query, header, sizeof(header));

    // The question's name, a byte of length before each label: the address's bytes, last first.
    snprintf(labels, sizeof(labels), "%u.%u.%u.%u.in-addr.arpa", address & 255, address >> 8 & 255, address >> 16 & 255,
             address >> 24);

    for(char *label = strtok(labels, "."); label; label = strtok(NULL, "."))
    {
        query[length++] = (uint8_t)strlen(label);
        memcpy(query + length, label, strlen(label));
        length += strlen(label);
    }

    // The end of the name, then type PTR (12) and class IN (1).
    static const uint8_t tail[5] = {0, 0, 12, 0, 1};

    memcpy(query + length, tail, sizeof(tail));
    length += sizeof(tail);

    int64_t s = dos64_socket(DOS64_SOCKET_DATAGRAM);

    if(s < 0) return -1;

    dos64_bind(s, 0);

    int64_t got = -1;

    // UDP may lose the question or the answer: it is asked three times, waiting two seconds each.
    for(int attempt = 0; attempt < 3 && got < 0; attempt++)
    {
        dos64_send_to(s, query, length, server, 53);

        dos64_net_poll poll = {(int32_t)s, DOS64_POLL_READ, 0};

        if(dos64_poll(&poll, 1, 2000) > 0) got = dos64_receive_from(s, answer, sizeof(answer), NULL);

        // An answer to another question is not this one.
        if(got >= 12 && (answer[0] != header[0] || answer[1] != header[1])) got = -1;
    }

    dos64_close_socket(s);

    if(got < 12) return -1;

    // The response code, in the low bits of the fourth byte: 3 says the name does not exist.
    unsigned questions = (unsigned)answer[4] << 8 | answer[5], answers = (unsigned)answer[6] << 8 | answer[7];
    size_t   at = 12;

    if((answer[3] & 15) != 0) return 0;

    // The question comes back first: its name, type and class are passed.
    for(unsigned i = 0; i < questions && at; i++)
    {
        at = read_name(answer, (size_t)got, at, name, size);

        if(at) at += 4;
    }

    // Each answer: a name, a type, a class, a time to live, a length and the data, a name for PTR.
    for(unsigned i = 0; i < answers && at && at + 10 <= (size_t)got; i++)
    {
        at = read_name(answer, (size_t)got, at, name, size);

        if(!at || at + 10 > (size_t)got) break;

        unsigned type = (unsigned)answer[at] << 8 | answer[at + 1],
                 data = (unsigned)answer[at + 8] << 8 | answer[at + 9];

        at += 10;

        if(type == 12 && read_name(answer, (size_t)got, at, name, size)) return 1;

        at += data;
    }

    return 0;
}

/** Shows the name of an address, or why it has none. */
static void show_reverse(uint32_t server, uint32_t address)
{
    char text[16], name[256];
    int  found = server ? reverse(server, address, name, sizeof(name)) : -1;

    printf("  %s is %s\n", dotted(address, text), found > 0 ? name : found == 0 ? "(no name)" : "(no answer)");
}

int main(int argc, char **argv)
{
    char a[16], b[16], c[16];

    // The interfaces, from index 0 until there are no more.
    for(unsigned index = 0;; index++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(index, &info) < 0) break;

        printf("%s, %s: %02X:%02X:%02X:%02X:%02X:%02X, link %s\n", info.name, info.driver, info.mac[0], info.mac[1],
               info.mac[2], info.mac[3], info.mac[4], info.mac[5], info.link ? "up" : "down");
        printf("  Address %s, mask %s%s\n", dotted(info.address, a), dotted(info.netmask, b),
               info.dhcp ? ", from DHCP" : "");

        // The routes an interface makes: its own network, reached directly, and the rest through its router.
        if(info.address)
        {
            printf("  Route %s/%d on %s\n", dotted(info.address & info.netmask, a), prefix(info.netmask), info.name);

            if(info.router) printf("  Route 0.0.0.0/0 through %s\n", dotted(info.router, c));
        }

        for(int i = 0; i < 3 && info.dns[i]; i++) printf("  DNS server %s\n", dotted(info.dns[i], a));
    }

    static const char *const known[] = {"localhost", "10.0.2.2", "example.com", "www.freedos.org"};
    const char *const       *names   = argc > 1 ? (const char *const *)argv + 1 : known;
    int                      count   = argc > 1 ? argc - 1 : (int)(sizeof(known) / sizeof(known[0]));
    uint32_t                 server  = dns_server();

    // dos64_net_resolve() asks DNS for a name, and takes a dotted address as it is; it gives how many it found.
    for(int i = 0; i < count; i++)
    {
        uint32_t addresses[8];
        int64_t  found = dos64_net_resolve(names[i], addresses, 8);

        if(found < 0)
        {
            printf("%s: not found (error %lld)\n", names[i], (long long)-found);
            continue;
        }

        printf("%s:", names[i]);

        for(int64_t j = 0; j < found && j < 8; j++) printf(" %s", dotted(addresses[j], a));

        printf("\n");

        // And back: each address's name, from its PTR record.
        for(int64_t j = 0; j < found && j < 8; j++) show_reverse(server, addresses[j]);
    }

    return 0;
}
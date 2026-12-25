// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sniffer.c
 * @brief The network's packets received raw, through a packet channel, and shown with their headers decoded:
 * Ethernet's, ARP's, IPv4's, and ICMP's, TCP's and UDP's within it.
 *
 * SNIFFER [interface] [/N:count] [/T:seconds] shows the frames that come on network interface 0, or the one given,
 * until a key is pressed, count frames came or so many seconds went by.
 *
 * A packet channel is how DOS64 gives a program raw Ethernet frames, as packet drivers gave DOS's TCP/IP stacks. It
 * has an Ethernet address of its own, beside DOS64's, and receives what is sent to that address and every broadcast
 * and multicast: ARP's questions, DHCP, NetBIOS and chat broadcasts and so on, but not the frames between DOS64's own
 * stack and other computers.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

/** A big-endian field of a header, as networks put them. */
static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

static uint32_t be32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void ip(const char *before, const uint8_t *p) { printf("%s%u.%u.%u.%u", before, p[0], p[1], p[2], p[3]); }

static void mac(const char *before, const uint8_t *p)
{ printf("%s%02X:%02X:%02X:%02X:%02X:%02X", before, p[0], p[1], p[2], p[3], p[4], p[5]); }

/** TCP's header: the ports, the sequence and acknowledgement numbers, the flags and the window. */
static void tcp(const uint8_t *p, size_t length)
{
    if(length < 20) return;

    static const char flags[] = "FSRPAU";

    printf("\n    TCP %u -> %u, seq %lu", be16(p), be16(p + 2), (unsigned long)be32(p + 4));

    if(p[13] & 0x10) printf(", ack %lu", (unsigned long)be32(p + 8));

    printf(", flags ");

    for(int i = 0; i < 6; i++) putchar(p[13] & 1 << i ? flags[i] : '.');

    printf(", window %u, %u bytes of data", be16(p + 14), (unsigned)(length - (size_t)(p[12] >> 4) * 4));
}

/** IPv4's header, then what it carries. */
static void ipv4(const uint8_t *p, size_t length)
{
    if(length < 20 || p[0] >> 4 != 4) return;

    size_t   header   = (size_t)(p[0] & 15) * 4;
    size_t   total    = be16(p + 2);
    unsigned protocol = p[9];

    ip("\n  IPv4 ", p + 12);
    ip(" -> ", p + 16);
    printf(", TTL %u, %u bytes, protocol %u", p[8], (unsigned)total, protocol);

    if(be16(p + 6) & 0x3FFF) printf(", a fragment");

    if(total > length) total = length;

    if(header > total) return;

    const uint8_t *data = p + header;
    size_t         left = total - header;

    if(protocol == 1 && left >= 4)
        printf("\n    ICMP type %u code %u%s", data[0], data[1],
               data[0] == 8   ? ", echo request"
               : data[0] == 0 ? ", echo reply"
               : data[0] == 3 ? ", destination unreachable"
                              : "");
    else if(protocol == 6)
        tcp(data, left);
    else if(protocol == 17 && left >= 8)
        printf("\n    UDP %u -> %u, %u bytes of data", be16(data), be16(data + 2), be16(data + 4) - 8);
}

/** ARP's question or answer: who has an address, and who it is. */
static void arp(const uint8_t *p, size_t length)
{
    if(length < 28 || be16(p) != 1 || be16(p + 2) != 0x0800) return;

    if(be16(p + 6) == 1)
    {
        ip("\n  ARP who has ", p + 24);
        ip("? Tell ", p + 14);
    }
    else
    {
        ip("\n  ARP ", p + 14);
        mac(" is at ", p + 8);
    }
}

int main(int argc, char **argv)
{
    unsigned index = 0;
    long     count = 0, seconds = 0;

    for(int i = 1; i < argc; i++)
        if(!dos64_strnicmp(argv[i], "/N:", 3))
            count = atol(argv[i] + 3);
        else if(!dos64_strnicmp(argv[i], "/T:", 3))
            seconds = atol(argv[i] + 3);
        else if(argv[i][0] >= '0' && argv[i][0] <= '9')
            index = (unsigned)atoi(argv[i]);
        else
        {
            printf("SNIFFER [interface] [/N:count] [/T:seconds]\n");
            return 1;
        }

    dos64_net_interface   interface = {.size = sizeof(interface)};
    dos64_net_packet_info info      = {.size = sizeof(info)};
    int64_t               channel   = dos64_packet_open(index, &info);

    if(dos64_net_interface_info(index, &interface) < 0 || channel < 0)
    {
        printf("Cannot open a packet channel on interface %u\n", index);
        return 1;
    }

    printf("Listening on %s (%s)", interface.name, interface.driver);
    mac(" as ", info.mac);
    printf(", MTU %u; press a key to stop.\n", info.mtu);

    long    frames  = 0;
    int64_t started = dos64_microseconds();

    while(!dos64_console_status() && (!count || frames < count) &&
          (!seconds || dos64_microseconds() - started < (int64_t)seconds * 1000000))
    {
        // A channel is polled: it gives the oldest frame that came, or 0 bytes when none waits.
        uint8_t frame[1518];
        int64_t length = dos64_packet_receive(channel, frame, sizeof(frame));

        if(length <= 0)
        {
            dos64_sleep(10);
            continue;
        }

        if(length < 14) continue;

        // Ethernet's header: the destination, the source, and the type of what follows.
        unsigned type = be16(frame + 12);

        frames++;
        printf("%ld: %u.%06u s, %lld bytes", frames, (unsigned)((dos64_microseconds() - started) / 1000000),
               (unsigned)((dos64_microseconds() - started) % 1000000), (long long)length);
        mac("\n  Ethernet ", frame + 6);
        mac(" -> ", frame);
        printf(", type %04X", type);

        if(type == 0x0800)
            ipv4(frame + 14, (size_t)length - 14);
        else if(type == 0x0806)
            arp(frame + 14, (size_t)length - 14);
        else if(type == 0x86DD)
            printf(", IPv6");

        printf("\n");
    }

    if(dos64_console_status()) dos64_console_read(0);

    dos64_packet_close(channel);
    printf("%ld frames\n", frames);

    return 0;
}
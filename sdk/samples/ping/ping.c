// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ping.c
 * @brief ICMP echo requests sent to a host, with dos64_net_ping(), and the times of the replies, or what went wrong:
 * the shortest, longest and average time and the requests lost, at the end.
 *
 * PING host [count [bytes]] sends count requests (4) of bytes of data (32), a second apart; a key stops it.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

int main(int argc, char **argv)
{
    if(argc < 2)
    {
        printf("PING host [count [bytes]]\n");
        return 1;
    }

    int      count = argc > 2 ? atoi(argv[2]) : 4;
    unsigned bytes = argc > 3 ? (unsigned)atoi(argv[3]) : 32;
    uint32_t address;

    if(bytes > DOS64_NET_ECHO_MAX) bytes = DOS64_NET_ECHO_MAX;

    if(dos64_net_resolve(argv[1], &address, 1) <= 0)
    {
        printf("Cannot find %s\n", argv[1]);
        return 1;
    }

    char where[16];

    snprintf(where, sizeof(where), "%u.%u.%u.%u", address >> 24, address >> 16 & 255, address >> 8 & 255,
             address & 255);
    printf("Pinging %s [%s] with %u bytes of data:\n", argv[1], where, bytes);

    unsigned sent = 0, received = 0;
    uint32_t shortest = UINT32_MAX, longest = 0;
    uint64_t total = 0;

    for(int i = 0; i < count && !dos64_console_status(); i++)
    {
        // The request and its answer in one structure: the kernel fills the data, waits, and says what came.
        dos64_net_echo echo = {
            .size = sizeof(echo), .destination = address, .timeout = 2000, .length = (uint16_t)bytes};

        dos64_net_ping(&echo);
        sent++;

        char from[16];

        snprintf(from, sizeof(from), "%u.%u.%u.%u", echo.from >> 24, echo.from >> 16 & 255, echo.from >> 8 & 255,
                 echo.from & 255);

        switch(echo.result)
        {
            case DOS64_ECHO_REPLY:
                received++;
                total += echo.microseconds;

                if(echo.microseconds < shortest) shortest = echo.microseconds;

                if(echo.microseconds > longest) longest = echo.microseconds;

                printf("Reply from %s: bytes=%u time=%u.%03u ms TTL=%u\n", from, echo.reply_length,
                       echo.microseconds / 1000, echo.microseconds % 1000, echo.reply_ttl);
                break;
            case DOS64_ECHO_TIMEOUT:
                printf("Request timed out.\n");
                break;
            case DOS64_ECHO_UNREACHABLE:
                printf("Reply from %s: destination %s unreachable.\n", from,
                       echo.code == 0   ? "network"
                       : echo.code == 1 ? "host"
                       : echo.code == 3 ? "port"
                                        : "is");
                break;
            case DOS64_ECHO_TIME_EXCEEDED:
                printf("Reply from %s: TTL expired in transit.\n", from);
                break;
            default:
                printf("No route to %s.\n", where);
                break;
        }

        // A second between requests, but none after the last.
        if(i + 1 < count) dos64_sleep(1000);
    }

    if(dos64_console_status()) dos64_console_read(0);

    printf("\nPing statistics for %s:\n", where);
    printf("    Packets: sent = %u, received = %u, lost = %u (%u%% loss)\n", sent, received, sent - received,
           sent ? (sent - received) * 100 / sent : 0);

    if(received)
        printf("    Times: shortest = %u.%03u ms, longest = %u.%03u ms, average = %u.%03u ms\n", shortest / 1000,
               shortest % 1000, longest / 1000, longest % 1000, (unsigned)(total / received / 1000),
               (unsigned)(total / received % 1000));

    return received ? 0 : 1;
}
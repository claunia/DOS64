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
 * @file ping.c
 * @brief PING: sends ICMP echo requests to a host and shows the replies, as Microsoft's TCP/IP's PING does.
 *
 * PING [-t] [-n count] [-l size] [-i TTL] [-w timeout] host. Switches may start with '-' or '/'. Ctrl-C stops and
 * shows the statistics. Hosts are IPv4 addresses or names, which DNS resolves.
 */

#include <dos64.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** The most data in a request, as Microsoft's PING allows: more than a frame holds goes in fragments. */
#define DATA_MAX 65500

_Static_assert(DATA_MAX <= DOS64_NET_ECHO_MAX, "the echo call sends what PING asks");

static volatile int stop;

static int on_ctrl_c(void)
{
    stop = 1;
    return 1;  // Go on: the statistics are shown.
}

static void usage(void)
{
    puts("Usage: PING [-t] [-n count] [-l size] [-i TTL] [-w timeout] host\n"
         "\n"
         "Options:\n"
         "    -t          Pings the host until stopped with Ctrl-C.\n"
         "    -n count    Number of echo requests to send (4).\n"
         "    -l size     Bytes of data in each request (32, at most 65500).\n"
         "    -i TTL      Time to live (64).\n"
         "    -w timeout  Milliseconds to wait for each reply (1000).");
}

static bool parse_ipv4(const char *text, uint32_t *address)
{
    uint32_t result = 0;

    for(int part = 0; part < 4; part++)
    {
        char         *end;
        unsigned long value;

        if(part && *text++ != '.') return false;

        if(*text < '0' || *text > '9') return false;

        value = strtoul(text, &end, 10);

        if(value > 255 || end - text > 3) return false;

        result = result << 8 | (uint32_t)value;
        text   = end;
    }

    if(*text) return false;

    *address = result;
    return true;
}

static const char *format_ipv4(uint32_t address, char buffer[16])
{
    snprintf(buffer, 16, "%u.%u.%u.%u", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255);
    return buffer;
}

/** A switch's number, from @p argv[*i + 1]; false with a message when it is missing or out of range. */
static bool number(int argc, char **argv, int *i, unsigned long low, unsigned long high, unsigned long *value)
{
    char *end;

    if(*i + 1 >= argc)
    {
        printf("Value must be supplied for option %s.\n", argv[*i]);
        return false;
    }

    *value = strtoul(argv[++*i], &end, 10);

    if(*end || *value < low || *value > high)
    {
        printf("Bad value for option %s, valid range is from %lu to %lu.\n", argv[*i - 1], low, high);
        return false;
    }

    return true;
}

static const char *unreachable(uint8_t code)
{
    switch(code)
    {
        case 0:
            return "Destination net unreachable.";
        case 1:
            return "Destination host unreachable.";
        case 2:
            return "Destination protocol unreachable.";
        case 3:
            return "Destination port unreachable.";
        case 4:
            return "Packet needs to be fragmented but DF set.";
        default:
            return "Destination unreachable.";
    }
}

int main(int argc, char **argv)
{
    unsigned long count = 4, size = 32, ttl = 64, timeout = 1000;
    bool          forever = false;
    const char   *host    = NULL;
    uint32_t      address;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if((a[0] == '-' || a[0] == '/') && a[1] && !a[2])
        {
            switch(a[1] | 0x20)
            {
                case 't':
                    forever = true;
                    continue;
                case 'n':
                    if(!number(argc, argv, &i, 1, 4294967295UL, &count)) return 1;
                    continue;
                case 'l':
                    if(!number(argc, argv, &i, 0, DATA_MAX, &size)) return 1;
                    continue;
                case 'i':
                    if(!number(argc, argv, &i, 1, 255, &ttl)) return 1;
                    continue;
                case 'w':
                    if(!number(argc, argv, &i, 1, 60000, &timeout)) return 1;
                    continue;
                default:
                    break;
            }
        }

        if((a[0] == '-' || a[0] == '/') && a[1])
        {
            if(a[1] != '?') printf("Bad option %s.\n\n", a);

            usage();
            return a[1] == '?' ? 0 : 1;
        }

        if(host)
        {
            usage();
            return 1;
        }

        host = a;
    }

    if(!host)
    {
        usage();
        return 1;
    }

    bool named = !parse_ipv4(host, &address);

    if(named && dos64_net_resolve(host, &address, 1) != 1)
    {
        printf("Ping request could not find host %s. Please check the name and try again.\n", host);
        return 1;
    }

    char text[16], from[16];

    format_ipv4(address, text);
    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_ctrl_c);

    if(named)
        printf("\nPinging %s [%s] with %lu bytes of data:\n", host, text, size);
    else
        printf("\nPinging %s with %lu bytes of data:\n", text, size);

    unsigned long sent = 0, received = 0, minimum = 0, maximum = 0, total = 0;

    while(!stop && (forever || sent < count))
    {
        dos64_net_echo echo = {.size        = sizeof(echo),
                               .destination = address,
                               .timeout     = (uint32_t)timeout,
                               .length      = (uint16_t)size,
                               .ttl         = (uint8_t)ttl};

        if(dos64_net_ping(&echo) < 0)
        {
            puts("PING: transmit failed.");
            return 1;
        }

        sent++;

        switch(echo.result)
        {
            case DOS64_ECHO_REPLY:
            {
                unsigned long ms = echo.microseconds / 1000;

                received++;
                total += ms;

                if(received == 1 || ms < minimum) minimum = ms;

                if(ms > maximum) maximum = ms;

                printf("Reply from %s: bytes=%u time%s%lums TTL=%u\n", format_ipv4(echo.from, from), echo.reply_length,
                       ms ? "=" : "<", ms ? ms : 1, echo.reply_ttl);
                break;
            }

            case DOS64_ECHO_TIMEOUT:
                puts("Request timed out.");
                break;
            case DOS64_ECHO_UNREACHABLE:
                printf("Reply from %s: %s\n", format_ipv4(echo.from, from), unreachable(echo.code));
                break;
            case DOS64_ECHO_TIME_EXCEEDED:
                printf("Reply from %s: TTL expired in transit.\n", format_ipv4(echo.from, from));
                break;
            case DOS64_ECHO_NO_ROUTE:
                puts("PING: no network adapter has an address; DHCP may not have answered (see IPCONFIG).");
                break;
            default:
                puts("PING: transmit failed. General failure.");
                break;
        }

        // A second between requests, as long as the reply came sooner.
        if(!stop && (forever || sent < count) && echo.result != DOS64_ECHO_TIMEOUT)
        {
            uint32_t waited = echo.microseconds / 1000;

            if(waited < 1000) dos64_sleep(1000 - waited);
        }
    }

    unsigned long lost = sent - received;

    printf("\nPing statistics for %s:\n"
           "    Packets: Sent = %lu, Received = %lu, Lost = %lu (%lu%% loss),\n",
           text, sent, received, lost, sent ? lost * 100 / sent : 0);

    if(received)
        printf("Approximate round trip times in milli-seconds:\n"
               "    Minimum = %lums, Maximum = %lums, Average = %lums\n",
               minimum, maximum, total / received);

    if(stop) puts("Control-C");

    return received ? 0 : 1;
}
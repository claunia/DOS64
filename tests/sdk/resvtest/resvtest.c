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
 * @file resvtest.c
 * @brief RESVTEST.SYS: a test driver that connects to a server from reserved ports, for the server to see them.
 *
 * DEVLOAD C:\TESTS\RESVTEST.SYS host port opens two connections to the server at once with
 * dos64k_tcp_connect_reserved(), then one with dos64k_tcp_connect(), sends each "RESVTEST n" and a line feed, and
 * waits for the server's line back. The ports they come from are seen on the server's side, or in a capture of the
 * network: the first two between 1023 and 512 and not the same, the third from 49152 up. It then stays loaded, with
 * nothing to serve.
 *
 * What it does goes to the console, and so to the kernel log, as "RESVTEST.SYS: ...".
 */

#include <stdbool.h>
#include <stdint.h>

#include <dos64/driver.h>
#include <dos64/syscalls.h>

#define TIMEOUT_MS 5000

/** Sends "RESVTEST n\n" on @p tcp and reads the server's line back into @p reply: true when both went. */
static bool talk(int64_t tcp, int n, char *reply, size_t size)
{
    char line[16] = "RESVTEST n\n";

    line[9] = (char)('0' + n);

    if(!dos64k_tcp_send(tcp, line, 11, TIMEOUT_MS)) return false;

    size_t length = 0;

    while(length + 1 < size)
    {
        if(!dos64k_tcp_receive(tcp, reply + length, 1, TIMEOUT_MS)) return false;

        if(reply[length] == '\n') break;

        length++;
    }

    reply[length] = 0;
    return true;
}

/** Opens connection @p n, reserved or not, says how it went, and returns it, or a negated DOS64_E_* code. */
static int64_t open_one(const char *host, uint16_t port, int n, bool reserved)
{
    int64_t tcp =
        reserved ? dos64k_tcp_connect_reserved(host, port, TIMEOUT_MS) : dos64k_tcp_connect(host, port, TIMEOUT_MS);
    char reply[64];

    if(tcp < 0)
    {
        dos64k_print("RESVTEST.SYS: connection %d failed (%d)", n, (int)tcp);
        return tcp;
    }

    if(!talk(tcp, n, reply, sizeof(reply)))
    {
        dos64k_print("RESVTEST.SYS: connection %d got no answer", n);
        dos64k_tcp_close(tcp);
        return -DOS64_E_BAD_NETWORK_PATH;
    }

    dos64k_print("RESVTEST.SYS: connection %d%s: %s", n, reserved ? ", reserved" : "", reply);
    return tcp;
}

int DriverEntry(const dos64_driver_info *info)
{
    // dos64k_tcp_connect_reserved() came with ABI 18: an older kernel does not load the driver at all.

    // "host port": the host up to the blank, then the port's digits.
    static char host[64];
    const char *a    = info->arguments ? info->arguments : "";
    size_t      n    = 0;
    unsigned    port = 0;

    while(*a == ' ') a++;

    while(*a && *a != ' ' && n + 1 < sizeof(host)) host[n++] = *a++;

    host[n] = 0;

    while(*a == ' ') a++;

    while(*a >= '0' && *a <= '9' && port <= 65535) port = port * 10 + (unsigned)(*a++ - '0');

    while(*a == ' ') a++;

    // Anything else is refused, saying nothing, as the kernel tells the user.
    if(!n || !port || port > 65535 || *a) return -DOS64_E_INVALID_PARAMETER;

    // Two at once take two reserved ports; the third comes from an ordinary one.
    int64_t first  = open_one(host, (uint16_t)port, 1, true);
    int64_t second = first >= 0 ? open_one(host, (uint16_t)port, 2, true) : first;
    int64_t third  = second >= 0 ? open_one(host, (uint16_t)port, 3, false) : second;

    dos64k_tcp_close(first);
    dos64k_tcp_close(second);
    dos64k_tcp_close(third);

    if(third < 0) return (int)third;

    dos64k_print("RESVTEST.SYS: done");
    return 0;
}
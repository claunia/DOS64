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
 * @brief The network as a program sees it: the interfaces with their addresses, routers and DNS servers, and host
 * names resolved to addresses through DNS.
 *
 * RESOLVE [name...] resolves the names given, or a few well-known ones.
 */

#include <stdio.h>

#include <dos64.h>

/** An IPv4 address, which DOS64's calls give as a number, first byte highest, as dotted text. */
static const char *dotted(uint32_t address, char text[16])
{
    snprintf(text, 16, "%u.%u.%u.%u", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255);
    return text;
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
        printf("  Address %s, mask %s, router %s%s\n", dotted(info.address, a), dotted(info.netmask, b),
               dotted(info.router, c), info.dhcp ? ", from DHCP" : "");

        for(int i = 0; i < 3 && info.dns[i]; i++) printf("  DNS server %s\n", dotted(info.dns[i], a));
    }

    static const char *const known[] = {"localhost", "10.0.2.2", "example.com", "www.freedos.org"};
    const char *const       *names   = argc > 1 ? (const char *const *)argv + 1 : known;
    int                      count   = argc > 1 ? argc - 1 : (int)(sizeof(known) / sizeof(known[0]));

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
    }

    return 0;
}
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
 * @file ipconfig.c
 * @brief IPCONFIG: shows the network interfaces' TCP/IP configuration, and gives back or renews DHCP leases.
 *
 * IPCONFIG [/ALL | /RELEASE [adapter] | /RENEW [adapter]], as Microsoft's TCP/IP's IPCONFIG. Adapters are named as
 * DOS64 names them: eth0, eth1 and so on.
 */

#include <dos64/dos64.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static void usage(void)
{
    puts("\nUsage: IPCONFIG [/ALL | /RELEASE [adapter] | /RENEW [adapter]]\n"
         "\n"
         "    /ALL      Shows the full configuration.\n"
         "    /RELEASE  Gives the DHCP lease of an adapter, or of every adapter, back.\n"
         "    /RENEW    Gets a new DHCP lease for an adapter, or for every adapter.\n"
         "\n"
         "With no option, shows the address, subnet mask and default gateway of each\n"
         "adapter.");
}

static void ipv4(uint32_t address)
{ printf("%u.%u.%u.%u\n", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255); }

/** Pads @p text with dots to the column, dots on even columns as IPCONFIG lines its values up. */
static void label(const char *text)
{
    char   padded[37];
    size_t length = strlen(text);

    memcpy(padded, text, length);

    for(size_t i = length; i < 36; i++) padded[i] = i % 2 ? ' ' : '.';

    padded[36] = '\0';
    printf("        %s: ", padded);
}

static void duration(uint32_t seconds)
{
    if(seconds == 0xFFFFFFFFu)
    {
        puts("never");
        return;
    }

    uint32_t days = seconds / 86400, hours = seconds / 3600 % 24, minutes = seconds / 60 % 60;

    if(days)
        printf("in %u days %u hours\n", days, hours);
    else if(hours)
        printf("in %u hours %u minutes\n", hours, minutes);
    else
        printf("in %u minutes\n", minutes ? minutes : 1);
}

static void show(const dos64_net_interface *i, bool all)
{
    printf("\nEthernet adapter %s:\n\n", i->name);

    if(!i->link)
    {
        label("Media State");
        puts("Media disconnected");
    }

    label("Connection-specific DNS Suffix");
    puts(i->domain);

    if(all)
    {
        label("Description");
        printf("%s network card\n", i->driver);
        label("Physical Address");
        printf("%02X-%02X-%02X-%02X-%02X-%02X\n", i->mac[0], i->mac[1], i->mac[2], i->mac[3], i->mac[4], i->mac[5]);
        label("Dhcp Enabled");
        puts(i->dhcp ? "Yes" : "No");
    }

    if(i->link || i->address)
    {
        label("IP Address");

        // Without an address, as after /RELEASE, both are 0.0.0.0.
        ipv4(i->address);
        label("Subnet Mask");
        ipv4(i->address ? i->netmask : 0);

        label("Default Gateway");

        if(i->router)
            ipv4(i->router);
        else
            puts("");
    }

    if(!all) return;

    if(i->dhcp_server)
    {
        label("DHCP Server");
        ipv4(i->dhcp_server);
    }

    label("DNS Servers");

    if(!i->dns[0]) puts("");

    for(int d = 0; d < 3 && i->dns[d]; d++)
    {
        if(d) printf("%46s", "");

        ipv4(i->dns[d]);
    }

    if(i->ntp[0])
    {
        label("NTP Servers");

        for(int d = 0; d < 3 && i->ntp[d]; d++)
        {
            if(d) printf("%46s", "");

            ipv4(i->ntp[d]);
        }
    }

    if(i->dhcp_server)
    {
        label("Lease Expires");
        duration(i->lease_remaining);
    }

    label("Packets");
    printf("%llu received, %llu sent\n", (unsigned long long)i->rx_packets, (unsigned long long)i->tx_packets);
    label("Bytes");
    printf("%llu received, %llu sent\n", (unsigned long long)i->rx_bytes, (unsigned long long)i->tx_bytes);
}

/** Releases or renews the leases of @p adapter, or of every adapter when it is NULL. */
static int lease(int action, const char *adapter)
{
    dos64_net_interface info;
    bool                found  = false;
    int                 status = 0;

    for(unsigned n = 0;; n++)
    {
        info.size = sizeof(info);

        if(dos64_net_interface_info(n, &info) < 0) break;

        if(adapter && dos64_stricmp(adapter, info.name)) continue;

        found = true;

        if(!info.dhcp)
        {
            if(adapter)
            {
                printf("\nThe adapter %s has a fixed address: it has no DHCP lease to %s.\n", info.name,
                       action == DOS64_DHCP_RELEASE ? "release" : "renew");
                status = 1;
            }

            continue;
        }

        int64_t r = dos64_net_dhcp(n, action);

        if(r == -DOS64_E_TIMED_OUT)
        {
            printf("\nAn error occurred while renewing interface %s: no DHCP server answered.\n", info.name);
            status = 1;
        }
        else if(r < 0)
        {
            printf("\nAn error occurred on interface %s: error %lld.\n", info.name, (long long)-r);
            status = 1;
        }
    }

    if(adapter && !found)
    {
        printf("\nThere is no adapter named %s.\n", adapter);
        return 1;
    }

    if(status == 0)
    {
        puts("\nDOS64 IP Configuration");

        for(unsigned n = 0;; n++)
        {
            info.size = sizeof(info);

            if(dos64_net_interface_info(n, &info) < 0) break;

            if(!adapter || !dos64_stricmp(adapter, info.name)) show(&info, false);
        }
    }

    return status;
}

static bool option(const char *argument, const char *name)
{ return (argument[0] == '/' || argument[0] == '-') && !dos64_stricmp(argument + 1, name); }

int main(int argc, char **argv)
{
    bool all = false;

    if(argc > 1)
    {
        if(option(argv[1], "ALL") && argc == 2)
            all = true;
        else if(option(argv[1], "RELEASE") && argc <= 3)
            return lease(DOS64_DHCP_RELEASE, argc == 3 ? argv[2] : NULL);
        else if(option(argv[1], "RENEW") && argc <= 3)
            return lease(DOS64_DHCP_RENEW, argc == 3 ? argv[2] : NULL);
        else
        {
            if(!option(argv[1], "?")) printf("\nError: unrecognized command line option %s.\n", argv[1]);

            usage();
            return option(argv[1], "?") ? 0 : 1;
        }
    }

    puts("\nDOS64 IP Configuration");

    dos64_net_interface info;
    unsigned            n = 0;

    for(;; n++)
    {
        info.size = sizeof(info);

        if(dos64_net_interface_info(n, &info) < 0) break;

        if(all && n == 0)
        {
            printf("\n");
            label("Host Name");
            puts(info.host_name[0] ? info.host_name : "");
        }

        show(&info, all);
    }

    if(n == 0)
        puts("\nNo network adapter: load the driver of one with DEVICE= or DEVLOAD, such as C:\\DOS64\\VIRTIO.SYS.");

    return 0;
}
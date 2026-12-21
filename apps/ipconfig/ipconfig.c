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
 * DOS64 names them: eth0, eth1 and so on. A Wi-Fi card that has joined a network is a "Wireless LAN adapter", with the
 * network, signal and security beside its addresses; one that has not is shown by its own name, wlan0, disconnected
 * (wifi.c).
 */

#include <dos64/dos64.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "wifi.h"

#define WIFI_CARDS 8

/** A Wi-Fi card, and its connection. */
typedef struct
{
    dos64_wifi_interface info;
    dos64_wifi_state     state;
} wifi_card;

static wifi_card wifi_cards[WIFI_CARDS];
static unsigned  wifi_count;

static void usage(void)
{
    puts("\nUsage: IPCONFIG [/ALL | /RELEASE [adapter] | /RENEW [adapter]]\n"
         "\n"
         "    /ALL      Shows the full configuration.\n"
         "    /RELEASE  Gives the DHCP lease of an adapter, or of every adapter, back.\n"
         "    /RENEW    Gets a new DHCP lease for an adapter, or for every adapter.\n"
         "\n"
         "With no option, shows the address, subnet mask and default gateway of each\n"
         "adapter, and for a Wi-Fi card the network joined, its signal and security.");
}

/** Reads the Wi-Fi cards and their connections. */
static void read_wifi(void)
{
    wifi_count = 0;

    for(unsigned n = 0; wifi_count < WIFI_CARDS; n++)
    {
        wifi_card *card = &wifi_cards[wifi_count];

        memset(card, 0, sizeof(*card));
        card->info.size  = sizeof(card->info);
        card->state.size = sizeof(card->state);

        if(dos64_wifi_interface_info(n, &card->info) < 0) break;

        // The connection tells which network interface the card is, if any.
        if(dos64_wifi_state_info(n, &card->state) < 0)
        {
            memset(&card->state, 0, sizeof(card->state));
            card->state.net_index = -1;
        }

        wifi_count++;
    }
}

/** The Wi-Fi card that network interface @p n is, or NULL. */
static const wifi_card *wifi_of(unsigned n)
{
    for(unsigned k = 0; k < wifi_count; k++)
        if(wifi_cards[k].state.net_index >= 0 && (unsigned)wifi_cards[k].state.net_index == n) return &wifi_cards[k];

    return NULL;
}

static void print_line(void *context, const char *line)
{
    (void)context;
    puts(line);
}

/** The Wi-Fi cards that have joined no network, so are no network interface. */
static void show_disconnected(bool all)
{
    for(unsigned k = 0; k < wifi_count; k++)
        if(wifi_cards[k].state.net_index < 0)
            ipconfig_wifi_disconnected(&wifi_cards[k].info, &wifi_cards[k].state, all, print_line, NULL);
}

static void ipv4(uint32_t address)
{ printf("%u.%u.%u.%u\n", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255); }

/** Prints @p text padded with dots to the column of the values. */
static void label(const char *text)
{
    char line[64];

    ipconfig_line(line, sizeof(line), text, "");
    fputs(line, stdout);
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

static void show(const dos64_net_interface *i, bool all, const wifi_card *wifi)
{
    printf("\n%s adapter %s:\n\n", wifi ? "Wireless LAN" : "Ethernet", i->name);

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
        printf("%s %s card\n", i->driver, wifi ? "Wi-Fi" : "network");
        label("Physical Address");
        printf("%02X-%02X-%02X-%02X-%02X-%02X\n", i->mac[0], i->mac[1], i->mac[2], i->mac[3], i->mac[4], i->mac[5]);
        label("Dhcp Enabled");
        puts(i->dhcp ? "Yes" : "No");
    }

    if(wifi) ipconfig_wifi_joined(&wifi->info, &wifi->state, all, print_line, NULL);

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

    if(wifi) ipconfig_wifi_counters(&wifi->info, &wifi->state, print_line, NULL);
}

/** Whether @p adapter names network interface @p n: by its name, or by its Wi-Fi card's, as wlan0. */
static bool names(const char *adapter, unsigned n, const dos64_net_interface *info)
{
    const wifi_card *wifi = wifi_of(n);

    return !dos64_stricmp(adapter, info->name) || (wifi && !dos64_stricmp(adapter, wifi->info.name));
}

/** Releases or renews the leases of @p adapter, or of every adapter when it is NULL. */
static int lease(int action, const char *adapter)
{
    dos64_net_interface info;
    bool                found  = false;
    int                 status = 0;

    read_wifi();

    for(unsigned n = 0;; n++)
    {
        info.size = sizeof(info);

        if(dos64_net_interface_info(n, &info) < 0) break;

        if(adapter && !names(adapter, n, &info)) continue;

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
        for(unsigned k = 0; k < wifi_count; k++)
            if(!dos64_stricmp(adapter, wifi_cards[k].info.name))
            {
                printf("\nThe Wi-Fi adapter %s has joined no network: it has no DHCP lease to %s.\n", adapter,
                       action == DOS64_DHCP_RELEASE ? "release" : "renew");
                return 1;
            }

        printf("\nThere is no adapter named %s.\n", adapter);
        return 1;
    }

    if(status == 0)
    {
        puts("\nDOS64 IP Configuration");
        read_wifi();

        for(unsigned n = 0;; n++)
        {
            info.size = sizeof(info);

            if(dos64_net_interface_info(n, &info) < 0) break;

            if(!adapter || names(adapter, n, &info)) show(&info, false, wifi_of(n));
        }

        if(!adapter) show_disconnected(false);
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
    read_wifi();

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

        show(&info, all, wifi_of(n));
    }

    show_disconnected(all);

    if(n == 0 && wifi_count == 0)
        puts("\nNo network adapter: load the driver of one with DEVICE= or DEVLOAD, such as C:\\DOS64\\VIRTIO.SYS.");

    return 0;
}
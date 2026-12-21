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
 * @file wifitest.c
 * @brief WIFITEST.EXE: lists the Wi-Fi interfaces, scans with each, and shows the networks heard (D289, D290).
 *
 *     WIFITEST [index]
 *
 * Every Wi-Fi interface without an argument, or the one of @p index. For each, its name, driver, address and channel,
 * then a scan, waited for up to 15 seconds, then the networks heard, the strongest first, with their address,
 * channel, signal, security and name, and the interface's frame counters. Ends with "WIFITEST: passed", or "WIFITEST:
 * FAILED" when a call fails, or when there is no Wi-Fi interface, with exit code 0 or 1. It lets the 802.11 layer be
 * tried on real hardware before NET knows Wi-Fi.
 */

#include <dos64/dos64.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_NETWORKS 64
#define WAIT_MS      15000
#define STEP_MS      100

/** The name of a network's security, from its DOS64_WIFI_SECURITY_* flags. */
static const char *security_name(unsigned security)
{
    if(security & DOS64_WIFI_SECURITY_RSN)
    {
        if(security & DOS64_WIFI_SECURITY_ENTERPRISE) return "WPA2-Ent";
        if(security & DOS64_WIFI_SECURITY_SAE) return security & DOS64_WIFI_SECURITY_PSK ? "WPA2/WPA3" : "WPA3";

        return "WPA2";
    }

    if(security & DOS64_WIFI_SECURITY_WPA) return security & DOS64_WIFI_SECURITY_ENTERPRISE ? "WPA-Ent" : "WPA";

    return security & DOS64_WIFI_SECURITY_WEP ? "WEP" : "open";
}

/** A network's name to print: '?' for the bytes that are not printable ASCII, "(hidden)" when not heard. */
static void printable(const dos64_wifi_network *n, char *out)
{
    if(!n->ssid_length)
    {
        snprintf(out, 33, "(hidden)");
        return;
    }

    unsigned i = 0;

    for(; i < n->ssid_length && i < 32; i++) out[i] = n->ssid[i] >= 0x20 && n->ssid[i] <= 0x7E ? n->ssid[i] : '?';

    out[i] = 0;
}

static int scan(unsigned index)
{
    dos64_wifi_interface w = {.size = sizeof(w)};
    int64_t              r = dos64_wifi_interface_info(index, &w);

    if(r < 0)
    {
        printf("Wi-Fi interface %u: error %lld\n", index, (long long)-r);
        return 1;
    }

    printf("%s: %s, %02X:%02X:%02X:%02X:%02X:%02X, %u channels, on channel %u (%u MHz), %u networks known\n", w.name,
           w.driver, w.mac[0], w.mac[1], w.mac[2], w.mac[3], w.mac[4], w.mac[5], w.channel_count, w.channel, w.mhz,
           (unsigned)w.networks);

    if((r = dos64_wifi_scan(index)) < 0)
    {
        printf("%s: the scan cannot start, error %lld\n", w.name, (long long)-r);
        return 1;
    }

    unsigned waited = 0;

    while((r = dos64_wifi_scanning(index)) == 1 && waited < WAIT_MS)
    {
        dos64_sleep(STEP_MS);
        waited += STEP_MS;
    }

    if(r < 0)
    {
        printf("%s: error %lld\n", w.name, (long long)-r);
        return 1;
    }

    printf("%s: %s after %u ms\n", w.name, r ? "still scanning" : "scanned", waited);

    static dos64_wifi_network networks[MAX_NETWORKS];
    int64_t                   count = dos64_wifi_networks(index, networks, MAX_NETWORKS);

    if(count < 0)
    {
        printf("%s: the networks cannot be read, error %lld\n", w.name, (long long)-count);
        return 1;
    }

    printf("%lld networks heard\n", (long long)count);
    printf("BSSID              Ch  MHz   dBm  Security   Rate 11n  Age Name\n");

    for(int64_t k = 0; k < count && k < MAX_NETWORKS; k++)
    {
        const dos64_wifi_network *n = &networks[k];
        char                      name[33], signal[8] = "   ?";

        printable(n, name);

        if(n->signal != DOS64_WIFI_NO_SIGNAL) snprintf(signal, sizeof(signal), "%4d", n->signal);

        printf("%02X:%02X:%02X:%02X:%02X:%02X  %2u  %4u  %s  %-9s  %3u  %s %3us %s%s\n", n->bssid[0], n->bssid[1],
               n->bssid[2], n->bssid[3], n->bssid[4], n->bssid[5], n->channel, n->mhz, signal,
               security_name(n->security), n->max_rate / 2, n->ht ? "yes" : "no ", (unsigned)(n->age / 1000), name,
               n->hidden ? " (hides its name)" : "");
    }

    if(dos64_wifi_interface_info(index, &w) == 0)
        printf("%s: %u scans; %llu frames received, %llu sent, %llu not sent\n", w.name, (unsigned)w.scans,
               (unsigned long long)w.rx_frames, (unsigned long long)w.tx_frames, (unsigned long long)w.tx_errors);

    return 0;
}

int main(int argc, char **argv)
{
    int failed = 0;

    if(argc > 1)
        failed = scan((unsigned)atoi(argv[1]));
    else
    {
        dos64_wifi_interface w     = {.size = sizeof(w)};
        unsigned             count = 0;

        while(dos64_wifi_interface_info(count, &w) == 0) count++;

        if(count == 0)
        {
            printf("No Wi-Fi interface: is its driver loaded?\n");
            failed = 1;
        }

        for(unsigned i = 0; i < count; i++) failed |= scan(i);
    }

    printf("WIFITEST: %s\n", failed ? "FAILED" : "passed");
    return failed;
}
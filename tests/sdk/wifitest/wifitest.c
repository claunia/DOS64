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
 * @brief WIFITEST.EXE: lists the Wi-Fi interfaces, scans with each, shows the networks heard, and joins and leaves a
 * network (D289, D290, D291).
 *
 *     WIFITEST [index]
 *     WIFITEST JOIN index ssid [passphrase-file [band]] [/PSK]
 *     WIFITEST LEAVE index
 *
 * Every Wi-Fi interface without an argument, or the one of @p index. For each, its name, driver, address and channel,
 * then a scan, waited for up to 30 seconds, then the networks heard, the strongest first, with their address,
 * channel, signal, security and name, and the interface's frame counters.
 *
 * JOIN joins the network named @p ssid, open, or with the passphrase on the first line of @p passphrase-file, which is
 * never shown: only its length. It shows each state the connection goes through for up to 20 seconds; once connected,
 * it waits up to 15 more for DHCP to give the network interface an address, as IPCONFIG would show it, and shows the
 * connection and the address. With @p band, 2.4, 5 or 6, and "-" for no passphrase file, it scans first and joins the
 * strongest access point of that name heard in that band, by its address, where the layer would take the strongest
 * of any band: a network of one name on two bands is then tried on each. With /PSK it gives the layer the
 * passphrase's PSK, 64 hexadecimal digits, rather than the passphrase: WPA2-Personal's key, which the layer never takes
 * for WPA3's password, so that a WPA2/WPA3 network is joined with WPA2 (D355). LEAVE leaves the network.
 *
 * Ends with "WIFITEST: passed", or "WIFITEST: FAILED" when a call fails, there is no Wi-Fi interface, or a join ends
 * without an address, with exit code 0 or 1. It lets the 802.11 layer be tried on real hardware before NET knows
 * Wi-Fi.
 */

#include <ctype.h>
#include <dos64/dos64.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psk.h"

#define MAX_NETWORKS DOS64_WIFI_NETWORKS_MAX
#define WAIT_MS      30000
#define STEP_MS      100
#define JOIN_MS      20000
#define DHCP_MS      15000

/** The name of a network's security, from its DOS64_WIFI_SECURITY_* flags. */
/** The band of a channel's frequency: 6 GHz's channel numbers are 2.4 GHz's too. */
static const char *band(unsigned mhz)
{
    if(mhz < 3000) return "2.4 GHz";

    return mhz >= 5925 ? "6 GHz" : "5 GHz";
}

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

    printf("%s: %s, %02X:%02X:%02X:%02X:%02X:%02X, %u channels, on channel %u of %s (%u MHz), country %.2s, %u "
           "networks known\n",
           w.name, w.driver, w.mac[0], w.mac[1], w.mac[2], w.mac[3], w.mac[4], w.mac[5], w.channel_count, w.channel,
           band(w.mhz), w.mhz, w.country[0] ? w.country : "--", (unsigned)w.networks);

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
    printf("BSSID              Ch  Band     MHz   dBm  Security   Rate 11n 11ax  Age Name\n");

    for(int64_t k = 0; k < count && k < MAX_NETWORKS; k++)
    {
        const dos64_wifi_network *n = &networks[k];
        char                      name[33], signal[8] = "   ?";

        printable(n, name);

        if(n->signal != DOS64_WIFI_NO_SIGNAL) snprintf(signal, sizeof(signal), "%4d", n->signal);

        printf("%02X:%02X:%02X:%02X:%02X:%02X %3u  %-7s %4u  %s  %-9s  %3u  %s %s  %3us %s%s%s\n", n->bssid[0],
               n->bssid[1], n->bssid[2], n->bssid[3], n->bssid[4], n->bssid[5], n->channel, band(n->mhz), n->mhz,
               signal, security_name(n->security), n->max_rate / 2, n->ht ? "yes" : "no ", n->he ? "yes" : "no ",
               (unsigned)(n->age / 1000), name, n->hidden ? " (hides its name)" : "",
               n->flags & DOS64_WIFI_NETWORK_REPORTED ? " (reported by a neighbour, not heard)" : "");
    }

    if(dos64_wifi_interface_info(index, &w) == 0)
        printf("%s: %u scans; %llu frames received, %llu sent, %llu not sent\n", w.name, (unsigned)w.scans,
               (unsigned long long)w.rx_frames, (unsigned long long)w.tx_frames, (unsigned long long)w.tx_errors);

    return 0;
}

static const char *state_name(unsigned state)
{
    static const char *const names[] = {"disconnected",    "searching", "authenticating", "associating",
                                        "4-way handshake", "connected", "failed"};

    return state < sizeof(names) / sizeof(names[0]) ? names[state] : "?";
}

static const char *failure_name(unsigned failure)
{
    static const char *const names[] = {"none",
                                        "network not found",
                                        "its security is not supported",
                                        "the passphrase does not suit the network",
                                        "no answer from the access point",
                                        "refused by the access point",
                                        "wrong passphrase",
                                        "the 4-way handshake failed",
                                        "deauthenticated by the access point",
                                        "disassociated by the access point",
                                        "access point lost",
                                        "device error"};

    return failure < sizeof(names) / sizeof(names[0]) ? names[failure] : "?";
}

static void show_ipv4(const char *what, uint32_t address)
{ printf("  %-12s %u.%u.%u.%u\n", what, address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255); }

/** Shows a connection's state, with its network once it has one. */
static void show_state(const dos64_wifi_state *s)
{
    char name[33];

    memcpy(name, s->ssid, sizeof(name));
    name[s->ssid_length < 32 ? s->ssid_length : 32] = 0;

    printf("  State:       %s", state_name(s->state));

    if(s->state == DOS64_WIFI_STATE_FAILED)
    {
        printf(": %s", failure_name(s->failure));

        if(s->status) printf(" (status %u)", s->status);
        if(s->reason) printf(" (reason %u)", s->reason);
    }

    printf("\n");

    if(s->state < DOS64_WIFI_STATE_AUTHENTICATING || s->state > DOS64_WIFI_STATE_CONNECTED) return;

    bool grown = s->size >= offsetof(dos64_wifi_state, width) + sizeof(s->width);

    printf("  Network:     \"%s\", %02X:%02X:%02X:%02X:%02X:%02X, channel %u of %s (%u MHz), %d dBm\n", name,
           s->bssid[0], s->bssid[1], s->bssid[2], s->bssid[3], s->bssid[4], s->bssid[5], s->channel, band(s->mhz),
           s->mhz, s->signal);

    if(grown && s->width) printf("  Channel:     %u MHz wide\n", s->width);
    printf("  Security:    %s\n", security_name(s->security));

    // The exact rate of a kernel that tells it, else rate's.
    unsigned kbps = s->size >= sizeof(*s) ? s->rate_kbps : s->rate * 500u;

    printf("  Data:        %u.%u Mbit/s", kbps / 1000, kbps % 1000 / 100);

    if(s->size >= offsetof(dos64_wifi_state, reserved2))
    {
        bool he_rate = grown && (s->link & DOS64_WIFI_LINK_HE) && s->nss && s->mcs != DOS64_WIFI_NO_MCS;

        if(he_rate)
            printf(", HE-MCS %u, %u stream%s, %s us GI", s->mcs, s->nss, s->nss == 1 ? "" : "s",
                   s->gi == 2   ? "3.2"
                   : s->gi == 1 ? "1.6"
                                : "0.8");
        else if(s->mcs != DOS64_WIFI_NO_MCS)
            printf(", %sMCS %u", s->link & DOS64_WIFI_LINK_VHT ? "VHT-" : "", s->mcs);

        if(!he_rate && (s->link & DOS64_WIFI_LINK_SHORT_GI)) printf(", short guard interval");
        if(grown && s->width > 20)
            printf(", %u MHz", s->width);
        else if(s->link & DOS64_WIFI_LINK_40MHZ)
            printf(", 40 MHz");
        else if(s->link & DOS64_WIFI_LINK_80MHZ)
            printf(", 80 MHz");

        printf("%s%s%s", s->link & DOS64_WIFI_LINK_DEVICE_RATE ? ", the card's choice" : ", the layer's choice",
               s->link & DOS64_WIFI_LINK_HE    ? "; 802.11ax"
               : s->link & DOS64_WIFI_LINK_VHT ? "; 802.11ac"
               : s->link & DOS64_WIFI_LINK_HT  ? "; 802.11n"
                                               : "; 802.11a/b/g",
               s->link & DOS64_WIFI_LINK_QOS ? ", QoS" : "");
    }

    printf("\n");
}

/** Reads the passphrase: the first line of @p path, without its line end. Its length, or -1. */
static int read_passphrase(const char *path, char *out, size_t size)
{
    FILE *file = fopen(path, "rb");

    if(!file) return -1;

    char line[128];
    int  length = -1;

    if(fgets(line, sizeof(line), file))
    {
        size_t n = strcspn(line, "\r\n");

        if(n < size)
        {
            memcpy(out, line, n);
            length = (int)n;
        }
    }

    memset(line, 0, sizeof(line));
    fclose(file);
    return length;
}

/**
 * Scans with interface @p index and gives the address of the strongest access point named @p ssid heard in the band
 * @p wanted ("2.4", "5" or "6") in @p bssid: false when the scan fails, the band is none, or none was heard there.
 */
static bool find_in_band(unsigned index, const char *ssid, const char *wanted, uint8_t bssid[6])
{
    static dos64_wifi_network networks[MAX_NETWORKS];
    size_t                    ssid_length = strlen(ssid);
    int64_t                   r           = dos64_wifi_scan(index);
    unsigned                  waited      = 0;

    if(strcmp(wanted, "2.4") && strcmp(wanted, "5") && strcmp(wanted, "6"))
    {
        printf("The band is 2.4, 5 or 6.\n");
        return false;
    }

    if(r < 0)
    {
        printf("Wi-Fi interface %u: the scan cannot start, error %lld\n", index, (long long)-r);
        return false;
    }

    while((r = dos64_wifi_scanning(index)) == 1 && waited < WAIT_MS)
    {
        dos64_sleep(STEP_MS);
        waited += STEP_MS;
    }

    int64_t count = r < 0 ? r : dos64_wifi_networks(index, networks, MAX_NETWORKS);

    if(count < 0)
    {
        printf("Wi-Fi interface %u: the networks cannot be read, error %lld\n", index, (long long)-count);
        return false;
    }

    // The strongest first, as the layer lists them.
    for(int64_t k = 0; k < count && k < MAX_NETWORKS; k++)
    {
        const dos64_wifi_network *n = &networks[k];
        const char               *b = n->mhz < 3000 ? "2.4" : n->mhz >= 5925 ? "6" : "5";

        if(n->ssid_length != ssid_length || memcmp(n->ssid, ssid, ssid_length) || strcmp(b, wanted)) continue;

        memcpy(bssid, n->bssid, 6);

        // One only a neighbour report named has no signal yet: the join scans for it.
        if(n->signal == DOS64_WIFI_NO_SIGNAL)
            printf("Of %lld networks known, the access point at %s: channel %u (%u MHz), %s\n", (long long)count,
                   band(n->mhz), n->channel, n->mhz,
                   n->flags & DOS64_WIFI_NETWORK_REPORTED ? "reported by a neighbour, not heard yet"
                                                          : "no signal told");
        else
            printf("Of %lld networks heard, the access point at %s: channel %u (%u MHz), %d dBm\n", (long long)count,
                   band(n->mhz), n->channel, n->mhz, n->signal);

        return true;
    }

    printf("No access point named \"%s\" was heard at %s GHz among %lld networks.\n", ssid, wanted, (long long)count);
    return false;
}

static int join(unsigned index, const char *ssid, const char *passphrase_file, const char *wanted, bool psk)
{
    dos64_wifi_join_request request     = {.size = sizeof(request)};
    size_t                  ssid_length = strlen(ssid);

    if(passphrase_file && !strcmp(passphrase_file, "-")) passphrase_file = NULL;

    if(ssid_length == 0 || ssid_length > sizeof(request.ssid))
    {
        printf("A network's name has 1 to 32 characters.\n");
        return 1;
    }

    memcpy(request.ssid, ssid, ssid_length);
    request.ssid_length = (uint8_t)ssid_length;

    if(wanted && !find_in_band(index, ssid, wanted, request.bssid)) return 1;

    if(passphrase_file)
    {
        int length = read_passphrase(passphrase_file, request.passphrase, sizeof(request.passphrase));

        if(length < 0)
        {
            printf("%s cannot be read, or its first line is too long.\n", passphrase_file);
            return 1;
        }

        request.passphrase_length = (uint8_t)length;
        printf("Passphrase: %d characters, from %s\n", length, passphrase_file);

        if(psk)
        {
            uint8_t key[WIFITEST_PSK_LENGTH];
            char    text[2 * WIFITEST_PSK_LENGTH + 1];

            if(!wifitest_psk(request.passphrase, (size_t)length, (const uint8_t *)ssid, ssid_length, key))
            {
                printf("/PSK: WPA2-Personal takes a passphrase of 8 to 63 characters.\n");
                memset(&request, 0, sizeof(request));
                return 1;
            }

            wifitest_psk_hex(key, text);
            memcpy(request.passphrase, text, 2 * WIFITEST_PSK_LENGTH);
            request.passphrase_length = 2 * WIFITEST_PSK_LENGTH;
            memset(key, 0, sizeof(key));
            memset(text, 0, sizeof(text));
            printf("/PSK: the passphrase's PSK given instead, for WPA2-Personal\n");
        }
    }
    else
        printf("No passphrase: an open network\n");

    int64_t r = dos64_wifi_join(index, &request);

    memset(&request, 0, sizeof(request));

    if(r < 0)
    {
        printf("Wi-Fi interface %u cannot join \"%s\": error %lld\n", index, ssid, (long long)-r);
        return 1;
    }

    printf("Joining \"%s\" with Wi-Fi interface %u\n", ssid, index);

    dos64_wifi_state state = {.size = sizeof(state)};
    int              last  = -1;
    unsigned         waited;

    for(waited = 0; waited <= JOIN_MS; waited += STEP_MS)
    {
        if((r = dos64_wifi_state_info(index, &state)) < 0)
        {
            printf("The state cannot be read: error %lld\n", (long long)-r);
            return 1;
        }

        if(state.state != last)
        {
            printf("%5u ms: %s\n", waited, state_name(state.state));
            last = state.state;
        }

        if(state.state == DOS64_WIFI_STATE_CONNECTED || state.state == DOS64_WIFI_STATE_FAILED ||
           state.state == DOS64_WIFI_STATE_DISCONNECTED)
            break;

        dos64_sleep(STEP_MS);
    }

    if(state.state != DOS64_WIFI_STATE_CONNECTED)
    {
        show_state(&state);
        return 1;
    }

    // DHCP: the network interface's address, as IPCONFIG shows it.
    dos64_net_interface net        = {.size = sizeof(net)};
    bool                configured = false;

    for(unsigned dhcp = 0; dhcp <= DHCP_MS; dhcp += STEP_MS)
    {
        if(dos64_wifi_state_info(index, &state) < 0 || state.state != DOS64_WIFI_STATE_CONNECTED) break;

        if(state.net_index >= 0 && dos64_net_interface_info((unsigned)state.net_index, &net) == 0 && net.address)
        {
            printf("%5u ms: address %u.%u.%u.%u\n", waited + dhcp, net.address >> 24, net.address >> 16 & 255,
                   net.address >> 8 & 255, net.address & 255);
            configured = true;
            break;
        }

        dos64_sleep(STEP_MS);
    }

    show_state(&state);

    if(state.net_index >= 0 && dos64_net_interface_info((unsigned)state.net_index, &net) == 0)
    {
        printf("  Interface:   %s, network interface %d\n", net.name, state.net_index);
        show_ipv4("Address:", net.address);
        show_ipv4("Subnet mask:", net.netmask);
        show_ipv4("Router:", net.router);

        for(int d = 0; d < 3 && net.dns[d]; d++) show_ipv4("DNS server:", net.dns[d]);
    }

    printf("  Frames:      %llu data received, %llu sent, %llu dropped, %llu not decrypted, %llu replayed\n",
           (unsigned long long)state.rx_data, (unsigned long long)state.tx_data, (unsigned long long)state.rx_dropped,
           (unsigned long long)state.decrypt_errors, (unsigned long long)state.replays);

    if(!configured) printf("No address from DHCP in %u seconds.\n", DHCP_MS / 1000);

    return configured ? 0 : 1;
}

static int leave(unsigned index)
{
    int64_t r = dos64_wifi_leave(index);

    if(r < 0)
    {
        printf("Wi-Fi interface %u cannot leave its network: error %lld\n", index, (long long)-r);
        return 1;
    }

    printf("Wi-Fi interface %u left its network\n", index);
    return 0;
}

/** Whether a word is @p command, whatever its case. */
static bool is(const char *word, const char *command)
{
    while(*word && toupper((unsigned char)*word) == *command)
    {
        word++;
        command++;
    }

    return !*word && !*command;
}

int main(int argc, char **argv)
{
    int  failed = 0;
    bool psk    = false;

    // /PSK, wherever it is after JOIN's index and name.
    for(int i = 4; i < argc; i++)
        if(is(argv[i], "/PSK"))
        {
            psk = true;

            for(int j = i; j + 1 < argc; j++) argv[j] = argv[j + 1];

            argc--;
            break;
        }

    if(argc >= 4 && is(argv[1], "JOIN"))
        failed = join((unsigned)atoi(argv[2]), argv[3], argc > 4 ? argv[4] : NULL, argc > 5 ? argv[5] : NULL, psk);
    else if(argc >= 3 && is(argv[1], "LEAVE"))
        failed = leave((unsigned)atoi(argv[2]));
    else if(argc > 1 && (is(argv[1], "JOIN") || is(argv[1], "LEAVE")))
    {
        printf("WIFITEST [index]\nWIFITEST JOIN index ssid [passphrase-file [band]] [/PSK]\nWIFITEST LEAVE index\n");
        failed = 1;
    }
    else if(argc > 1)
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
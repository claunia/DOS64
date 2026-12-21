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
 * @file wifi.c
 * @brief IPCONFIG's lines, and the Wi-Fi side of a wireless adapter, without a system call.
 */

#include <stdio.h>
#include <string.h>

#include "wifi.h"

void ipconfig_line(char *out, size_t size, const char *label, const char *value)
{
    char   padded[37];
    size_t length = strlen(label);

    if(length > 36) length = 36;

    memcpy(padded, label, length);

    // Dots on even columns, as IPCONFIG lines its values up.
    for(size_t i = length; i < 36; i++) padded[i] = i % 2 ? ' ' : '.';

    padded[36] = '\0';
    snprintf(out, size, "        %s: %s", padded, value);
}

static void print_line(ipconfig_print print, void *context, const char *label, const char *value)
{
    char line[128];

    ipconfig_line(line, sizeof(line), label, value);
    print(context, line);
}

void ipconfig_ssid(const char *ssid, unsigned length, char out[33])
{
    unsigned i = 0;

    for(; i < length && i < 32; i++) out[i] = ssid[i] >= 0x20 && ssid[i] <= 0x7E ? ssid[i] : '?';

    out[i] = '\0';
}

const char *ipconfig_security(unsigned security)
{
    if(security & DOS64_WIFI_SECURITY_ENTERPRISE) return "Enterprise";

    if(security & DOS64_WIFI_SECURITY_SAE) return "WPA3-Personal";

    if((security & DOS64_WIFI_SECURITY_RSN) && (security & DOS64_WIFI_SECURITY_PSK)) return "WPA2-Personal";

    if(security & DOS64_WIFI_SECURITY_WPA) return "WPA-Personal";

    if(security & DOS64_WIFI_SECURITY_WEP) return "WEP";

    return "Open";
}

void ipconfig_signal(int signal, char *out, size_t size)
{
    if(signal == DOS64_WIFI_NO_SIGNAL)
    {
        snprintf(out, size, "Unknown");
        return;
    }

    const char *quality = signal >= -55 ? "excellent" : signal >= -67 ? "good" : signal >= -75 ? "fair" : "weak";

    snprintf(out, size, "%d dBm (%s)", signal, quality);
}

void ipconfig_channel(unsigned channel, unsigned mhz, unsigned width, bool all, char *out, size_t size)
{
    const char *band     = mhz < 3000 ? "2.4 GHz" : mhz >= 5925 ? "6 GHz" : "5 GHz";
    char        wide[16] = "";

    if(width > 20) snprintf(wide, sizeof(wide), ", %u MHz", width);

    if(all)
        snprintf(out, size, "%u (%s, %u MHz%s)", channel, band, mhz, wide);
    else
        snprintf(out, size, "%u (%s%s)", channel, band, wide);
}

void ipconfig_rate(uint32_t kbps, char *out, size_t size)
{
    uint32_t tenths = (kbps + 50) / 100;

    if(tenths % 10)
        snprintf(out, size, "%u.%u Mbit/s", (unsigned)(tenths / 10), (unsigned)(tenths % 10));
    else
        snprintf(out, size, "%u Mbit/s", (unsigned)(tenths / 10));
}

// A kernel before 802.11n's growth tells the rate in 500 kbit/s alone; before 802.11ax's, no width, streams nor GI.
static bool exact_rate(const dos64_wifi_state *state) { return state->size >= offsetof(dos64_wifi_state, reserved2); }

static bool wide_state(const dos64_wifi_state *state)
{ return state->size >= offsetof(dos64_wifi_state, width) + sizeof(state->width); }

/** Whether the card chose the rate, and tells its MCS. */
static bool has_mcs(const dos64_wifi_state *state)
{ return exact_rate(state) && (state->link & DOS64_WIFI_LINK_DEVICE_RATE) && state->mcs != DOS64_WIFI_NO_MCS; }

unsigned ipconfig_width(const dos64_wifi_state *state) { return wide_state(state) ? state->width : 0; }

void ipconfig_link_rate(const dos64_wifi_state *state, char *out, size_t size)
{
    uint32_t kbps = exact_rate(state) && state->rate_kbps ? state->rate_kbps : state->rate * 500u;

    ipconfig_rate(kbps, out, size);

    size_t at = strlen(out);

    if(at >= size || !has_mcs(state)) return;

    // The width is the channel's line's, the streams and the guard interval /ALL's: each line within 79 columns.
    snprintf(out + at, size - at, ", %sMCS %u",
             state->link & DOS64_WIFI_LINK_HE    ? "HE-"
             : state->link & DOS64_WIFI_LINK_VHT ? "VHT-"
                                                 : "",
             state->mcs);
}

bool ipconfig_streams(const dos64_wifi_state *state, char *out, size_t size)
{
    if(!has_mcs(state)) return false;

    // 802.11ac and ax tell their streams; 802.11n's MCS holds them, 8 to a stream.
    unsigned nss = wide_state(state) && state->nss ? state->nss : state->mcs / 8u + 1u;

    snprintf(out, size, "%u", nss);
    return true;
}

bool ipconfig_guard_interval(const dos64_wifi_state *state, char *out, size_t size)
{
    if(!has_mcs(state)) return false;

    if((state->link & DOS64_WIFI_LINK_HE) && wide_state(state))
        snprintf(out, size, "%s us", state->gi == 2 ? "3.2" : state->gi == 1 ? "1.6" : "0.8");
    else
        snprintf(out, size, "%s", state->link & DOS64_WIFI_LINK_SHORT_GI ? "0.4 us (short)" : "0.8 us");

    return true;
}

static const char *plural(uint32_t n) { return n == 1 ? "" : "s"; }

void ipconfig_connected_for(uint32_t ms, char *out, size_t size)
{
    uint32_t seconds = ms / 1000, days = seconds / 86400, hours = seconds / 3600 % 24, minutes = seconds / 60 % 60;

    if(days)
        snprintf(out, size, "%u day%s %u hour%s", days, plural(days), hours, plural(hours));
    else if(hours)
        snprintf(out, size, "%u hour%s %u minute%s", hours, plural(hours), minutes, plural(minutes));
    else if(minutes)
        snprintf(out, size, "%u minute%s", minutes, plural(minutes));
    else
        snprintf(out, size, "%u second%s", seconds, plural(seconds));
}

/** Whether a failure is the end of a connection, not of a join. */
static bool ended(unsigned failure)
{
    return failure == DOS64_WIFI_FAIL_DEAUTHENTICATED || failure == DOS64_WIFI_FAIL_DISASSOCIATED ||
           failure == DOS64_WIFI_FAIL_LOST;
}

const char *ipconfig_wifi_state(const dos64_wifi_state *state)
{
    switch(state->state)
    {
        case DOS64_WIFI_STATE_SEARCHING:
            return "Searching for the network";
        case DOS64_WIFI_STATE_AUTHENTICATING:
            return "Authenticating";
        case DOS64_WIFI_STATE_ASSOCIATING:
            return "Associating";
        case DOS64_WIFI_STATE_HANDSHAKE:
            return "Checking the passphrase";
        case DOS64_WIFI_STATE_CONNECTED:
            return "Connected";
        case DOS64_WIFI_STATE_FAILED:
            return ended(state->failure) ? "Connection ended" : "Join failed";
        default:
            return "Not joined to a network";
    }
}

void ipconfig_wifi_reason(const dos64_wifi_state *state, char *out, size_t size)
{
    out[0] = '\0';

    if(state->state != DOS64_WIFI_STATE_FAILED) return;

    switch(state->failure)
    {
        case DOS64_WIFI_FAIL_NOT_FOUND:
            snprintf(out, size, "Network not found");
            break;
        case DOS64_WIFI_FAIL_UNSUPPORTED:
            snprintf(out, size, "Security not supported");
            break;
        case DOS64_WIFI_FAIL_PASSPHRASE:
            snprintf(out, size, "Passphrase missing or not needed");
            break;
        case DOS64_WIFI_FAIL_NO_ANSWER:
            snprintf(out, size, "No answer from the access point");
            break;
        case DOS64_WIFI_FAIL_REFUSED:
            snprintf(out, size, "Refused, status %u", state->status);
            break;
        case DOS64_WIFI_FAIL_WRONG_PASSPHRASE:
            snprintf(out, size, "Wrong passphrase");
            break;
        case DOS64_WIFI_FAIL_HANDSHAKE:
            snprintf(out, size, "Handshake failed");
            break;
        case DOS64_WIFI_FAIL_DEAUTHENTICATED:
            snprintf(out, size, "Deauthenticated, reason %u", state->reason);
            break;
        case DOS64_WIFI_FAIL_DISASSOCIATED:
            snprintf(out, size, "Disassociated, reason %u", state->reason);
            break;
        case DOS64_WIFI_FAIL_LOST:
            snprintf(out, size, "Access point no longer heard");
            break;
        case DOS64_WIFI_FAIL_DEVICE:
            snprintf(out, size, "The card could not tune or send");
            break;
        default:
            snprintf(out, size, "Failure %u", state->failure);
            break;
    }
}

void ipconfig_country(const dos64_wifi_interface *wifi, char *out, size_t size)
{
    // A kernel before the regulatory country leaves the letters 0.
    if(!wifi->country[0])
        snprintf(out, size, "%s", "");
    else if(wifi->country[0] == '0' && wifi->country[1] == '0')
        snprintf(out, size, "None: the world's rules");
    else
        snprintf(out, size, "%c%c", wifi->country[0], wifi->country[1]);
}

static void mac(const uint8_t m[6], char out[18])
{ snprintf(out, 18, "%02X-%02X-%02X-%02X-%02X-%02X", m[0], m[1], m[2], m[3], m[4], m[5]); }

void ipconfig_wifi_joined(const dos64_wifi_interface *wifi, const dos64_wifi_state *state, bool all,
                          ipconfig_print print, void *context)
{
    char value[80], name[33];

    snprintf(value, sizeof(value), "%s, %s", wifi->name, wifi->driver);
    print_line(print, context, "Wi-Fi Interface", value);
    ipconfig_ssid(state->ssid, state->ssid_length, name);
    print_line(print, context, "Network (SSID)", name);

    if(all)
    {
        mac(state->bssid, value);
        print_line(print, context, "Access Point (BSSID)", value);
        ipconfig_country(wifi, value, sizeof(value));

        if(value[0]) print_line(print, context, "Regulatory Country", value);
    }

    ipconfig_channel(state->channel, state->mhz, ipconfig_width(state), all, value, sizeof(value));
    print_line(print, context, "Channel", value);
    ipconfig_signal(state->signal, value, sizeof(value));
    print_line(print, context, "Signal", value);
    print_line(print, context, "Security", ipconfig_security(state->security));
    ipconfig_link_rate(state, value, sizeof(value));
    print_line(print, context, "Data Rate", value);

    if(all && ipconfig_streams(state, value, sizeof(value))) print_line(print, context, "Spatial Streams", value);

    if(all && ipconfig_guard_interval(state, value, sizeof(value))) print_line(print, context, "Guard Interval", value);
    ipconfig_connected_for(state->connected_ms, value, sizeof(value));
    print_line(print, context, "Connected For", value);
}

void ipconfig_wifi_counters(const dos64_wifi_interface *wifi, const dos64_wifi_state *state, ipconfig_print print,
                            void *context)
{
    char value[96];

    // Values of 33 columns at most beside the labels' 46, for lines of 79: counts of millions of frames fit.
    snprintf(value, sizeof(value), "%llu in, %llu out, %llu unsent", (unsigned long long)wifi->rx_frames,
             (unsigned long long)wifi->tx_frames, (unsigned long long)wifi->tx_errors);
    print_line(print, context, "802.11 Frames", value);

    if(state->state != DOS64_WIFI_STATE_CONNECTED) return;

    snprintf(value, sizeof(value), "%llu in, %llu out, %llu dropped", (unsigned long long)state->rx_data,
             (unsigned long long)state->tx_data, (unsigned long long)state->rx_dropped);
    print_line(print, context, "Data Frames", value);
    snprintf(value, sizeof(value), "%llu not decrypted, %llu replayed", (unsigned long long)state->decrypt_errors,
             (unsigned long long)state->replays);
    print_line(print, context, "Frames Refused", value);
}

void ipconfig_wifi_disconnected(const dos64_wifi_interface *wifi, const dos64_wifi_state *state, bool all,
                                ipconfig_print print, void *context)
{
    char value[64], name[33];

    print(context, "");
    snprintf(value, sizeof(value), "Wireless LAN adapter %s:", wifi->name);
    print(context, value);
    print(context, "");
    print_line(print, context, "Media State", "Media disconnected");
    print_line(print, context, "Wi-Fi State", ipconfig_wifi_state(state));
    ipconfig_wifi_reason(state, value, sizeof(value));

    if(value[0]) print_line(print, context, "Reason", value);

    if(state->state != DOS64_WIFI_STATE_DISCONNECTED && state->ssid_length)
    {
        ipconfig_ssid(state->ssid, state->ssid_length, name);
        print_line(print, context, "Network (SSID)", name);
    }

    if(!all)
    {
        snprintf(value, sizeof(value), "%s, %s", wifi->name, wifi->driver);
        print_line(print, context, "Wi-Fi Interface", value);
        return;
    }

    snprintf(value, sizeof(value), "%s Wi-Fi card", wifi->driver);
    print_line(print, context, "Description", value);
    mac(wifi->mac, value);
    print_line(print, context, "Physical Address", value);
    ipconfig_country(wifi, value, sizeof(value));

    if(value[0]) print_line(print, context, "Regulatory Country", value);

    snprintf(value, sizeof(value), "%u, in %u scan%s", wifi->networks, wifi->scans, wifi->scans == 1 ? "" : "s");
    print_line(print, context, "Networks Heard", value);
    ipconfig_wifi_counters(wifi, state, print, context);
}
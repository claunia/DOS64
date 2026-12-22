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
 * @brief NET's Wi-Fi words and lists: networks grouped by name, security in words, signal bars, the passphrase's
 * check, the lines of the list and the table, and a join's phases and failures in plain words.
 */

#include "wifi.h"

#include <stdio.h>
#include <string.h>

const char *wifi_security_name(unsigned security)
{
    if(security & DOS64_WIFI_SECURITY_ENTERPRISE) return "Enterprise";

    if(security & DOS64_WIFI_SECURITY_RSN)
    {
        if(security & DOS64_WIFI_SECURITY_SAE) return security & DOS64_WIFI_SECURITY_PSK ? "WPA2/WPA3" : "WPA3";

        return "WPA2";
    }

    if(security & DOS64_WIFI_SECURITY_WPA) return "WPA";

    return security & DOS64_WIFI_SECURITY_WEP ? "WEP" : "Open";
}

bool wifi_joinable(unsigned security)
{
    if(!security) return true;

    // WPA2-Personal's PSK, WPA3-Personal's SAE, or both: the layer joins a network of both with SAE.
    return (security & DOS64_WIFI_SECURITY_RSN) && (security & (DOS64_WIFI_SECURITY_PSK | DOS64_WIFI_SECURITY_SAE)) &&
           !(security & DOS64_WIFI_SECURITY_ENTERPRISE);
}

void wifi_name(const char *ssid, unsigned length, char out[33])
{
    if(!length)
    {
        strcpy(out, "(hidden)");
        return;
    }

    unsigned i = 0;

    for(; i < length && i < 32; i++) out[i] = ssid[i] >= 0x20 && ssid[i] <= 0x7E ? ssid[i] : '?';

    out[i] = '\0';
}

bool wifi_is_named(const wifi_entry *entry, const char *ssid, unsigned length)
{ return length && entry->network.ssid_length == length && !memcmp(entry->network.ssid, ssid, length); }

unsigned wifi_group(const dos64_wifi_network *networks, unsigned count, wifi_entry *entries, unsigned max)
{
    unsigned made = 0;

    for(unsigned i = 0; i < count; i++)
    {
        const dos64_wifi_network *n = &networks[i];
        int                       k = n->ssid_length ? wifi_find(entries, made, n->ssid, n->ssid_length) : -1;

        if(k >= 0)
        {
            entries[k].access_points++;

            if(n->signal > entries[k].network.signal) entries[k].network = *n;

            continue;
        }

        if(made == max) continue;

        entries[made].network       = *n;
        entries[made].access_points = 1;
        made++;
    }

    // The strongest first, those of the same signal in the order heard.
    for(unsigned i = 1; i < made; i++)
    {
        wifi_entry moved = entries[i];
        unsigned   j     = i;

        for(; j > 0 && entries[j - 1].network.signal < moved.network.signal; j--) entries[j] = entries[j - 1];

        entries[j] = moved;
    }

    return made;
}

int wifi_find(const wifi_entry *entries, unsigned count, const char *ssid, unsigned length)
{
    for(unsigned i = 0; i < count; i++)
        if(wifi_is_named(&entries[i], ssid, length)) return (int)i;

    return -1;
}

unsigned wifi_bars(int signal)
{
    if(signal == DOS64_WIFI_NO_SIGNAL) return 0;
    if(signal >= -55) return 4;
    if(signal >= -67) return 3;
    if(signal >= -75) return 2;

    return signal >= -85 ? 1 : 0;
}

const char *wifi_band(unsigned mhz)
{
    if(mhz < 3000) return "2.4 GHz";

    return mhz >= 5925 ? "6 GHz" : "5 GHz";
}

static bool hexadecimal(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

bool wifi_passphrase_valid(const char *text)
{
    size_t length = strlen(text);
    bool   hex    = length == 64;

    for(size_t i = 0; i < length; i++)
    {
        if(text[i] < 0x20 || text[i] > 0x7E) return false;

        if(!hexadecimal(text[i])) hex = false;
    }

    return (length >= 8 && length <= 63) || hex;
}

/** Whether a network is WPA3-Personal alone: SAE without PSK, whose passwords may be shorter or longer. */
static bool sae_only(unsigned security)
{ return (security & DOS64_WIFI_SECURITY_SAE) && !(security & DOS64_WIFI_SECURITY_PSK); }

bool wifi_passphrase_fits(const char *text, unsigned security)
{
    if(!sae_only(security)) return wifi_passphrase_valid(text);

    size_t length = strlen(text);

    for(size_t i = 0; i < length; i++)
        if((unsigned char)text[i] < 0x20 || text[i] == 0x7F) return false;

    return length >= 1 && length <= 64;  // What a join request holds.
}

const char *wifi_passphrase_rule(unsigned security)
{ return sae_only(security) ? "1 to 64 characters." : "8 to 63 characters, or 64 hex digits."; }

void wifi_line(const wifi_entry *entry, bool joined, char lit, char unlit, char *out, size_t size)
{
    const dos64_wifi_network *n = &entry->network;
    char                      name[33], bars[5], dbm[9];
    unsigned                  shown = wifi_bars(n->signal);

    wifi_name(n->ssid, n->ssid_length, name);

    for(unsigned i = 0; i < 4; i++) bars[i] = i < shown ? lit : unlit;

    bars[4] = '\0';

    if(n->signal == DOS64_WIFI_NO_SIGNAL)
        snprintf(dbm, sizeof(dbm), "%8s", "?");
    else
        snprintf(dbm, sizeof(dbm), "%4d dBm", n->signal);

    // A network only a neighbour report named was not heard: its security is not known yet, which "Open" would hide.
    bool unknown = (n->flags & DOS64_WIFI_NETWORK_REPORTED) && n->signal == DOS64_WIFI_NO_SIGNAL && !n->security;

    snprintf(out, size, "%c %-32s %s %s %-10s %3u %s", joined ? '*' : ' ', name, bars, dbm,
             unknown ? "?" : wifi_security_name(n->security), n->channel, wifi_band(n->mhz));
}

void wifi_heading(char *out, size_t size, unsigned indent, bool hotkey)
{
    // The name's column is 32 cells; the '&' takes none.
    snprintf(out, size, "%*s  %-*s %-13s %-10s %3s %s", (int)indent, "", hotkey ? 33 : 32,
             hotkey ? "&Network" : "Network", "Signal", "Security", "Ch", "Band");
}

void wifi_ipv4(uint32_t address, char out[16])
{
    snprintf(out, 16, "%u.%u.%u.%u", (unsigned)(address >> 24), (unsigned)(address >> 16 & 255),
             (unsigned)(address >> 8 & 255), (unsigned)(address & 255));
}

wifi_phase wifi_phase_of(unsigned state, bool has_address, uint32_t waited_ms, uint32_t connected_ms)
{
    switch(state)
    {
        case DOS64_WIFI_STATE_CONNECTED:
            if(has_address) return WIFI_PHASE_DONE;

            return connected_ms >= WIFI_DHCP_MS ? WIFI_PHASE_NO_ADDRESS : WIFI_PHASE_ADDRESS;
        case DOS64_WIFI_STATE_FAILED:
            return WIFI_PHASE_FAILED;
        case DOS64_WIFI_STATE_DISCONNECTED:
            return WIFI_PHASE_STOPPED;
        default:
            break;
    }

    if(waited_ms >= WIFI_JOIN_MS) return WIFI_PHASE_TIMED_OUT;

    switch(state)
    {
        case DOS64_WIFI_STATE_AUTHENTICATING:
            return WIFI_PHASE_AUTHENTICATING;
        case DOS64_WIFI_STATE_ASSOCIATING:
            return WIFI_PHASE_ASSOCIATING;
        case DOS64_WIFI_STATE_HANDSHAKE:
            return WIFI_PHASE_HANDSHAKE;
        default:
            return WIFI_PHASE_SEARCHING;
    }
}

const char *wifi_phase_text(wifi_phase phase)
{
    switch(phase)
    {
        case WIFI_PHASE_SEARCHING:
            return "Looking for the network...";
        case WIFI_PHASE_AUTHENTICATING:
            return "Authenticating with the access point...";
        case WIFI_PHASE_ASSOCIATING:
            return "Associating with the access point...";
        case WIFI_PHASE_HANDSHAKE:
            return "Checking the passphrase...";
        case WIFI_PHASE_ADDRESS:
            return "Getting an address from DHCP...";
        case WIFI_PHASE_DONE:
            return "Connected.";
        case WIFI_PHASE_NO_ADDRESS:
            return "Connected, without an address.";
        case WIFI_PHASE_FAILED:
            return "The join failed.";
        case WIFI_PHASE_TIMED_OUT:
            return "The network did not answer in time.";
        case WIFI_PHASE_STOPPED:
            return "Stopped.";
    }

    return "";
}

void wifi_failure_text(unsigned failure, unsigned status, unsigned reason, char *out, size_t size)
{
    switch(failure)
    {
        case DOS64_WIFI_FAIL_NOT_FOUND:
            snprintf(out, size, "The network was not found: it is out of range, or its name is not right.");
            break;
        case DOS64_WIFI_FAIL_UNSUPPORTED:
            snprintf(out, size, "The network's security is not supported yet.");
            break;
        case DOS64_WIFI_FAIL_PASSPHRASE:
            snprintf(out, size, "The network needs a passphrase, or it is open and needs none.");
            break;
        case DOS64_WIFI_FAIL_NO_ANSWER:
            snprintf(out, size, "The access point did not answer.");
            break;
        case DOS64_WIFI_FAIL_REFUSED:
            snprintf(out, size, "The access point refused the connection, with status %u.", status);
            break;
        case DOS64_WIFI_FAIL_WRONG_PASSPHRASE:
            snprintf(out, size, "The passphrase is wrong.");
            break;
        case DOS64_WIFI_FAIL_HANDSHAKE:
            snprintf(out, size, "The access point did not finish checking the passphrase.");
            break;
        case DOS64_WIFI_FAIL_DEAUTHENTICATED:
            snprintf(out, size, "The access point ended the connection, with reason %u.", reason);
            break;
        case DOS64_WIFI_FAIL_DISASSOCIATED:
            snprintf(out, size, "The access point ended the association, with reason %u.", reason);
            break;
        case DOS64_WIFI_FAIL_LOST:
            snprintf(out, size, "The access point is not heard any more: it is out of range.");
            break;
        case DOS64_WIFI_FAIL_DEVICE:
            snprintf(out, size, "The Wi-Fi card could not tune to the network's channel, or send.");
            break;
        default:
            snprintf(out, size, "The join failed.");
            break;
    }
}

int wifi_exit_code(wifi_phase phase, unsigned failure)
{
    switch(phase)
    {
        case WIFI_PHASE_DONE:
            return 0;
        case WIFI_PHASE_NO_ADDRESS:
            return 5;
        case WIFI_PHASE_FAILED:
            if(failure == DOS64_WIFI_FAIL_UNSUPPORTED) return 4;

            if(failure == DOS64_WIFI_FAIL_WRONG_PASSPHRASE || failure == DOS64_WIFI_FAIL_HANDSHAKE ||
               failure == DOS64_WIFI_FAIL_PASSPHRASE)
                return 3;

            return 2;
        default:
            return 2;
    }
}

void wifi_wipe(void *memory, size_t size)
{
    volatile unsigned char *p = memory;

    while(size--) *p++ = 0;
}

bool wifi_network_of(const char *ssid, size_t ssid_length, const char *passphrase, wificfg_network *network)
{
    size_t length = strlen(passphrase);

    memset(network, 0, sizeof(*network));

    if(!ssid_length || ssid_length > WIFICFG_SSID_MAX || length > WIFICFG_PASSPHRASE_MAX ||
       !wificfg_writable(ssid, ssid_length) || (length && !wificfg_writable(passphrase, length)))
        return false;

    memcpy(network->ssid, ssid, ssid_length);
    network->ssid_length = (uint8_t)ssid_length;
    memcpy(network->passphrase, passphrase, length);
    network->passphrase_length = (uint8_t)length;
    return true;
}
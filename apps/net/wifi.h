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
 * @file wifi.h
 * @brief NET's Wi-Fi words and lists: what NET SCAN, NET JOIN and NET LEAVE show, without the screen or the card.
 *
 * The networks the 802.11 layer heard are access points; NET shows one line per network name, the strongest access
 * point of the name, with its signal as bars and dBm, its security in words, its channel and band. A join goes
 * through phases, from the layer's states and the network interface's address, each told in plain words, and ends
 * connected, or with a failure told in plain words and an exit code. Nothing here calls DOS64, so that the host's
 * tests build it as it is.
 */

#ifndef DOS64_NET_WIFI_H
#define DOS64_NET_WIFI_H

#include <dos64/syscalls.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <wificfg/wificfg.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** The cells of a network's line, without its null: what wifi_line() writes, and its heading. */
#define WIFI_LINE_WIDTH 71

/** How long a join may take to connect, and then DHCP to give an address, in milliseconds. */
#define WIFI_JOIN_MS 30000
#define WIFI_DHCP_MS 15000

/** The longest passphrase typed, with its null: 64 hexadecimal digits, and one more to tell a longer one. */
#define WIFI_PASSPHRASE_SIZE 66

    /** A network name, the strongest access point of the name, and how many were heard; or a hidden one, alone. */
    typedef struct
    {
        dos64_wifi_network network;
        unsigned           access_points;
    } wifi_entry;

    /** Where a join is. */
    typedef enum
    {
        WIFI_PHASE_SEARCHING,       ///< Scanning for the network.
        WIFI_PHASE_AUTHENTICATING,  ///< 802.11's authentication.
        WIFI_PHASE_ASSOCIATING,     ///< The association.
        WIFI_PHASE_HANDSHAKE,       ///< WPA's handshake: the passphrase checked.
        WIFI_PHASE_ADDRESS,         ///< Connected; DHCP has not given an address yet.
        WIFI_PHASE_DONE,            ///< Connected, with an address.
        WIFI_PHASE_NO_ADDRESS,      ///< Connected, but no address came in WIFI_DHCP_MS.
        WIFI_PHASE_FAILED,          ///< The layer failed the join: dos64_wifi_state's failure says why.
        WIFI_PHASE_TIMED_OUT,       ///< Not connected in WIFI_JOIN_MS.
        WIFI_PHASE_STOPPED,         ///< Left before it connected.
    } wifi_phase;

    /** A network's security in words: Open, WEP, WPA, WPA2, WPA2/WPA3, WPA3 or Enterprise. */
    const char *wifi_security_name(unsigned security);

    /** Whether DOS64 joins a network of @p security: an open one, WPA2-Personal, WPA3-Personal, or both at once. */
    bool wifi_joinable(unsigned security);

    /** A network's name to show, at most 32 characters: '?' for bytes that are not printable ASCII, or "(hidden)". */
    void wifi_name(const char *ssid, unsigned length, char out[33]);

    /** Whether @p entry is the network of @p ssid, byte for byte; a hidden one never is. */
    bool wifi_is_named(const wifi_entry *entry, const char *ssid, unsigned length);

    /**
     * Groups @p count access points into one entry per name, the strongest of each, hidden ones each alone, the
     * strongest first; at most @p max. The entries made.
     */
    unsigned wifi_group(const dos64_wifi_network *networks, unsigned count, wifi_entry *entries, unsigned max);

    /** The entry of a name, or -1. */
    int wifi_find(const wifi_entry *entries, unsigned count, const char *ssid, unsigned length);

    /** A signal in dBm as bars, 0 to 4: 0 for DOS64_WIFI_NO_SIGNAL or below -85 dBm. */
    unsigned wifi_bars(int signal);

    /** A channel's band: "2.4 GHz", "5 GHz" or "6 GHz". */
    const char *wifi_band(unsigned mhz);

    /** Whether @p text is a passphrase WPA2 takes: 8 to 63 printable ASCII characters, or 64 hexadecimal digits. */
    bool wifi_passphrase_valid(const char *text);

    /**
     * Whether @p text is a passphrase a network of @p security takes: WPA3-Personal alone, SAE, takes 1 to 64
     * characters, any but control characters; the others what WPA2 takes.
     */
    bool wifi_passphrase_fits(const char *text, unsigned security);

    /** The rule wifi_passphrase_fits() checks for @p security, in words, for the prompts. */
    const char *wifi_passphrase_rule(unsigned security);

    /**
     * An entry's line, WIFI_LINE_WIDTH cells: a mark ('*' when @p joined), its name, its bars (@p lit and @p unlit
     * characters), its signal in dBm, its security, channel and band.
     */
    void wifi_line(const wifi_entry *entry, bool joined, char lit, char unlit, char *out, size_t size);

    /** The heading of wifi_line()'s columns, from @p indent blanks; with @p hotkey, the first marked with '&'. */
    void wifi_heading(char *out, size_t size, unsigned indent, bool hotkey);

    /** An IPv4 address, as 192.168.1.20. */
    void wifi_ipv4(uint32_t address, char out[16]);

    /** The phase of a join from the layer's @p state, whether the network interface has an address, and the times. */
    wifi_phase wifi_phase_of(unsigned state, bool has_address, uint32_t waited_ms, uint32_t connected_ms);

    /** A phase that goes on, in words, such as "Checking the passphrase...". */
    const char *wifi_phase_text(wifi_phase phase);

    /** Why a join failed, as a sentence: @p failure is DOS64_WIFI_FAIL_*, with the access point's codes. */
    void wifi_failure_text(unsigned failure, unsigned status, unsigned reason, char *out, size_t size);

    /**
     * NET JOIN's exit code for a join that ended in @p phase: 0 connected, 2 failed, 3 for the passphrase, 4 for a
     * security DOS64 does not do, 5 connected without an address.
     */
    int wifi_exit_code(wifi_phase phase, unsigned failure);

    /**
     * @p ssid and @p passphrase, "" for an open network, as NET.CFG saves them (D296): false when they cannot be
     * written, as a name or passphrase too long or with a control character.
     */
    bool wifi_network_of(const char *ssid, size_t ssid_length, const char *passphrase, wificfg_network *network);

    /** Wipes @p size bytes, as a passphrase is once used, in a way the compiler keeps. */
    void wifi_wipe(void *memory, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_WIFI_H
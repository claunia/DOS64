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
 * @brief The kernel's 802.11 layer's logic, which touches no device (D289, D290): management frames built and read,
 * the networks heard, and the scan's steps through the channels.
 *
 * The kernel's side, net/wifi/wifi.c, drives the devices with it; the host's unit tests compile it too.
 */

#ifndef DOS64_NET_WIFI_H
#define DOS64_NET_WIFI_H

#include <dos64/syscalls.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define WIFI_SSID_MAX     32     ///< An SSID's bytes.
#define WIFI_RATES_MAX    16     ///< The rates a network's Supported Rates and Extended Supported Rates give.
#define WIFI_BSS_MAX      64     ///< The networks a device keeps.
#define WIFI_BSS_AGE      60000  ///< Milliseconds a network is kept after it was last heard.
#define WIFI_CHANNELS_MAX 64     ///< The channels a scan goes through.
#define WIFI_DWELL_ACTIVE 120    ///< Milliseconds on a channel where a probe request is sent.
#define WIFI_DWELL_PASS   150    ///< Milliseconds on a passive one: more than a beacon interval, 102.4 ms.
#define WIFI_FRAME_MAX    2346   ///< The longest 802.11 frame, without its FCS: 2312 bytes of body.
#define WIFI_RATE_BASIC   0x80   ///< In a Supported Rates element, a rate every station of the network must have.

    /** A channel, as the layer goes through them: dos64_wifi_channel's fields. */
    typedef struct
    {
        uint16_t mhz;
        uint8_t  number;
        uint8_t  flags;  ///< DOS64_WIFI_CHANNEL_PASSIVE's value, 0x01.
    } wifi_channel;

#define WIFI_CHANNEL_PASSIVE 0x01

    /** What a beacon or a probe response tells of its network. */
    typedef struct
    {
        const uint8_t *bssid;
        const uint8_t *ssid;  ///< Not terminated; NULL without an SSID element.
        uint8_t        ssid_length;
        bool           hidden;    ///< The SSID is empty, or all zeros.
        uint8_t        channel;   ///< The DS Parameter Set's, else the HT Operation's; 0 without either.
        uint16_t       interval;  ///< Beacon interval, in TUs of 1024 microseconds.
        uint16_t       capabilities;
        uint16_t       security;  ///< DOS64_WIFI_SECURITY_*.
        bool           ht;        ///< It has an HT Capabilities element: 802.11n.
        bool           probe_response;
        uint8_t        rates[WIFI_RATES_MAX];  ///< In 500 kbit/s, with WIFI_RATE_BASIC for the basic ones.
        uint8_t        rate_count;
    } wifi_beacon;

    /** Reads a beacon or probe response: false for any other frame, or one too short for its fixed fields. */
    bool wifi_parse_beacon(const uint8_t *frame, size_t length, wifi_beacon *beacon);

    /**
     * Builds a probe request from @p mac, to everyone, with sequence number @p sequence: for the network named @p ssid,
     * or for any with a NULL @p ssid; with the Supported Rates and Extended Supported Rates of @p rates, in 500 kbit/s,
     * and the DS Parameter Set of @p channel when it is not 0. Its length, without the FCS, or 0 when @p size is too
     * small.
     */
    size_t wifi_probe_request(uint8_t *frame, size_t size, const uint8_t mac[6], uint16_t sequence, const uint8_t *ssid,
                              uint8_t ssid_length, const uint8_t *rates, unsigned rate_count, uint8_t channel);

    /** The rates of 802.11b and g, in 500 kbit/s: what a device that gives none has. */
    extern const uint8_t wifi_rates_bg[12];

    /** A network heard. */
    typedef struct
    {
        uint8_t  bssid[6];
        uint8_t  ssid[WIFI_SSID_MAX];
        uint8_t  ssid_length;  ///< 0 while a hidden network's name was not heard.
        bool     hidden;
        uint8_t  channel;
        int8_t   signal;  ///< dBm, as last heard on its own channel; DOS64_WIFI_NO_SIGNAL when none was told.
        uint16_t interval;
        uint16_t capabilities;
        uint16_t security;
        bool     ht;
        uint8_t  rates[WIFI_RATES_MAX];
        uint8_t  rate_count;
        uint32_t heard;  ///< Beacons and probe responses heard.
        uint64_t last;   ///< When it was last heard, in milliseconds.
    } wifi_bss;

    /** The networks a device heard. */
    typedef struct
    {
        wifi_bss entries[WIFI_BSS_MAX];
        unsigned count;
    } wifi_bss_table;

#define WIFI_BSS_KNOWN (-1)  ///< wifi_bss_add(): a network heard before.

    /**
     * Takes a beacon or probe response heard at @p now on channel @p heard_on, with its @p signal: the network's
     * index when it is new, else WIFI_BSS_KNOWN. A new network takes the place of the one heard longest ago when the
     * table is full. A frame heard on another channel than its own, as next to it, leaves the signal as it was.
     */
    int wifi_bss_add(wifi_bss_table *table, const wifi_beacon *beacon, uint8_t heard_on, int8_t signal, uint64_t now);

    /** Forgets the networks not heard in the last @p age milliseconds before @p now: how many. */
    unsigned wifi_bss_expire(wifi_bss_table *table, uint64_t now, uint64_t age);

    /** Whether a channel has a network of the table on it. */
    bool wifi_bss_on_channel(const wifi_bss_table *table, uint8_t channel);

    /** The order to list networks in: the strongest first, those without a signal last; < 0 when @p a comes first. */
    int wifi_bss_compare(const wifi_bss *a, const wifi_bss *b);

    /** The fastest rate a network gives, in 500 kbit/s, 0 for none. */
    uint8_t wifi_bss_max_rate(const wifi_bss *bss);

    /** What the scan asks of the device next. */
    typedef enum
    {
        WIFI_SCAN_WAIT,   ///< Nothing yet: the dwell goes on.
        WIFI_SCAN_TUNE,   ///< Tune to channels[index], then call wifi_scan_tuned(); send a probe request if probe.
        WIFI_SCAN_PROBE,  ///< Send a probe request on the channel tuned: a beacon was heard on a passive one.
        WIFI_SCAN_DONE,   ///< The scan is over: tune back.
    } wifi_scan_action;

    /** A scan: one channel after the other, each for a dwell. */
    typedef struct
    {
        bool     running;
        int      index;  ///< The channel listened to, of the device's; -1 before the first.
        unsigned count;  ///< The device's channels.
        bool     probe;  ///< A probe request goes out on the channel tuned.
        bool     probed;
        bool     beacon_heard;     ///< A beacon was heard on the channel tuned.
        bool     tuned;            ///< The dwell started.
        uint64_t until;            ///< When the dwell ends.
        uint32_t frames, beacons;  ///< Heard during the dwell: kept until the next one starts.
        uint32_t responses;        ///< Of the beacons, the probe responses: what answered the probe request.
    } wifi_scan;

    /** Starts a scan of @p count channels. */
    void wifi_scan_start(wifi_scan *scan, unsigned count);

    /**
     * The next step at @p now, for the device's @p channels: whether a channel is scanned actively, sending a probe
     * request, is told by @p active_channel, true for a passive channel the table has a network on.
     */
    wifi_scan_action wifi_scan_step(wifi_scan *scan, const wifi_channel *channels, const bool *active_channel,
                                    uint64_t now);

    /** The device is tuned to the channel of the last WIFI_SCAN_TUNE at @p now: the dwell starts, its counts at 0. */
    void wifi_scan_tuned(wifi_scan *scan, uint64_t now);

    /** A frame heard during the scan, a beacon or probe response when @p beacon, on channel @p number. */
    void wifi_scan_heard(wifi_scan *scan, const wifi_channel *channels, bool beacon, uint8_t number);

    /** A 2.4 GHz channel's centre frequency in MHz, 0 for none. */
    unsigned wifi_channel_mhz(unsigned channel);

    /** The name of a network's security: "open", "WEP", "WPA", "WPA2", "WPA3", "WPA2/WPA3", "WPA2-Enterprise"... */
    const char *wifi_security_name(uint16_t security);

    /** An SSID to print: its characters, '?' for those that are not printable ASCII; "(hidden)" for none. */
    void wifi_printable_ssid(const uint8_t *ssid, uint8_t length, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_WIFI_H
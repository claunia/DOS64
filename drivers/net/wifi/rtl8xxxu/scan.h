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
 * @file scan.h
 * @brief RTL8XXXU.SYS's scan: the networks heard in beacons and probe responses, channel by channel.
 *
 * DOS64's own code, of no chip: it is to move into the kernel's 802.11 layer, which every Wi-Fi driver will share,
 * once there is one. The driver tunes each channel in turn, hands every frame it receives to wifi_scan_add(), and
 * stays on the channel where it heard the most beacons. Nothing here touches the device, so the host's unit tests
 * compile it.
 */

#ifndef RTL8XXXU_SCAN_H
#define RTL8XXXU_SCAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define WIFI_SCAN_NETWORKS 64  ///< The networks a scan keeps.
#define WIFI_CHANNELS      14  ///< 2.4 GHz channels, from 1.

/// What wifi_scan_add() did with a frame.
#define WIFI_SCAN_KNOWN      (-1)  ///< A beacon or probe response of a network heard before.
#define WIFI_SCAN_NOT_BEACON (-2)  ///< Not a beacon nor a probe response, or one too short to read.
#define WIFI_SCAN_FULL       (-3)  ///< A new network, with no room left to keep it.

    /** How a network protects its frames. */
    typedef enum
    {
        WIFI_SECURITY_OPEN,
        WIFI_SECURITY_WEP,
        WIFI_SECURITY_WPA,
        WIFI_SECURITY_WPA2,
        WIFI_SECURITY_WPA3,
    } wifi_security;

    /** What a beacon or probe response tells of its network. */
    typedef struct
    {
        const uint8_t *bssid;
        const uint8_t *ssid;  ///< Not terminated; NULL without an SSID element.
        uint8_t        ssid_length;
        uint8_t        channel;   ///< The DS Parameter Set's, else the HT Operation's; 0 without either.
        uint16_t       interval;  ///< Beacon interval, in TUs of 1024 microseconds.
        uint16_t       capabilities;
        wifi_security  security;
        bool           probe_response;
    } wifi_beacon;

    /** A network heard. */
    typedef struct
    {
        uint8_t       bssid[6];
        char          ssid[33];  ///< Terminated; "" for a hidden network.
        uint8_t       ssid_length;
        uint8_t       channel;  ///< Its own, from its beacons, else the channel it was heard on.
        int8_t        rssi;     ///< The strongest signal heard, in dBm; 0 when none was told.
        bool          rssi_known;
        wifi_security security;
        uint32_t      beacons;  ///< Beacons and probe responses heard.
    } wifi_network;

    /** A scan: the networks heard, and the channel being listened to. */
    typedef struct
    {
        wifi_network networks[WIFI_SCAN_NETWORKS];
        unsigned     count;
        uint32_t     channel_beacons[WIFI_CHANNELS + 1];  ///< Beacons heard of the networks on each channel.
        uint8_t      first, last, channel;                ///< The channels scanned, and the one tuned.
        bool         done;
        uint32_t     dwell_frames, dwell_beacons;  ///< Frames, and beacons, heard on the tuned channel.
    } wifi_scan;

    /** Reads a beacon or probe response: false for any other frame, or one too short. */
    bool wifi_parse_beacon(const uint8_t *frame, size_t length, wifi_beacon *beacon);

    /** Starts a scan of channels @p first to @p last: the first is the one to tune. */
    void wifi_scan_start(wifi_scan *scan, uint8_t first, uint8_t last);

    /**
     * Takes a frame heard on the tuned channel, with its signal when @p rssi_known: the network's index when it is
     * new, else WIFI_SCAN_KNOWN, WIFI_SCAN_NOT_BEACON or WIFI_SCAN_FULL.
     */
    int wifi_scan_add(wifi_scan *scan, const uint8_t *frame, size_t length, bool rssi_known, int8_t rssi);

    /** Ends the dwell on the tuned channel: the next channel to tune, or 0 when the scan is over. */
    uint8_t wifi_scan_next(wifi_scan *scan);

    /** The channel where the most beacons were heard, the lowest of a tie; 0 when none was. */
    uint8_t wifi_scan_best_channel(const wifi_scan *scan);

    /** A 2.4 GHz channel's centre frequency in MHz, 0 for none. */
    unsigned wifi_channel_mhz(unsigned channel);

    /** The name of a security: "open", "WEP", "WPA", "WPA2", "WPA3". */
    const char *wifi_security_name(wifi_security security);

    /** The network's SSID to print: its characters, '?' for those that are not printable ASCII; "(hidden)" for none. */
    void wifi_printable_ssid(const wifi_network *network, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // RTL8XXXU_SCAN_H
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
 * @brief The kernel's 802.11 layer's logic, which touches no device (D289, D290, D291, D295): management frames built
 * and read, the networks heard, the scan's steps through the channels, data frames, and the station that joins a
 * network.
 *
 * The kernel's side, net/wifi/wifi.c, drives the devices with it; the host's unit tests compile it too.
 */

#ifndef DOS64_NET_WIFI_H
#define DOS64_NET_WIFI_H

#include <dos64/syscalls.h>
#include <net/sae.h>
#include <net/wpa.h>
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
#define WIFI_RSN_MAX      64     ///< The bytes of a network's RSN element kept, its ID and length included.
#define WIFI_RSNX_MAX     16     ///< And of its RSN Extension element.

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
        const uint8_t *rsn;  ///< The RSN element, from its ID; NULL without one.
        uint8_t        rsn_length;
        const uint8_t *rsnx;  ///< The RSN Extension element, from its ID; NULL without one.
        uint8_t        rsnx_length;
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
        uint8_t  rsn[WIFI_RSN_MAX];    ///< Its RSN element, from its ID, as it beacons it; 0 bytes without one.
        uint8_t  rsn_length;           ///< 0 too when it is longer than WIFI_RSN_MAX.
        uint8_t  rsnx[WIFI_RSNX_MAX];  ///< Its RSN Extension element, likewise.
        uint8_t  rsnx_length;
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

    /**
     * The network named @p ssid to join, of access point @p bssid, or with a NULL @p bssid the one heard strongest of
     * those with the name: its index in the table, or -1 for none.
     */
    int wifi_bss_find(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *bssid);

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

    /// Joining (frame.c, D291): the frames of a station's authentication, association and leaving, and the RSN element.

#define WIFI_SUBTYPE_ASSOC_REQUEST  0
#define WIFI_SUBTYPE_ASSOC_RESPONSE 1
#define WIFI_SUBTYPE_DISASSOC       10
#define WIFI_SUBTYPE_AUTH           11
#define WIFI_SUBTYPE_DEAUTH         12
#define WIFI_SUBTYPE_ACTION         13

#define WIFI_CAPABILITY_ESS        0x0001
#define WIFI_CAPABILITY_PRIVACY    0x0010
#define WIFI_CAPABILITY_SHORT_SLOT 0x0400

#define WIFI_REASON_LEAVING              3   ///< Deauthenticated because the station leaves.
#define WIFI_REASON_CLASS2_FROM_NONAUTH  6   ///< A class 2 frame from a station not authenticated (Table 9-90).
#define WIFI_REASON_CLASS3_FROM_NONASSOC 7   ///< A class 3 frame from a station not associated.
#define WIFI_REASON_NOT_AUTHENTICATED    9   ///< Asking to associate without having authenticated.
#define WIFI_REASON_RSN_MISMATCH         17  ///< The RSN element of the 4-way handshake differs from the beacon's.

#define WIFI_AUTH_OPEN 0  ///< Authentication algorithms: open system,
#define WIFI_AUTH_SAE  3  ///< and SAE.

#define WIFI_STATUS_ANTI_CLOGGING   76   ///< SAE: commit again, with the token given.
#define WIFI_STATUS_UNSUPPORTED_GRP 77   ///< SAE: the group is not one the access point takes.
#define WIFI_STATUS_TRY_LATER       30   ///< Association refused for now: an SA Query checks the old association.
#define WIFI_STATUS_SAE_H2E         126  ///< SAE: the commit's password element is hash-to-element's.

#define WIFI_ACTION_SA_QUERY   8  ///< The SA Query category, and its actions:
#define WIFI_SA_QUERY_REQUEST  0
#define WIFI_SA_QUERY_RESPONSE 1

#define WIFI_LISTEN_INTERVAL 10  ///< Beacon intervals between the station's wakes: it never sleeps.

    /** A management frame read, of the subtypes a station takes from its access point. */
    typedef struct
    {
        uint8_t        subtype;  ///< WIFI_SUBTYPE_*.
        const uint8_t *da, *sa, *bssid;
        uint16_t       algorithm;  ///< Authentication: its algorithm, 0 for open system,
        uint16_t       sequence;   ///< and its transaction sequence number.
        uint16_t       status;     ///< Authentication and association responses.
        uint16_t       reason;     ///< Deauthentication and disassociation.
        uint16_t       aid;        ///< Association response: the association ID, without its two top bits.
        uint16_t       capabilities;
        const uint8_t *body;  ///< The frame's body after its fixed fields: SAE's fields, an action frame's.
        size_t         body_length;
    } wifi_mgmt;

    /**
     * Reads an authentication, association response, deauthentication, disassociation or action frame, whose body,
     * in the clear, follows its 24-byte header: false for any other frame, or one too short for its fixed fields.
     */
    bool wifi_parse_mgmt(const uint8_t *frame, size_t length, wifi_mgmt *mgmt);

    /**
     * Builds an open system authentication request, transaction 1, from @p mac to @p bssid, with sequence number
     * @p sequence: its length, 30, or 0 when @p size is too small.
     */
    size_t wifi_auth_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                             uint16_t sequence);

    /**
     * Builds an association request from @p mac to @p bssid: @p capabilities, WIFI_LISTEN_INTERVAL, the SSID, the
     * Supported Rates and Extended Supported Rates of @p rates, with their basic bits, and the @p rsn_length bytes of
     * the RSN element @p rsn, from its ID, and of the RSN Extension element @p rsnx, each when not 0. Its length, or 0
     * when @p size is too small.
     */
    size_t wifi_assoc_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                              uint16_t sequence, uint16_t capabilities, const uint8_t *ssid, uint8_t ssid_length,
                              const uint8_t *rates, unsigned rate_count, const uint8_t *rsn, size_t rsn_length,
                              const uint8_t *rsnx, size_t rsnx_length);

    /**
     * Builds an SAE commit, authentication transaction 1, from @p mac to @p bssid (12.4.7.4): status @p status,
     * 0 for hunting and pecking or WIFI_STATUS_SAE_H2E, group 19, the anti-clogging token when @p token_length is not
     * 0, in an Anti-Clogging Token Container element for hash-to-element, the scalar and the element. Its length, or 0
     * when @p size is too small.
     */
    size_t wifi_sae_commit_frame(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                                 uint16_t sequence, uint16_t status, const uint8_t *token, size_t token_length,
                                 const uint8_t scalar[WIFI_SAE_SCALAR], const uint8_t element[WIFI_SAE_ELEMENT]);

    /** Builds an SAE confirm, authentication transaction 2: send-confirm and confirm. Its length, 64, or 0. */
    size_t wifi_sae_confirm_frame(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                                  uint16_t sequence, uint16_t send_confirm, const uint8_t confirm[32]);

    /** Builds an SA Query request or response (9.6.9), in the clear, of transaction @p id: its length, 28, or 0. */
    size_t wifi_sa_query(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                         uint8_t action, const uint8_t id[2]);

    /** Builds a deauthentication frame from @p mac to @p bssid with @p reason: its length, 26, or 0. */
    size_t wifi_deauth(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                       uint16_t reason);

/// The suites of the RSN element (9.4.2.24.2, 9.4.2.24.3), as bits of their types under 00-0F-AC.
#define WIFI_CIPHER_TKIP     (1u << 2)
#define WIFI_CIPHER_CCMP     (1u << 4)
#define WIFI_CIPHER_BIP_CMAC (1u << 6)  ///< BIP-CMAC-128, a group management cipher.
#define WIFI_AKM_8021X       (1u << 1)
#define WIFI_AKM_PSK         (1u << 2)
#define WIFI_AKM_PSK_SHA256  (1u << 6)
#define WIFI_AKM_SAE         (1u << 8)

#define WIFI_RSN_CAPABILITY_MFPR 0x0040  ///< Management frame protection required.
#define WIFI_RSN_CAPABILITY_MFPC 0x0080  ///< Management frame protection capable.

#define WIFI_RSN_PSK_CCMP 22    ///< The length of the RSN element wifi_rsn_psk_ccmp() builds.
#define WIFI_RSN_STA_MAX  32    ///< The longest the station builds: with a PMKID count and a group management cipher.
#define WIFI_RSNX_H2E     0x20  ///< The RSN Extension's first byte: SAE's hash-to-element.

    /** What an RSN element offers. */
    typedef struct
    {
        uint32_t group;     ///< WIFI_CIPHER_*: the group cipher; 0 for one this layer does not name.
        uint32_t pairwise;  ///< WIFI_CIPHER_* bits.
        uint32_t akms;      ///< WIFI_AKM_* bits, and the other types of 00-0F-AC.
        uint16_t capabilities;
        bool     group_mgmt_named;  ///< It names its group management cipher, BIP-CMAC-128 otherwise.
        uint32_t group_mgmt;        ///< That cipher's bit, as WIFI_CIPHER_BIP_CMAC; 0 for another organisation's.
    } wifi_rsn;

    /** Reads an RSN element, from its ID, with the defaults of the fields it leaves out: false when malformed. */
    bool wifi_rsn_parse(const uint8_t *element, size_t length, wifi_rsn *rsn);

    /**
     * Builds the station's RSN element: version 1, CCMP as group and pairwise cipher, PSK, capabilities 0. Its length,
     * WIFI_RSN_PSK_CCMP.
     */
    size_t wifi_rsn_psk_ccmp(uint8_t out[WIFI_RSN_PSK_CCMP]);

    /**
     * Builds the station's RSN element: version 1, CCMP as group and pairwise cipher, the AKM @p akm (WIFI_AKM_PSK,
     * WIFI_AKM_PSK_SHA256 or WIFI_AKM_SAE), @p capabilities, and when @p group_mgmt, a PMKID count of 0 and
     * BIP-CMAC-128 as group management cipher. Its length.
     */
    size_t wifi_rsn_build(uint8_t out[WIFI_RSN_STA_MAX], uint32_t akm, uint16_t capabilities, bool group_mgmt);

    /**
     * The rates of a network the device has too, with their basic bits as the network gives them, in @p out: how
     * many. *@p unsupported tells that the network asks for a basic rate the device does not have, or a membership
     * selector, such as 802.11n's, which this layer does not do.
     */
    unsigned wifi_common_rates(const uint8_t *network, unsigned network_count, const uint8_t *device,
                               unsigned device_count, uint8_t out[WIFI_RATES_MAX], bool *unsupported);

    /**
     * The rate data frames are sent at, of @p rates: the fastest up to 24 Mbit/s, as a rate a weak link still takes,
     * since the layer has no rate adaptation; 2, 1 Mbit/s, for none.
     */
    uint8_t wifi_data_rate(const uint8_t *rates, unsigned count);

    /// Data frames (data.c): 802.11 and Ethernet, with LLC/SNAP (RFC 1042, and 802.1H's bridge tunnel).

#define WIFI_DATA_HEADER  24
#define WIFI_LLC_SNAP     8     ///< LLC/SNAP's header, with the ethertype.
#define WIFI_ETHERNET_MAX 1514  ///< An Ethernet frame without its FCS.

    /** A data frame's MAC header read. */
    typedef struct
    {
        size_t         header;  ///< Its bytes: 24, 26 with QoS Control, 30 with HT Control too.
        bool           to_ds, from_ds, protected_frame, qos, null;
        uint8_t        tid;  ///< The QoS Control's, 16 without one.
        const uint8_t *a1, *a2, *a3;
    } wifi_data;

    /** Reads a data frame's header: false for another frame, a four-address one, or an aggregated MSDU. */
    bool wifi_parse_data(const uint8_t *frame, size_t length, wifi_data *data);

    /**
     * Turns an MSDU of @p length bytes, from LLC/SNAP on, for @p da from @p sa, into an Ethernet frame at @p out: its
     * length, or 0 for an MSDU without RFC 1042's or 802.1H's SNAP header, or one too long. @p out may be 6 bytes
     * before @p msdu, to turn the frame into Ethernet in place; @p da and @p sa then must be copies.
     */
    size_t wifi_msdu_to_ethernet(const uint8_t *msdu, size_t length, const uint8_t da[6], const uint8_t sa[6],
                                 uint8_t *out, size_t size);

    /**
     * Turns an Ethernet frame into a data frame to the access point @p bssid from @p mac at @p out, To DS, with
     * @p room bytes left for a CCMP header between the MAC header and LLC/SNAP: the MSDU's length after that room, or
     * 0 when the frame is too short or @p size too small. The sequence number is the device's to give.
     */
    size_t wifi_ethernet_to_data(const uint8_t *ethernet, size_t length, const uint8_t bssid[6], const uint8_t mac[6],
                                 size_t room, uint8_t *out, size_t size);

    /// The station (sta.c, D291, D295): joining a network, SAE, WPA2 and WPA3-Personal's handshakes, protected
    /// management frames, and the data path.

#define WIFI_TRIES          3      ///< Authentication and association requests sent before giving up.
#define WIFI_TRY_MS         200    ///< Milliseconds waited for each answer.
#define WIFI_HANDSHAKE_MS   10000  ///< Milliseconds the 4-way handshake may take after the association.
#define WIFI_SILENT_PROBE   10     ///< Beacon intervals without a frame of the access point before a probe request.
#define WIFI_SILENT_LOST    20     ///< And before the connection is lost.
#define WIFI_TIDS           17     ///< Receive packet numbers kept: one for each TID, and one for frames without QoS.
#define WIFI_SAE_TRIES      5      ///< SAE commits and confirms sent before giving up,
#define WIFI_SAE_TRY_MS     500    ///< each waited for this long: the access point reckons as long as the station.
#define WIFI_SAE_TOKEN_MAX  128    ///< The longest anti-clogging token taken.
#define WIFI_SA_QUERY_TRIES 5      ///< SA Query requests sent before the access point is taken as gone,
#define WIFI_SA_QUERY_MS    201    ///< each waited for this long: about a second in all.

    /** A key of the connection. */
    typedef struct
    {
        bool     valid;
        bool     hardware;  ///< Installed in the device, which does its CCMP.
        bool     offered;   ///< Offered to the device's set_key.
        uint8_t  index;     ///< Its key ID.
        uint8_t  tk[WIFI_TK_LENGTH];
        uint64_t rx_pn[WIFI_TIDS];  ///< The last packet number received, for the replay check.
        uint64_t rx_pn_mgmt;        ///< And of protected management frames, which have their own (12.5.3.4.4).
    } wifi_sta_key;

    /** An IGTK, BIP-CMAC-128's key, of key ID 4 or 5. */
    typedef struct
    {
        bool     valid;
        uint16_t index;
        uint8_t  key[WIFI_IGTK_LENGTH];
        uint64_t ipn;  ///< The last IPN received: replays have one not past it.
    } wifi_sta_igtk;

/// SAE's steps, in wifi_sta's sae_step, while the state is DOS64_WIFI_STATE_AUTHENTICATING.
#define WIFI_SAE_NONE      0  ///< Open system authentication.
#define WIFI_SAE_COMMITTED 1  ///< The commit was sent: the access point's is waited for.
#define WIFI_SAE_CONFIRMED 2  ///< The confirm was sent: the access point's is waited for.

    /** What the station asks of the kernel's side. */
    typedef struct
    {
        void *context;

        /** Sends an 802.11 frame it built, at @p rate (0 for a basic rate): the kernel queues it. */
        void (*send)(void *context, const uint8_t *frame, size_t length, unsigned rate);

        /** Hands an Ethernet frame received to the network. */
        void (*deliver)(void *context, const uint8_t *frame, size_t length);

        /** A line for the log. */
        void (*log)(void *context, const char *line);

        /** Fills @p buffer with random bytes. */
        void (*random)(void *context, uint8_t *buffer, size_t length);
    } wifi_sta_ops;

    /** A station: a device's connection to a network. */
    typedef struct
    {
        wifi_sta_ops ops;
        uint8_t      mac[6];
        uint8_t      device_rates[WIFI_RATES_MAX];
        uint8_t      device_rate_count;

        // The network.
        uint8_t  bssid[6];
        uint8_t  ssid[WIFI_SSID_MAX];
        uint8_t  ssid_length;
        uint8_t  channel;
        uint16_t interval;  ///< Its beacon interval, in TUs.
        uint16_t capabilities;
        uint16_t security;  ///< DOS64_WIFI_SECURITY_* of the connection.
        uint8_t  rates[WIFI_RATES_MAX];
        uint8_t  rate_count;
        uint8_t  data_rate;
        uint8_t  ap_rsn[WIFI_RSN_MAX];  ///< The access point's RSN element, as its beacons give it.
        uint8_t  ap_rsn_length;
        uint8_t  ap_rsnx[WIFI_RSNX_MAX];  ///< And its RSN Extension element.
        uint8_t  ap_rsnx_length;
        uint8_t  rsn[WIFI_RSN_STA_MAX];  ///< The station's.
        uint8_t  rsn_length;
        uint8_t  rsnx[3];  ///< The station's RSN Extension element, with hash-to-element: 0 bytes without.
        uint8_t  rsnx_length;
        uint32_t akm;  ///< WIFI_AKM_PSK, WIFI_AKM_PSK_SHA256 or WIFI_AKM_SAE; 0 for an open network.
        bool     pmf;  ///< Management frames are protected: both sides are capable of it.
        uint8_t  pmk[WIFI_PMK_LENGTH];
        int8_t   signal;

        // SAE.
        uint8_t  sae_step;  ///< WIFI_SAE_*.
        bool     sae_h2e;   ///< Its password element is hash-to-element's, else hunting and pecking's.
        wifi_sae sae;
        uint8_t  sae_token[WIFI_SAE_TOKEN_MAX];  ///< The access point's anti-clogging token, sent with the commit.
        uint16_t sae_token_length;
        uint16_t send_confirm;
        uint8_t  pmkid[WIFI_SAE_PMKID];
        bool     pmkid_valid;

        // The state.
        uint8_t  state;    ///< DOS64_WIFI_STATE_*.
        uint8_t  failure;  ///< DOS64_WIFI_FAIL_*.
        uint16_t status, reason, aid;
        unsigned tries;
        uint64_t deadline;  ///< When the step waited for times out.
        uint64_t last_heard, connected_at;
        bool     probed;     ///< A probe request went to the silent access point.
        bool     restarted;  ///< The authentication was started again once, the access point having forgotten it.
        uint16_t sequence;

        // The 4-way handshake.
        uint8_t  anonce[WIFI_NONCE], snonce[WIFI_NONCE];
        wifi_ptk tptk;  ///< The PTK of the handshake going on.
        bool     tptk_valid;
        wifi_ptk ptk;  ///< The PTK in use.
        bool     ptk_valid;
        bool     message2_sent;
        uint64_t replay;  ///< The last replay counter of a frame whose MIC was right.
        bool     replay_valid;
        uint8_t  eapol_version;
        unsigned message1s;

        // The keys, and the next packet number sent.
        wifi_sta_key  pairwise;
        wifi_sta_key  group[4];
        wifi_sta_igtk igtk[2];  ///< Key IDs 4 and 5.
        uint64_t      tx_pn;

        // The SA Query the station sent, as an unprotected deauthentication or disassociation came.
        bool     sa_query;
        uint8_t  sa_query_id[2];
        unsigned sa_query_tries;
        uint64_t sa_query_next;
        uint8_t  sa_query_failure;  ///< What ends the connection when the access point does not answer.
        uint16_t sa_query_reason;

        // Counters.
        uint64_t rx_data, tx_data, rx_dropped, decrypt_errors, replays, eapol_rx, eapol_tx, rx_unprotected;
        uint64_t mgmt_protected_rx, mgmt_protected_tx, mgmt_unprotected;  ///< Protected management frames.
    } wifi_sta;

    /** Sets a station up for a device of address @p mac and @p rates (NULL for 802.11b and g's twelve). */
    void wifi_sta_init(wifi_sta *sta, const wifi_sta_ops *ops, const uint8_t mac[6], const uint8_t *rates,
                       unsigned rate_count);

    /**
     * Starts joining @p bss, on whose channel the device listens, with the PMK of its passphrase for PSK, NULL when it
     * is not one PSK takes, and the passphrase itself for SAE, NULL for an open network: chooses the AKM, SAE when the
     * network offers it, and sends the authentication request, or SAE's commit, whose password element is reckoned
     * here. DOS64_WIFI_FAIL_NONE, or why it cannot join, with the station in DOS64_WIFI_STATE_FAILED. The passphrase
     * is not kept.
     */
    int wifi_sta_join(wifi_sta *sta, const wifi_bss *bss, const uint8_t *pmk, const char *password,
                      size_t password_length, uint64_t now);

    /** Leaves the network, sending a deauthentication when authenticated: DOS64_WIFI_STATE_DISCONNECTED. */
    void wifi_sta_leave(wifi_sta *sta);

    /** Ends the station's attempt or connection with @p failure: DOS64_WIFI_STATE_FAILED. */
    void wifi_sta_fail(wifi_sta *sta, uint8_t failure);

    /** The timeouts due at @p now: retries, the handshake's, a silent access point. */
    void wifi_sta_tick(wifi_sta *sta, uint64_t now);

    /** A frame the device received, of @p length bytes, which may be decrypted in place. */
    void wifi_sta_receive(wifi_sta *sta, uint8_t *frame, size_t length, int8_t signal, uint64_t now);

    /**
     * Builds the data frame to send an Ethernet frame to the network, encrypted when keys are installed: its length
     * at @p out, of at least WIFI_FRAME_MAX bytes, or 0 when it is not to be sent.
     */
    size_t wifi_sta_encapsulate(wifi_sta *sta, const uint8_t *ethernet, size_t length, uint8_t *out, size_t size);

    /** Whether the station's port is open: connected, with its keys for a network with security. */
    bool wifi_sta_connected(const wifi_sta *sta);

    /** The name of a DOS64_WIFI_STATE_* and a DOS64_WIFI_FAIL_*, for the log. */
    const char *wifi_state_name(unsigned state);
    const char *wifi_failure_name(unsigned failure);

    /// Keys in a device that does CCMP itself (keys.c, D298): it encrypts and decrypts the data frames of the keys it
    /// takes; management frames, and the keys it refuses, stay the station's.

    struct dos64_wifi_device;

    /**
     * Offers @p device's set_key the station's keys not offered yet, the pairwise key first: one it takes is the
     * device's from then on, one it refuses the station's. Nothing without set_key. false when the device went away
     * while it waited, which *@p generation changing tells.
     */
    bool wifi_keys_install(wifi_sta *sta, struct dos64_wifi_device *device, const volatile unsigned *generation);

    /**
     * Takes every key out of @p device with its delete_key, the pairwise key's and the four group keys' IDs, as the
     * connection ends. false when the device went away while it waited.
     */
    bool wifi_keys_delete(wifi_sta *sta, struct dos64_wifi_device *device, const volatile unsigned *generation);

    /**
     * Whether a data frame must wait to be built: @p device encrypts, and the station's pairwise key, new, is not
     * offered to it yet. Built now, it would be encrypted twice, by the station and with the device's old key.
     */
    bool wifi_keys_waiting(const wifi_sta *sta, const struct dos64_wifi_device *device);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_WIFI_H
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
#define WIFI_BSS_AGE      60000  ///< Milliseconds a network is kept after it was last heard.
#define WIFI_CHANNELS_MAX 128    ///< The channels a scan goes through: 2.4, 5 and 6 GHz's.
#define WIFI_DWELL_ACTIVE 120    ///< Milliseconds on a channel where a probe request is sent.
#define WIFI_DWELL_PASS   150    ///< Milliseconds on a passive one: more than a beacon interval, 102.4 ms.
#define WIFI_FRAME_MAX \
    3891                      ///< The longest 802.11 frame, without its FCS: a VHT station's MPDU of 3895 bytes, more
                              ///< than an HT station's A-MSDU of 3839 with QoS and HT Control, CCMP's header and MIC.
#define WIFI_RATE_BASIC 0x80  ///< In a Supported Rates element, a rate every station of the network must have.
#define WIFI_RSN_MAX    64    ///< The bytes of a network's RSN element kept, its ID and length included.
#define WIFI_RSNX_MAX   16    ///< And of its RSN Extension element.
#define WIFI_HT_CAP     26    ///< The body of an HT Capabilities element (9.4.2.55).
#define WIFI_HT_OP      22    ///< The body of an HT Operation element (9.4.2.56).
#define WIFI_VHT_CAP    12    ///< The body of a VHT Capabilities element (9.4.2.157).
#define WIFI_VHT_OP     5     ///< The body of a VHT Operation element (9.4.2.158).
#define WIFI_ACS        4     ///< WMM's access categories: best effort, background, video, voice, by their ACI.
#define WIFI_HE_OP_MAX  16    ///< The bytes of an HE Operation element's body kept, after its Element ID Extension.

    /** A channel, as the layer goes through them: dos64_wifi_channel's fields. */
    typedef struct
    {
        uint16_t mhz;
        uint8_t  number;
        uint8_t  flags;  ///< DOS64_WIFI_CHANNEL_PASSIVE's value, 0x01.
    } wifi_channel;

#define WIFI_CHANNEL_PASSIVE   0x01
#define WIFI_CHANNEL_NO_40MHZ  0x02  ///< DOS64_WIFI_CHANNEL_NO_40MHZ's value: no channel of 40 MHz holds it,
#define WIFI_CHANNEL_NO_80MHZ  0x04  ///< nor of 80,
#define WIFI_CHANNEL_NO_160MHZ 0x08  ///< nor of 160.

    /** The widest channel, in MHz, a channel's flags allow holding it: 20, 40, 80 or 160. */
    unsigned wifi_channel_max_width(uint8_t flags);

    /// Bands (band.c, D305): a channel's band is its frequency's, its number being its number in that band.

#define WIFI_BAND_2GHZ 0     ///< 2.4 GHz: channel n at 2407 + 5n MHz, 14 at 2484.
#define WIFI_BAND_5GHZ 1     ///< 5 GHz: channel n at 5000 + 5n MHz.
#define WIFI_BAND_6GHZ 2     ///< 6 GHz: channel n at 5950 + 5n MHz, 2 at 5935.
#define WIFI_BAND_NONE 0xFF  ///< No band: an operating class or frequency the layer does not know.

    /** The band of a frequency in MHz. */
    unsigned wifi_band(unsigned mhz);

    /** The name of a frequency's band: "2.4 GHz", "5 GHz" or "6 GHz". */
    const char *wifi_band_name(unsigned mhz);

    /** The centre frequency of channel @p number of @p band, WIFI_BAND_*: 0 for none. */
    unsigned wifi_mhz(unsigned band, unsigned number);

    /** The number of the channel of frequency @p mhz in its band: 0 for none. */
    unsigned wifi_channel_of(unsigned mhz);

    /** Whether @p mhz is one of 6 GHz's 15 preferred scanning channels, 5, 21, 37 and so on to 229. */
    bool wifi_psc(unsigned mhz);

    /** The band of a global operating class (IEEE 802.11-2020 Table E-4): WIFI_BAND_NONE for one not known. */
    unsigned wifi_class_band(unsigned op_class);

    /**
     * The number of the centre channel of the @p width MHz channel, 20 to 160, that 6 GHz channel @p number is in, as
     * 6 GHz's channels of each width are laid out from channel 1: @p number itself at 20 MHz.
     */
    unsigned wifi_6ghz_center(unsigned number, unsigned width);

    /// The regulatory country (band.c, D305): CONFIG.SYS's COUNTRY, as ISO 3166's two letters, and the channels the
    /// layer lets a device use for it when the device does not keep its rules itself.

    /** The ISO 3166 alpha-2 code of DOS country code @p code, as COUNTRY= takes it: "00", the world's, when unknown. */
    void wifi_country(uint16_t code, char alpha2[2]);

    /** The name of the rules a country follows, for the log: "ETSI's (Europe)", "FCC's (United States)", "the world's".
     */
    const char *wifi_regulatory_name(const char country[2]);

    /**
     * The channels of @p count @p in a country's rules allow, in @p out: those it does not allow are left out, those
     * it allows to listen on only are passive; a channel the device marks passive stays so. How many.
     */
    unsigned wifi_regulatory_apply(const char country[2], const wifi_channel *in, unsigned count, wifi_channel *out);

    /// 802.11ax (he.c, D306): the HE Capabilities, HE Operation and HE 6 GHz Band Capabilities elements, HE's rates,
    /// and the Reduced Neighbor Report and FILS Discovery frames that tell of 6 GHz's access points.

#define WIFI_HE_PHY0_40MHZ_24GHZ 0x02  ///< HE PHY Capabilities' Channel Width Set: 40 MHz at 2.4 GHz,
#define WIFI_HE_PHY0_80MHZ       0x04  ///< 40 and 80 MHz at 5 and 6 GHz,
#define WIFI_HE_PHY0_160MHZ      0x08  ///< 160 MHz at 5 and 6 GHz,
#define WIFI_HE_PHY0_80P80MHZ    0x10  ///< and 80+80 MHz.
#define WIFI_HE_PHY1_LDPC        0x20  ///< Its LDPC Coding In Payload.
#define WIFI_HE_PHY2_STBC_TX     0x04  ///< STBC Tx up to 80 MHz,
#define WIFI_HE_PHY2_STBC_RX     0x08  ///< and Rx.
#define WIFI_HE_PHY6_PPE         0x80  ///< PPE Thresholds Present.

    /** HE capabilities: the HE Capabilities element's fields and the HE 6 GHz Band Capabilities. */
    typedef struct
    {
        uint8_t  mac[6];     ///< HE MAC Capabilities Information.
        uint8_t  phy[11];    ///< HE PHY Capabilities Information.
        uint16_t mcs[6];     ///< RX and TX HE-MCS maps up to 80 MHz, at 160 MHz, at 80+80 MHz: 2 bits a stream count.
        uint16_t band_6ghz;  ///< HE 6 GHz Band Capabilities Information; 0 without one.
    } wifi_he;

    /** Reads an HE Capabilities element's body, after its Element ID Extension: false when too short. */
    bool wifi_he_parse(const uint8_t *body, size_t length, wifi_he *he);

    /** Builds the HE Capabilities element of @p he, from its ID, without PPE thresholds: its length, or 0. */
    size_t wifi_he_element(uint8_t *out, size_t size, const wifi_he *he);

    /** Builds the HE 6 GHz Band Capabilities element of @p info: its length, 5, or 0. */
    size_t wifi_he_6ghz_element(uint8_t *out, size_t size, uint16_t info);

    /** The highest HE-MCS of @p nss streams, 1 to 8, an HE-MCS map gives: 7, 9 or 11, or -1 for none. */
    int wifi_he_max_mcs(uint16_t map, unsigned nss);

    /** What an HE Operation element tells. */
    typedef struct
    {
        uint32_t parameters;    ///< HE Operation Parameters, 24 bits.
        uint8_t  bss_color;     ///< BSS Color Information.
        uint16_t basic_mcs;     ///< Basic HE-MCS And NSS Set.
        bool     six;           ///< It has the 6 GHz Operation Information:
        uint8_t  primary;       ///< its primary channel,
        uint8_t  width;         ///< its channel width in MHz, 20 to 160,
        uint8_t  ccfs0, ccfs1;  ///< its channel centre frequency segments,
        uint8_t  min_rate;      ///< and its minimum rate, in Mbit/s.
    } wifi_he_op;

#define WIFI_HE_OP_VHT_INFO 0x004000  ///< HE Operation Parameters: VHT Operation Information Present,
#define WIFI_HE_OP_COHOSTED 0x008000  ///< Co-Hosted BSS,
#define WIFI_HE_OP_6GHZ     0x020000  ///< 6 GHz Operation Information Present.

    /** Reads an HE Operation element's body, after its Element ID Extension: false when too short for its fields. */
    bool wifi_he_op_parse(const uint8_t *body, size_t length, wifi_he_op *op);

    /**
     * The rate in kbit/s of HE-MCS @p mcs, 0 to 11, of @p nss streams, on a @p width MHz channel, 20 to 160, with guard
     * interval @p gi, 0 for 0.8 microseconds, 1 for 1.6, 2 for 3.2: an HE SU PPDU's (IEEE 802.11ax-2021 27.5). 0 for
     * none.
     */
    uint32_t wifi_he_kbps(unsigned mcs, unsigned nss, unsigned width, unsigned gi);

    /** An access point another one names in its Reduced Neighbor Report element (IEEE 802.11ax-2021 9.4.2.170). */
    typedef struct
    {
        uint8_t  op_class;  ///< Its global operating class,
        uint8_t  channel;   ///< and its primary channel in it.
        uint16_t mhz;       ///< That channel's frequency; 0 for an operating class the layer does not know.
        bool     bssid_valid, short_ssid_valid, params_valid;
        uint8_t  bssid[6];
        uint32_t short_ssid;  ///< Its SSID's CRC-32.
        uint8_t  params;      ///< BSS Parameters: WIFI_RNR_*.
    } wifi_neighbor;

#define WIFI_RNR_SAME_SSID      0x02  ///< BSS Parameters: its SSID is the reporting access point's,
#define WIFI_RNR_MULTIPLE_BSSID 0x04  ///< it is one of a multiple BSSID set,
#define WIFI_RNR_UNSOLICITED    0x20  ///< it sends unsolicited probe responses,
#define WIFI_RNR_COLOCATED      0x40  ///< it is co-located with the reporting access point.

    /** Reads a Reduced Neighbor Report element's body: up to @p max access points in @p out, how many. */
    unsigned wifi_rnr_parse(const uint8_t *body, size_t length, wifi_neighbor *out, unsigned max);

    /** The Short SSID of an SSID: its CRC-32, as the frame check sequence's (9.2.4.8). */
    uint32_t wifi_short_ssid(const uint8_t *ssid, size_t length);

    /** What a FILS Discovery frame (IEEE 802.11-2020 9.6.7.36) tells of its access point. */
    typedef struct
    {
        const uint8_t *bssid;
        const uint8_t *ssid;  ///< Its SSID, not terminated; NULL when it gives its Short SSID instead.
        uint8_t        ssid_length;
        uint32_t       short_ssid;
        uint16_t       interval;  ///< Its beacon interval, in TUs.
    } wifi_fils;

    /** Reads a FILS Discovery frame, a public action frame: false for any other. */
    bool wifi_parse_fils_discovery(const uint8_t *frame, size_t length, wifi_fils *fils);

    /** An access category's EDCA parameters, as WMM's Parameter element gives them. */
    typedef struct
    {
        uint8_t  aifsn;    ///< Slots waited after SIFS.
        uint8_t  ecw_min;  ///< CWmin is 2^ecw_min - 1 slots,
        uint8_t  ecw_max;  ///< and CWmax 2^ecw_max - 1.
        bool     acm;      ///< Admission control is mandatory.
        uint16_t txop;     ///< The TXOP limit, in units of 32 microseconds; 0 for a frame at a time.
    } wifi_edca;

    /** The EDCA parameters of a QoS station without the network's (IEEE 802.11-2020, Table 9-155), by ACI. */
    extern const wifi_edca wifi_edca_default[WIFI_ACS];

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
        const uint8_t *ht_cap;          ///< The HT Capabilities element's body, WIFI_HT_CAP bytes; NULL without one.
        const uint8_t *ht_op;           ///< The HT Operation element's body, WIFI_HT_OP bytes; NULL without one.
        const uint8_t *vht_cap;         ///< The VHT Capabilities element's body, WIFI_VHT_CAP bytes; NULL without one.
        const uint8_t *vht_op;          ///< The VHT Operation element's body, WIFI_VHT_OP bytes; NULL without one.
        bool           wmm;             ///< It has WMM's Information or Parameter element: QoS.
        wifi_edca      edca[WIFI_ACS];  ///< WMM's Parameter element's, by ACI; the defaults without one.
        uint8_t        dtim_period;     ///< The TIM element's, 0 without one.
        bool           erp_valid;       ///< It has an ERP element (9.4.2.11), an 802.11g network's:
        uint8_t        erp;             ///< its byte, with Use_Protection and Barker_Preamble_Mode.
        uint8_t        rates[WIFI_RATES_MAX];  ///< In 500 kbit/s, with WIFI_RATE_BASIC for the basic ones.
        uint8_t        rate_count;
        const uint8_t *rsn;  ///< The RSN element, from its ID; NULL without one.
        uint8_t        rsn_length;
        const uint8_t *rsnx;  ///< The RSN Extension element, from its ID; NULL without one.
        uint8_t        rsnx_length;
        const uint8_t *he_cap;  ///< The HE Capabilities element's body after its Element ID Extension; NULL without.
        uint8_t        he_cap_length;
        const uint8_t *he_op;  ///< The HE Operation element's, likewise.
        uint8_t        he_op_length;
        const uint8_t *rnr;  ///< The Reduced Neighbor Report element's body; NULL without one.
        uint8_t        rnr_length;
        uint16_t       he_6ghz;  ///< The HE 6 GHz Band Capabilities Information; 0 without the element.
    } wifi_beacon;

    /** Reads a beacon or probe response: false for any other frame, or one too short for its fixed fields. */
    bool wifi_parse_beacon(const uint8_t *frame, size_t length, wifi_beacon *beacon);

    /**
     * The frequency of a beacon's network heard on @p heard_mhz: its DS Parameter Set's or HT Operation's channel, in
     * the band it was heard in, or at 6 GHz its HE Operation's primary channel; else @p heard_mhz.
     */
    unsigned wifi_beacon_mhz(const wifi_beacon *beacon, unsigned heard_mhz);

    /**
     * Builds a probe request from @p mac, to everyone, with sequence number @p sequence: for the network named @p ssid,
     * or for any with a NULL @p ssid; with the Supported Rates and Extended Supported Rates of @p rates, in 500 kbit/s,
     * the DS Parameter Set of @p channel when it is not 0, and the @p extra_length bytes of elements @p extra. Its
     * length, without the FCS, or 0 when @p size is too small.
     */
    size_t wifi_probe_request(uint8_t *frame, size_t size, const uint8_t mac[6], uint16_t sequence, const uint8_t *ssid,
                              uint8_t ssid_length, const uint8_t *rates, unsigned rate_count, uint8_t channel,
                              const uint8_t *extra, size_t extra_length);

    /**
     * The list of rates of the band of @p mhz, in @p out, which the layer makes of the device's one list, @p rates
     * (D314): what a probe request or an association there names, and what the station takes its rates of. At 2.4 GHz
     * the device's; at 5 and 6 GHz those without CCK's four, 1, 2, 5.5 and 11 Mbit/s, or OFDM's eight, from 6 Mbit/s,
     * when that leaves none. How many.
     */
    unsigned wifi_band_rates(unsigned mhz, const uint8_t *rates, unsigned count, uint8_t out[WIFI_RATES_MAX]);

    /** The rates of 802.11b and g, in 500 kbit/s: what a device that gives none has. */
    extern const uint8_t wifi_rates_bg[12];

    /** A network heard. */
    typedef struct
    {
        uint8_t   bssid[6];
        uint8_t   ssid[WIFI_SSID_MAX];
        uint8_t   ssid_length;  ///< 0 while a hidden network's name was not heard.
        bool      hidden;
        uint8_t   channel;  ///< Its number in the band of mhz.
        uint16_t  mhz;      ///< Its primary channel's frequency.
        int8_t    signal;   ///< dBm, as last heard on its own channel; DOS64_WIFI_NO_SIGNAL when none was told.
        uint16_t  interval;
        uint16_t  capabilities;
        uint16_t  security;
        bool      ht;
        uint8_t   rates[WIFI_RATES_MAX];
        uint8_t   rate_count;
        uint8_t   ht_cap[WIFI_HT_CAP];  ///< Its HT Capabilities element's body, with ht.
        uint8_t   ht_op[WIFI_HT_OP];    ///< Its HT Operation element's body, with ht_op_valid.
        bool      ht_op_valid;
        bool      wmm;             ///< It does QoS, WMM's.
        wifi_edca edca[WIFI_ACS];  ///< Its EDCA parameters, by ACI.
        bool      vht;             ///< It has a VHT Capabilities element: 802.11ac.
        bool      vht_op_valid;
        uint8_t   vht_cap[WIFI_VHT_CAP];  ///< Its VHT Capabilities element's body, with vht.
        uint8_t   vht_op[WIFI_VHT_OP];    ///< Its VHT Operation element's body, with vht_op_valid.
        uint8_t   dtim_period;            ///< 0 while no beacon told it.
        bool      erp_valid;              ///< Its last beacon or probe response had an ERP element:
        uint8_t   erp;                    ///< its byte.
        uint8_t   rsn[WIFI_RSN_MAX];      ///< Its RSN element, from its ID, as it beacons it; 0 bytes without one.
        uint8_t   rsn_length;             ///< 0 too when it is longer than WIFI_RSN_MAX.
        uint8_t   rsnx[WIFI_RSNX_MAX];    ///< Its RSN Extension element, likewise.
        uint8_t   rsnx_length;
        bool      he;                     ///< It has HE Capabilities: 802.11ax.
        wifi_he   he_cap;                 ///< Those capabilities, and its HE 6 GHz Band Capabilities.
        uint8_t   he_op[WIFI_HE_OP_MAX];  ///< Its HE Operation element's body after the Element ID Extension,
        uint8_t   he_op_length;           ///< and its length, 0 without one.
        bool      reported;               ///< Only another access point's neighbour report named it: not heard.
        uint16_t  max_width;              ///< The widest channel the device may use on its, in MHz; 0 for any.
        uint32_t  short_ssid;             ///< The Short SSID the report gave, with reported.
        uint32_t  heard;                  ///< Beacons and probe responses heard.
        uint64_t  last;                   ///< When it was last heard, in milliseconds.
    } wifi_bss;

/// The networks a device keeps (D314): 256, where 64 were filled by a scan of both bands in a city.
#define WIFI_BSS_MAX DOS64_WIFI_NETWORKS_MAX

    /** The networks a device heard: up to capacity of them, in entries its owner gives (D314). */
    typedef struct
    {
        wifi_bss *entries;
        unsigned  capacity;
        unsigned  count;
        unsigned  full;  ///< Times a network was not kept, or left for a stronger one, the table being full.
    } wifi_bss_table;

    /** Sets up a table of no network, which keeps up to @p capacity of them in @p entries. */
    void wifi_bss_table_init(wifi_bss_table *table, wifi_bss *entries, unsigned capacity);

#define WIFI_BSS_KNOWN (-1)  ///< wifi_bss_add(): a network heard before.
#define WIFI_BSS_FULL  (-3)  ///< wifi_bss_add(), wifi_bss_add_reported(): the table is full of stronger networks.

    /**
     * Takes a beacon or probe response heard at @p now on frequency @p heard_mhz, with its @p signal: the network's
     * index when it is new, else WIFI_BSS_KNOWN. When the table is full, a new network takes the place of one not
     * heard for WIFI_BSS_AGE, else of the weakest, the one heard longest ago of those as weak, when it is stronger, or
     * when neither has a signal told; else it is not kept, WIFI_BSS_FULL. A frame heard on another channel than its
     * own, as next to it, leaves the signal as it was. A network only reported before is heard from then on.
     */
    int wifi_bss_add(wifi_bss_table *table, const wifi_beacon *beacon, unsigned heard_mhz, int8_t signal, uint64_t now);

    /**
     * Takes a 6 GHz access point that @p reporter, an access point heard, names in its Reduced Neighbor Report, as a
     * network reported, not heard: its SSID is the reporter's when its parameters say so or its Short SSID is the
     * reporter's. Its index when it is new, WIFI_BSS_KNOWN when the table has it, -2 when it is not one taken: not at
     * 6 GHz, or without a BSSID; WIFI_BSS_FULL when the table is full of networks heard with a signal.
     */
    int wifi_bss_add_reported(wifi_bss_table *table, const wifi_neighbor *ap, const wifi_bss *reporter, uint64_t now);

    /** Whether a 6 GHz network's security is one 6 GHz allows and the station does: WPA3-Personal with SAE's
     *  hash-to-element and protected management frames required. @p why, when not NULL, tells why not. */
    bool wifi_6ghz_security(const wifi_bss *bss, const char **why);

    /** Forgets the networks not heard in the last @p age milliseconds before @p now: how many. */
    unsigned wifi_bss_expire(wifi_bss_table *table, uint64_t now, uint64_t age);

    /** Whether the channel of frequency @p mhz has a network of the table on it, heard or reported. */
    bool wifi_bss_on_channel(const wifi_bss_table *table, unsigned mhz);

    /** The order to list networks in: the strongest first, those without a signal last; < 0 when @p a comes first. */
    int wifi_bss_compare(const wifi_bss *a, const wifi_bss *b);

    /** The fastest rate a network gives, in 500 kbit/s, 0 for none. */
    uint8_t wifi_bss_max_rate(const wifi_bss *bss);

    /**
     * The network named @p ssid to join, of access point @p bssid, or with a NULL @p bssid the one heard strongest of
     * those with the name: its index in the table, or -1 for none.
     */
    int wifi_bss_find(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *bssid);

#define WIFI_6GHZ_PREFERRED (-82)  ///< The weakest signal, in dBm, at which a 6 GHz access point is joined first.

    /**
     * The network named @p ssid to join, as wifi_bss_find(), but a 6 GHz access point heard at WIFI_6GHZ_PREFERRED or
     * better, whose security 6 GHz allows, before the others, @p sae telling that a passphrase SAE takes was given; one
     * only reported when no other is.
     */
    int wifi_bss_find_join(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *bssid,
                           bool sae);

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

    /** A frame heard during the scan, a beacon or probe response when @p beacon, of a network on @p mhz. */
    void wifi_scan_heard(wifi_scan *scan, const wifi_channel *channels, bool beacon, unsigned mhz);

    /**
     * Whether channel @p c is scanned without sending, until a beacon is heard there: a passive one, and at 6 GHz
     * every one but the preferred scanning channels.
     */
    bool wifi_scan_passive(const wifi_channel *c);

    /**
     * The channels of a batch of the scan of a device that scans itself (D345): @p channels' of 2.4 and 5 GHz, or of
     * 6 GHz with @p six, in @p out. How many.
     */
    unsigned wifi_scan_batch(const wifi_channel *channels, unsigned count, bool six, wifi_channel *out);

#define WIFI_REPORTED_SHORT_SSID 0x01  ///< wifi_reported's flags: DOS64_WIFI_REPORTED_SHORT_SSID's value.

    /** A 6 GHz access point such a device probes for: dos64_wifi_reported's fields. */
    typedef struct
    {
        uint8_t  bssid[6];
        uint16_t mhz;
        uint32_t short_ssid;  ///< With WIFI_REPORTED_SHORT_SSID: the CRC-32 of its SSID.
        uint8_t  flags;
    } wifi_reported;

    /**
     * The 6 GHz access points of @p table such a device probes for, heard or only reported, in @p out, @p max at most:
     * those of the network @p ssid first, by their SSID or their short SSID, then the others. How many.
     */
    unsigned wifi_scan_reported(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length,
                                wifi_reported *out, unsigned max);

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

#define WIFI_STATUS_CHALLENGE_FAIL  15   ///< SAE: the station's confirm does not check: its password is wrong.
#define WIFI_STATUS_ANTI_CLOGGING   76   ///< SAE: commit again, with the token given.
#define WIFI_STATUS_UNSUPPORTED_GRP 77   ///< SAE: the group is not one the access point takes.
#define WIFI_STATUS_TRY_LATER       30   ///< Association refused for now: an SA Query checks the old association.
#define WIFI_STATUS_SAE_H2E         126  ///< SAE: the commit's password element is hash-to-element's.

#define WIFI_ACTION_SA_QUERY   8  ///< The SA Query category, and its actions:
#define WIFI_SA_QUERY_REQUEST  0
#define WIFI_SA_QUERY_RESPONSE 1

#define WIFI_ACTION_BLOCK_ACK  3  ///< The Block Ack category (9.6.4), and its actions:
#define WIFI_ADDBA_REQUEST     0
#define WIFI_ADDBA_RESPONSE    1
#define WIFI_DELBA             2
#define WIFI_STATUS_DECLINED   37  ///< The request is declined: a Block Ack session the station does not take.
#define WIFI_REASON_BA_END     37  ///< A DELBA's reason: the session is ended by the side that sends it.
#define WIFI_REASON_BA_TIMEOUT 39  ///< And: no frame of the session came for its timeout.

#define WIFI_WMM_INFORMATION 7  ///< The body of WMM's Information element: OUI, type, subtype, version, QoS Info.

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
     * Supported Rates and Extended Supported Rates of @p rates, with their basic bits, the @p rsn_length bytes of the
     * RSN element @p rsn, from its ID, the HT Capabilities element of body @p ht_cap, WIFI_HT_CAP bytes, when not NULL,
     * the VHT Capabilities element of body @p vht_cap, WIFI_VHT_CAP bytes, when not NULL, the RSN Extension element
     * @p rsnx, the @p extra_length bytes of elements @p extra, 802.11ax's, and WMM's Information element when @p wmm;
     * each element of a length only when it is not 0. Its length, or 0 when @p size is too small.
     */
    size_t wifi_assoc_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                              uint16_t sequence, uint16_t capabilities, const uint8_t *ssid, uint8_t ssid_length,
                              const uint8_t *rates, unsigned rate_count, const uint8_t *rsn, size_t rsn_length,
                              const uint8_t *rsnx, size_t rsnx_length, const uint8_t *ht_cap, const uint8_t *vht_cap,
                              bool wmm, const uint8_t *extra, size_t extra_length);

    /**
     * An HT Capabilities element's body (9.4.2.55): the HT Capability Information @p capabilities, the A-MPDU
     * Parameters @p ampdu, the Supported MCS Set @p mcs, and no extended capabilities, beamforming or antenna
     * selection.
     */
    void wifi_ht_capabilities(uint8_t out[WIFI_HT_CAP], uint16_t capabilities, uint8_t ampdu, const uint8_t mcs[16]);

    /**
     * A VHT Capabilities element's body (9.4.2.157): the VHT Capabilities Information @p capabilities, and the
     * Supported VHT-MCS and NSS Set of @p rx_mcs, @p rx_highest, @p tx_mcs and @p tx_highest.
     */
    void wifi_vht_capabilities(uint8_t out[WIFI_VHT_CAP], uint32_t capabilities, uint16_t rx_mcs, uint16_t rx_highest,
                               uint16_t tx_mcs, uint16_t tx_highest);

    /**
     * Builds an ADDBA response (9.6.4.3) from @p mac to @p bssid, in the clear: the dialog token of the request, its
     * @p status, and the Block Ack Parameter Set and timeout it asked for. Its length, 33, or 0.
     */
    size_t wifi_addba_response(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                               uint16_t sequence, uint8_t dialog, uint16_t status, uint16_t parameters,
                               uint16_t timeout);

    /**
     * Builds an ADDBA request (9.6.4.2) from @p mac to @p bssid, in the clear: the dialog token @p dialog, the Block
     * Ack Parameter Set @p parameters, the @p timeout in TUs and the sequence number @p start of the first frame of
     * the session. Its length, 33, or 0.
     */
    size_t wifi_addba_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                              uint16_t sequence, uint8_t dialog, uint16_t parameters, uint16_t timeout, uint16_t start);

    /**
     * Builds a DELBA (9.6.4.4) from @p mac to @p bssid, in the clear, which ends the session of @p tid: one the
     * station sends in with @p initiator, else one it receives in. Its length, 30, or 0.
     */
    size_t wifi_delba(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                      unsigned tid, bool initiator, uint16_t reason);

    /** The Block Ack Parameter Set (9.4.1.13) of a session of @p tid and @p buffer frames, immediate. */
    uint16_t wifi_ba_parameters(bool amsdu, unsigned tid, unsigned buffer);

    /**
     * Reads a compressed Block Ack Request (9.3.1.7), a control frame of 20 bytes, of one TID: its TID and the
     * sequence number the window starts at from then on. false for any other frame.
     */
    bool wifi_parse_bar(const uint8_t *frame, size_t length, unsigned *tid, uint16_t *start);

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
     * selector the station does not do: 802.11n's below @p phy WIFI_PHY_HT, the station joining with HT, 802.11ac's
     * below WIFI_PHY_VHT, 802.11ax's below WIFI_PHY_HE, and later ones.
     */
    unsigned wifi_common_rates(const uint8_t *network, unsigned network_count, const uint8_t *device,
                               unsigned device_count, unsigned phy, uint8_t out[WIFI_RATES_MAX], bool *unsupported);

/// The PHY the station joins with, for wifi_common_rates().
#define WIFI_PHY_LEGACY 0  ///< 802.11a, b or g.
#define WIFI_PHY_HT     1  ///< 802.11n.
#define WIFI_PHY_VHT    2  ///< 802.11ac.
#define WIFI_PHY_HE     3  ///< 802.11ax.

    /**
     * The rate data frames are sent at, of @p rates: the fastest up to 24 Mbit/s, as a rate a weak link still takes,
     * since the layer has no rate adaptation; 2, 1 Mbit/s, for none.
     */
    uint8_t wifi_data_rate(const uint8_t *rates, unsigned count);

    /// Data frames (data.c): 802.11 and Ethernet, with LLC/SNAP (RFC 1042, and 802.1H's bridge tunnel).

#define WIFI_DATA_HEADER  24
#define WIFI_QOS_HEADER   26    ///< With QoS Control.
#define WIFI_LLC_SNAP     8     ///< LLC/SNAP's header, with the ethertype.
#define WIFI_ETHERNET_MAX 1514  ///< An Ethernet frame without its FCS.

    /** A data frame's MAC header read. */
    typedef struct
    {
        size_t         header;  ///< Its bytes: 24, 26 with QoS Control, 30 with HT Control too.
        bool           to_ds, from_ds, protected_frame, qos, null;
        bool           amsdu;  ///< Its body is an A-MSDU: subframes, each with an MSDU.
        uint8_t        tid;    ///< The QoS Control's, 16 without one.
        const uint8_t *a1, *a2, *a3;
    } wifi_data;

    /** Reads a data frame's header: false for another frame, or a four-address one. */
    bool wifi_parse_data(const uint8_t *frame, size_t length, wifi_data *data);

    /**
     * The A-MSDU subframe at @p *at of the @p length bytes of @p amsdu, the frame's body after its header and CCMP's:
     * its destination @p da, source @p sa, and its MSDU, from LLC/SNAP; @p *at goes on to the next. False at the end,
     * or for a subframe longer than what is left.
     */
    bool wifi_amsdu_next(const uint8_t *amsdu, size_t length, size_t *at, const uint8_t **da, const uint8_t **sa,
                         const uint8_t **msdu, size_t *msdu_length);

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

    /** The same as a QoS data frame of TID @p tid, its header WIFI_QOS_HEADER bytes, normal acknowledgement asked for.
     */
    size_t wifi_ethernet_to_qos_data(const uint8_t *ethernet, size_t length, const uint8_t bssid[6],
                                     const uint8_t mac[6], uint8_t tid, size_t room, uint8_t *out, size_t size);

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

    /// Block Ack sessions (reorder.c, blockack.c, D309): the frames of an A-MPDU put back in order.

#define WIFI_BA_TIDS    8      ///< The TIDs a session is kept for: 0 to 7, the user priorities.
#define WIFI_BA_WINDOW  64     ///< The frames a session's window holds at most, as 802.11n's Block Ack does.
#define WIFI_BA_HOLE_MS 100    ///< Milliseconds a frame missing is waited for, while later ones are held.
#define WIFI_BA_TRIES   3      ///< ADDBA requests sent for a TID before the station gives it up,
#define WIFI_BA_TRY_MS  1000   ///< each waited for this long,
#define WIFI_BA_AFTER   8      ///< once this many data frames of the TID were sent on the connection.
#define WIFI_BA_AGAIN   15000  ///< Milliseconds before a session the access point ended is asked for again.
#define WIFI_SEQUENCES  4096   ///< Sequence numbers: 12 bits.

    /** The frames the sessions of a station hold: one for each place of a window, shared by its TIDs. */
    typedef struct
    {
        uint64_t used;  ///< A bit for each frame in use.
        uint16_t length[WIFI_BA_WINDOW];
        uint8_t  data[WIFI_BA_WINDOW][WIFI_FRAME_MAX];
    } wifi_reorder_pool;

    /** A session's receive window (10.25.6.6): the frames held until those before them come. */
    typedef struct
    {
        uint16_t start;                 ///< The sequence number waited for: the window's first.
        uint16_t size;                  ///< The window's frames, 1 to WIFI_BA_WINDOW.
        uint16_t held;                  ///< Frames held.
        uint64_t since;                 ///< When the frame missing at the window's start began to be waited for.
        int8_t   slot[WIFI_BA_WINDOW];  ///< By sequence number modulo WIFI_BA_WINDOW: the pool's frame, -1 for none.
    } wifi_reorder;

/// What wifi_reorder_input() made of a frame.
#define WIFI_REORDER_RELEASED  0  ///< In order: released, with those held that follow it.
#define WIFI_REORDER_HELD      1  ///< Ahead of a frame missing: held.
#define WIFI_REORDER_DUPLICATE 2  ///< Held already: dropped.
#define WIFI_REORDER_OLD       3  ///< Before the window: a duplicate of one released, or one given up; dropped.
#define WIFI_REORDER_DROPPED   4  ///< Nowhere to hold it: dropped.

    /** Takes a frame released, in the order of its sequence number: it may change it in place. */
    typedef void (*wifi_reorder_release)(void *context, uint8_t *frame, size_t length);

    /** Starts a window of @p size frames, 1 to WIFI_BA_WINDOW, that waits for sequence number @p start. */
    void wifi_reorder_start(wifi_reorder *reorder, uint16_t start, unsigned size);

    /**
     * A frame of sequence number @p sequence came: released at once when it is the one waited for, with those held
     * that follow it; held, copied into @p pool, when it is further in the window; and when it is past the window, the
     * window moves so that it is its last, the frames that leave it released in order, those missing given up. One
     * before the window, or held already, is dropped. WIFI_REORDER_*. @p release may be called with @p frame itself.
     */
    unsigned wifi_reorder_input(wifi_reorder *reorder, wifi_reorder_pool *pool, uint16_t sequence, uint8_t *frame,
                                size_t length, uint64_t now, wifi_reorder_release release, void *context);

    /**
     * Moves the window's start to @p start, as a Block Ack Request tells: the frames held before it are released in
     * order, those missing given up, then those that follow in order. Nothing when @p start is not ahead of the
     * window's start. Returns the sequence numbers given up.
     */
    unsigned wifi_reorder_move(wifi_reorder *reorder, wifi_reorder_pool *pool, uint16_t start, uint64_t now,
                               wifi_reorder_release release, void *context);

    /**
     * Gives up the frame missing at the window's start once it was waited for @p ms milliseconds: the window moves
     * to the first frame held, which is released with those that follow it. Returns the sequence numbers given up.
     */
    unsigned wifi_reorder_expire(wifi_reorder *reorder, wifi_reorder_pool *pool, uint64_t now, uint64_t ms,
                                 wifi_reorder_release release, void *context);

    /**
     * Empties the window, as its session ends: the frames held are released in order, or dropped when @p release is
     * NULL. Returns how many there were.
     */
    unsigned wifi_reorder_flush(wifi_reorder *reorder, wifi_reorder_pool *pool, wifi_reorder_release release,
                                void *context);

/// A session's state, each way.
#define WIFI_BA_NONE 0  ///< No session.
#define WIFI_BA_ASKED \
    1                      ///< Receiving: the access point asked, and the device is to be told before the answer.
                           ///< Sending: the station asked, and waits for the answer.
#define WIFI_BA_AGREED  2  ///< Sending: the access point agreed, and the device is to be told.
#define WIFI_BA_ACTIVE  3  ///< The session is on.
#define WIFI_BA_ENDING  4  ///< It ended, and the device is to be told.
#define WIFI_BA_REFUSED 5  ///< Sending: not asked for again on this connection.

    /** A session the station receives A-MPDUs in, of one TID. */
    typedef struct
    {
        uint8_t      state;  ///< WIFI_BA_*.
        uint8_t      dialog;
        bool         amsdu;    ///< A-MSDUs may come in it.
        bool         device;   ///< The device was told of it, and is told of its end.
        uint16_t     buffer;   ///< Its window's frames.
        uint16_t     timeout;  ///< TUs without a frame after which it ends; 0 for never.
        uint16_t     start;    ///< The sequence number it started at.
        uint64_t     last;     ///< When its last frame came.
        wifi_reorder reorder;
    } wifi_ba_rx;

    /** A session the station sends A-MPDUs in, of one TID. */
    typedef struct
    {
        uint8_t  state;  ///< WIFI_BA_*.
        uint8_t  dialog;
        uint8_t  tries;
        bool     amsdu;
        uint16_t buffer;  ///< The frames the access point's window holds.
        uint16_t timeout;
        uint16_t start;     ///< The sequence number of its first frame.
        uint32_t frames;    ///< Data frames of the TID sent on the connection.
        uint64_t deadline;  ///< When the answer is given up, or when the session may be asked for again.
    } wifi_ba_tx;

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

/// What a device does of 802.11n and QoS, as the station is told by wifi_sta_device().
#define WIFI_DEVICE_RATE_CONTROL 0x01  ///< DOS64_WIFI_DEVICE_RATE_CONTROL: it chooses the data frames' rate itself.
#define WIFI_DEVICE_QOS          0x02  ///< DOS64_WIFI_DEVICE_QOS: it sends QoS data frames.
#define WIFI_DEVICE_HE           0x08  ///< DOS64_WIFI_DEVICE_HE: it does 802.11ax, of wifi_sta_device_he()'s.
#define WIFI_DEVICE_AMPDU_RX     0x10  ///< DOS64_WIFI_DEVICE_AMPDU_RX: it receives A-MPDUs and acknowledges them.
#define WIFI_DEVICE_REORDER      0x20  ///< DOS64_WIFI_DEVICE_REORDER: it hands their frames on in order itself.
#define WIFI_DEVICE_AMPDU_TX     0x40  ///< DOS64_WIFI_DEVICE_AMPDU_TX: it sends A-MPDUs in the sessions set up.
#define WIFI_DEVICE_MGMT_DECRYPT 0x80  ///< DOS64_WIFI_DEVICE_MGMT_DECRYPT: its pairwise key decrypts management frames.

/// The wider channels a device tunes itself, as the station is told by wifi_sta_device_wide().
#define WIFI_WIDTH_40  0x01  ///< DOS64_WIFI_WIDTH_40.
#define WIFI_WIDTH_80  0x02  ///< DOS64_WIFI_WIDTH_80.
#define WIFI_WIDTH_160 0x04  ///< DOS64_WIFI_WIDTH_160, of 802.11ax at 6 GHz.

/// The bits of HT Capability Information (9.4.2.55.2) the station takes out on a 20 MHz channel.
#define WIFI_HT_40MHZ_BITS 0x1042  ///< Supported Channel Width Set, Short GI for 40 MHz, DSSS/CCK in 40 MHz.

    /** A station: a device's connection to a network. */
    typedef struct
    {
        wifi_sta_ops ops;
        uint8_t      mac[6];
        uint8_t      device_rates[WIFI_RATES_MAX];
        uint8_t      device_rate_count;
        uint32_t     device_flags;            ///< WIFI_DEVICE_*.
        uint8_t      device_ht[WIFI_HT_CAP];  ///< The device's HT Capabilities element's body, with device_ht_valid.
        bool         device_ht_valid;
        uint8_t      device_widths;        ///< WIFI_WIDTH_*.
        uint8_t device_vht[WIFI_VHT_CAP];  ///< The device's VHT Capabilities element's body, with device_vht_valid.
        bool    device_vht_valid;
        wifi_he device_he;  ///< The device's HE capabilities, with device_he_valid.
        bool    device_he_valid;

        // The network.
        uint8_t  bssid[6];
        uint8_t  ssid[WIFI_SSID_MAX];
        uint8_t  ssid_length;
        uint8_t  channel;   ///< Its number in the band of mhz.
        uint16_t mhz;       ///< Its primary channel's frequency.
        uint16_t interval;  ///< Its beacon interval, in TUs.
        uint16_t capabilities;
        uint16_t security;  ///< DOS64_WIFI_SECURITY_* of the connection.
        uint8_t  rates[WIFI_RATES_MAX];
        uint8_t  rate_count;
        uint8_t  data_rate;
        uint8_t  dtim_period;   ///< 0 when no beacon told it.
        bool     ap_erp_valid;  ///< The network had an ERP element as it was joined (D310), or as it last beaconed:
        uint8_t  ap_erp;        ///< its byte, which tells the device whether to protect its frames.
        bool     protection_changed;  ///< A later beacon changed ap_erp or ap_ht_op's protection: the device is told.
        uint32_t protection_changes;  ///< How many times.

        // 802.11n and QoS (D297).
        bool      ht;        ///< The connection is 802.11n's: the association request had the device's HT capabilities.
        bool      qos;       ///< Its data frames are QoS ones: the network has WMM, and the request had WMM's element.
        bool      ht_40mhz;  ///< With ht: the network allows 40 MHz, which the station uses when its device does.
        uint8_t   ap_ht_cap[WIFI_HT_CAP];  ///< With ht: the access point's HT Capabilities element's body.
        uint8_t   ap_ht_op[WIFI_HT_OP];    ///< And its HT Operation element's body.
        wifi_edca edca[WIFI_ACS];          ///< With qos: the network's EDCA parameters, by ACI.
        uint16_t  qos_sequence;            ///< The sequence number of the next QoS data frame, of TID 0.

        // Wider channels and 802.11ac (D304).
        bool    vht;     ///< The connection is 802.11ac's: the request had the device's VHT capabilities.
        uint8_t width;   ///< The channel's width the station uses, in MHz: 20, 40, 80, or 160 at 6 GHz.
        uint8_t center;  ///< The channel at its centre, in the band of mhz: the primary channel at 20 MHz.
        uint8_t ap_vht_cap[WIFI_VHT_CAP];  ///< With vht: the access point's VHT Capabilities element's body.
        uint8_t ap_vht_op[WIFI_VHT_OP];    ///< And its VHT Operation element's body, all 0 without one.

        // 6 GHz and 802.11ax (D306).
        bool     he;                        ///< The connection is 802.11ax's: the request had the device's HE ones.
        wifi_he  ap_he;                     ///< With he: the access point's HE capabilities.
        uint8_t  ap_he_op[WIFI_HE_OP_MAX];  ///< And its HE Operation element's body.
        uint8_t  ap_he_op_length;
        uint16_t center_mhz;  ///< The centre frequency of the channel of width.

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
        uint64_t amsdu_rx;        ///< A-MSDUs received, whose MSDUs count in rx_data.
        uint64_t addba_declined;  ///< Block Ack sessions the access point asked for, declined.

        // Block Ack sessions (D309), by TID: those the station receives A-MPDUs in, and those it sends them in.
        wifi_reorder_pool *reorder_pool;  ///< Where frames are held; NULL when none are: the device reorders, or
                                          ///< no session is taken.
        wifi_ba_rx         ba_rx[WIFI_BA_TIDS];
        wifi_ba_tx         ba_tx[WIFI_BA_TIDS];
        uint8_t            ba_dialog;                 ///< The dialog token of the last ADDBA request sent.
        uint64_t           ba_now;                    ///< The time, for the frames a window releases.
        uint16_t           last_sequence[WIFI_TIDS];  ///< The Sequence Control of the last frame taken, by TID, and
        bool               last_sequence_valid[WIFI_TIDS];  ///< whether there is one: a frame sent again is told by it.
        uint64_t           ba_rx_sessions, ba_tx_sessions;  ///< Sessions started, each way.
        uint64_t           ba_in_order, ba_held, ba_duplicates, ba_old, ba_given_up, ba_dropped, ba_bars;
        uint64_t           ba_bars_unused;  ///< Block Ack Requests that found no window to move.
        uint64_t           rx_retries;      ///< Frames sent again by the access point that had already come, dropped.
    } wifi_sta;

    /** Sets a station up for a device of address @p mac and @p rates (NULL for 802.11b and g's twelve). */
    void wifi_sta_init(wifi_sta *sta, const wifi_sta_ops *ops, const uint8_t mac[6], const uint8_t *rates,
                       unsigned rate_count);

    /**
     * Tells the station what its device does of 802.11n and QoS: @p flags, WIFI_DEVICE_*, and its HT Capabilities
     * element's body @p ht_cap, NULL for a device without 802.11n. A device with QoS joins a network with WMM with QoS
     * data frames; one with HT too joins an 802.11n network at its rates, on 20 MHz. Kept across joins.
     */
    void wifi_sta_device(wifi_sta *sta, uint32_t flags, const uint8_t *ht_cap);

    /**
     * Tells the station what its device does of wider channels and 802.11ac: @p widths, WIFI_WIDTH_*, which it tunes
     * itself once told of the network, and its VHT Capabilities element's body @p vht_cap, NULL for a device without
     * 802.11ac, which needs HT and 80 MHz. A device with HT joins a network of 40 MHz on 40 MHz, one with 802.11ac a
     * network of it at 5 GHz with VHT, on 80 MHz when the network is. Kept across joins.
     */
    void wifi_sta_device_wide(wifi_sta *sta, uint8_t widths, const uint8_t *vht_cap);

    /**
     * The width and centre the station uses on the network @p bss, its primary channel @p channel: 40 MHz with
     * @p widths' WIFI_WIDTH_40 when its HT Operation has a secondary channel and allows any width, and its HT
     * capabilities 40 MHz; 80 MHz with WIFI_WIDTH_80 too and @p vht when its VHT Operation is of 80 MHz or more and
     * the primary channel is within the 80 MHz of its first segment. 20 MHz otherwise, centred on the channel.
     */
    void wifi_sta_width(const wifi_bss *bss, uint8_t channel, uint8_t widths, bool vht, uint8_t *width,
                        uint8_t *center);

    /**
     * Tells the station the device's HE capabilities, NULL for a device without 802.11ax: one with them and with QoS
     * joins an 802.11ax network with them, at 5 GHz with VHT too, and a 6 GHz one only so. Kept across joins.
     */
    void wifi_sta_device_he(wifi_sta *sta, const wifi_he *he);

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
     * A beacon or probe response of the station's access point, read (D317): when its ERP element, or its HT
     * Operation's protection (HT Protection, Nongreenfield HT STAs Present, OBSS Non-HT STAs Present) is not what the
     * station has, the station takes it and sets protection_changed, for the device to be told.
     */
    void wifi_sta_beacon(wifi_sta *sta, const wifi_beacon *beacon);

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

    /// Block Ack sessions (blockack.c, D309). The access point's ADDBA request is accepted for a device that
    /// receives A-MPDUs, immediate Block Ack alone: the device is told at the next tick, then the answer goes. The
    /// frames of the session go through its window, but for a device that reorders itself. For a device that sends
    /// A-MPDUs, the station asks for a session of each TID it sends data frames of, and tells the device once the
    /// access point agreed. Sessions end with a DELBA, either way, with their timeout, and with the connection.

    struct dos64_wifi_device;

    /** Gives the station the frames its sessions hold; NULL for none. Kept across joins. */
    void wifi_sta_reorder_pool(wifi_sta *sta, wifi_reorder_pool *pool);

    /** A Block Ack action frame of the access point's, @p body from its category: ADDBA request or response, DELBA. */
    void wifi_ba_action(wifi_sta *sta, const uint8_t *body, size_t length, uint64_t now);

    /** A control frame of the access point's: a Block Ack Request moves its session's window. */
    void wifi_ba_control(wifi_sta *sta, const uint8_t *frame, size_t length, uint64_t now);

    /**
     * A QoS data frame for the station, of @p tid and sequence number @p sequence: true when a session took it, which
     * hands it, and those it releases, to wifi_sta_data_accepted() in order; false when there is none, or the device
     * reorders, and the frame is the caller's to take.
     */
    bool wifi_ba_data(wifi_sta *sta, unsigned tid, uint16_t sequence, uint8_t *frame, size_t length, uint64_t now);

    /** A QoS data frame of @p tid is being sent: counted, so that its session is asked for. */
    void wifi_ba_sent(wifi_sta *sta, unsigned tid);

    /** The sessions' timeouts at @p now: frames missing given up, sessions idle ended, ADDBA requests sent. */
    void wifi_ba_tick(wifi_sta *sta, uint64_t now);

    /** Forgets every session, the frames held dropped, as the connection ends or starts. */
    void wifi_ba_reset(wifi_sta *sta);

    /**
     * Tells @p device's block_ack of the sessions that wait for it: one the access point asked for, which is then
     * answered, accepted or declined as the device says; one the access point agreed to, which the device then sends
     * A-MPDUs in; and those ended. A device without block_ack is told nothing, and takes them all. false when the
     * device went away while it waited, which *@p generation changing tells.
     */
    bool wifi_ba_service(wifi_sta *sta, struct dos64_wifi_device *device, const volatile unsigned *generation);

    /// What sta.c gives blockack.c.

    /** Sends a robust management frame built at @p frame, with 16 bytes of room after it: protected when they are. */
    void wifi_sta_send_robust(wifi_sta *sta, uint8_t *frame, size_t length);

    /** The sequence number of the station's next management frame. */
    uint16_t wifi_sta_next_sequence(wifi_sta *sta);

    /** A data frame for the station, in its order: decrypted, checked for replay, its MSDUs delivered. */
    void wifi_sta_data_accepted(wifi_sta *sta, uint8_t *frame, size_t length, uint64_t now);

    /// Keys in a device that does CCMP itself (keys.c, D298): it encrypts and decrypts the data frames of the keys it
    /// takes; management frames, and the keys it refuses, stay the station's.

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
// SPDX-License-Identifier: ISC AND BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2014, 2016 genua gmbh <info@genua.de>
 *   Author: Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2014 Fixup Software Ltd.
 * Copyright (c) 2017, 2019, 2020 Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * Based on BSD-licensed source modules in the Linux iwlwifi driver, which were used as the reference documentation
 * for OpenBSD's implementation, under this licence:
 *
 * Copyright(c) 2017 Intel Deutschland GmbH
 * Copyright(c) 2018 - 2019 Intel Corporation
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 *  * Neither the name Intel Corporation nor the names of its
 *    contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file iwx.h
 * @brief IWX.SYS's logic that touches no device: the devices and their firmware, the firmware file, the NVM, the
 * commands built and the notifications read.
 *
 * fw.c, nvm.c, cmd.c and rx.c are ported from OpenBSD's if_iwx.c, function by function, and compiled by the host's
 * unit tests too; iwx.c drives the hardware with them.
 */

#ifndef IWX_IWX_H
#define IWX_IWX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iwlapi.h"
#include "iwxreg.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// The device families iwx tells apart, as its IWX_DEVICE_FAMILY_*.
#define IWX_FAMILY_22000 1  ///< The AX200 and the AX201.
#define IWX_FAMILY_AX210 2  ///< The AX210 and the AX211.

    /// What the PCI IDs and the chip's registers tell of a device: iwx_attach()'s table and iwx_find_device_cfg().
    typedef struct
    {
        const char *name;      ///< Its marketing name, as "Wi-Fi 6 AX200".
        const char *firmware;  ///< Its microcode, from \\DOS64: "FIRMWARE\\iwlwifi\\iwlwifi-cc-a0-77.ucode".
        const char *pnvm;      ///< Its platform NVM file, or NULL.
        int         family;    ///< IWX_FAMILY_*.
        bool        integrated;
        uint32_t    ltr_delay;  ///< IWX_SOC_FLAGS_LTR_APPLY_DELAY_*.
        uint32_t    xtal_latency;
        bool        low_latency_xtal;
        bool        uhb;  ///< It has 6 GHz channels in its NVM.
    } iwx_device;

    /**
     * The device of PCI device @p device_id, subsystem @p subsystem_id, of MAC type @p hw_rev and RF @p rf_id: NULL for
     * one IWX.SYS does not take. Only the discrete AX200 and AX210 are taken; the others need their SoC's settings.
     */
    const iwx_device *iwx_find_device(uint16_t device_id, uint16_t subsystem_id, uint32_t hw_rev, uint32_t rf_id);

    /// The microcode file (iwx_read_firmware()).

#define IWX_SECTIONS_MAX 69  ///< iwx's IWX_UCODE_SECT_MAX.
#define IWX_UCODE_TYPES  4   ///< Regular, init, WoWLAN and sniffer images.

#define IWX_MAX_FW_CMD_VERSIONS 704  ///< if_iwxvar.h's.

    typedef struct
    {
        const uint8_t *data;  ///< In the file read.
        uint32_t       length;
        uint32_t       offset;  ///< The device's address it goes at, or one of the separators.
    } iwx_section;

    typedef struct
    {
        uint32_t major, minor, api;  ///< Its version.
        uint32_t phy_config;         ///< IWX_UCODE_TLV_PHY_SKU.
        uint32_t capa_flags;         ///< IWX_UCODE_TLV_FLAGS.
        uint8_t  api_bits[(IWX_NUM_UCODE_TLV_API + 7) / 8];
        uint8_t  capa_bits[(IWX_NUM_UCODE_TLV_CAPA + 7) / 8];
        uint32_t n_scan_channels;
        uint32_t max_probe_length;
        uint32_t umac_error_table, lmac_error_table;  ///< From the debug TLVs, 0 for none.
        uint8_t  default_calib_flow[IWX_UCODE_TYPES], default_calib_event[IWX_UCODE_TYPES];

        iwx_section sections[IWX_SECTIONS_MAX];  ///< The regular image's, IWX_UCODE_TLV_SEC_RT, in the file's order.
        unsigned    section_count;
        unsigned    lmac_count, umac_count, paging_count;  ///< iwx_init_fw_sec()'s split of them.

        const uint8_t *iml;  ///< The image loader of AX210 devices, NULL for none.
        uint32_t       iml_length;
        const uint8_t *pnvm;  ///< A platform NVM in the file itself, NULL for none.
        uint32_t       pnvm_length;

        struct iwx_fw_cmd_version cmd_versions[IWX_MAX_FW_CMD_VERSIONS];
        unsigned                  cmd_version_count;

        unsigned tlvs;     ///< TLVs read.
        unsigned ignored;  ///< Of them, those iwx skips.
        uint32_t bad_tlv;  ///< The type of the TLV that made it fail.
    } iwx_firmware;

/** The parse's results: 0, or one of these. */
#define IWX_FW_OK        0
#define IWX_FW_BAD_MAGIC 1  ///< Not a TLV microcode file.
#define IWX_FW_SHORT     2  ///< A TLV goes past the end.
#define IWX_FW_BAD_TLV   3  ///< A TLV iwx refuses: of an unknown type or a wrong length.
#define IWX_FW_NO_IMAGE  4  ///< It has no regular image.

    /** Parses microcode file @p data, @p size bytes, which stays valid while @p fw is used, as iwx_read_firmware(). */
    int iwx_parse_firmware(const uint8_t *data, size_t size, iwx_firmware *fw);

    bool iwx_fw_has_api(const iwx_firmware *fw, unsigned api);
    bool iwx_fw_has_capa(const iwx_firmware *fw, unsigned capa);

    /** A command's version in the firmware, iwx_lookup_cmd_ver(): IWX_FW_CMD_VER_UNKNOWN when it does not tell. */
    uint8_t iwx_lookup_cmd_ver(const iwx_firmware *fw, uint8_t group, uint8_t command);
    uint8_t iwx_lookup_notif_ver(const iwx_firmware *fw, uint8_t group, uint8_t command);

    /** The version as Linux prints it, iwx_fw_version_str(). */
    void iwx_fw_version_text(const iwx_firmware *fw, char *text, size_t size);

    /// The platform NVM of AX210 devices (iwx_pnvm_parse()).

    typedef struct
    {
        const uint8_t *data[IWX_MAX_DRAM_ENTRY];  ///< The sections for the device, in the file read.
        uint32_t       length[IWX_MAX_DRAM_ENTRY];
        unsigned       count;
        uint32_t       total;
        uint32_t       version;  ///< Its SHA-1's first word, IWX_UCODE_TLV_PNVM_VERSION.
    } iwx_pnvm;

    /**
     * Finds in platform NVM file @p data the sections of the device of SKU @p sku_id and of MAC type and RF @p hw_rev
     * and
     * @p rf_id: true when found.
     */
    bool iwx_parse_pnvm(const uint8_t *data, size_t size, const uint32_t sku_id[3], uint32_t hw_rev, uint32_t rf_id,
                        iwx_pnvm *pnvm);

    /// The NVM (iwx_nvm_get(), iwx_init_channel_map()).

    /** A channel the device may use, as dos64_wifi_channel. */
    typedef struct
    {
        uint16_t mhz;
        uint8_t  number;
        uint8_t  flags;  ///< IWX_CHANNEL_*.
    } iwx_channel;

#define IWX_CHANNEL_PASSIVE   0x01  ///< As DOS64_WIFI_CHANNEL_PASSIVE: not active, or radar to watch for.
#define IWX_CHANNEL_NO_40MHZ  0x02  ///< As DOS64_WIFI_CHANNEL_NO_40MHZ: no 40 MHz channel holds it,
#define IWX_CHANNEL_NO_80MHZ  0x04  ///< nor an 80 MHz one,
#define IWX_CHANNEL_NO_160MHZ 0x08  ///< nor a 160 MHz one.
#define IWX_CHANNELS_MAX      110   ///< 14 at 2.4 GHz, 37 at 5 GHz and 59 at 6 GHz.

/// Bands, by their frequency, and their channels' numbers (D305).
#define IWX_MHZ_5GHZ 4900  ///< 5 GHz from here,
#define IWX_MHZ_6GHZ 5925  ///< and 6 GHz from here, channel n at 5950 + 5n MHz and channel 2 at 5935 MHz.

    /** The firmware's band of a frequency, IWX_PHY_BAND_*. */
    uint8_t iwx_mhz_band(unsigned mhz);

    /** The number of a frequency's channel in its band. */
    unsigned iwx_mhz_number(unsigned mhz);

    /** The frequency of channel @p number of band @p band, IWX_PHY_BAND_*: 0 for none. */
    unsigned iwx_mhz(uint8_t band, unsigned number);

    typedef struct
    {
        uint16_t version;
        uint8_t  addresses;  ///< MAC addresses it has.
        bool     band_24, band_5, ht, vht, he, mimo_disabled, lar;
        uint8_t  valid_tx_ant, valid_rx_ant;
        uint32_t mac_sku_flags;
    } iwx_nvm;

    /** Reads an NVM_GET_INFO response of @p length bytes, v4 when @p v4: false when its length is wrong. */
    bool iwx_parse_nvm(const void *response, size_t length, bool v4, bool lar_supported, iwx_nvm *nvm);

    /** The device's 802.11n, as iwx_setup_ht_rates() and iwx_attach() set net80211's up, on 20 and 40 MHz channels. */
    typedef struct
    {
        bool     ht;            ///< The NVM's SKU enables 802.11n.
        bool     mimo;          ///< Two streams: MIMO is not disabled, and two antennas receive.
        bool     tx_stbc;       ///< More than one antenna sends.
        uint16_t capabilities;  ///< HT Capability Information: 40 MHz, short GI, SM power save off, STBC.
        uint8_t  ampdu;         ///< A-MPDU Parameters: 64 KiB, 4 microseconds between MPDUs.
        uint8_t  mcs[16];       ///< The Supported MCS Set: MCS 0 to 7, 8 to 15 with MIMO; TX as RX.
    } iwx_ht_caps;

    /** The device's 802.11n of its NVM and its valid antennas, @p caps all 0 without it: whether it has it. */
    bool iwx_ht_capabilities(const iwx_nvm *nvm, uint8_t valid_tx_ant, uint8_t valid_rx_ant, iwx_ht_caps *caps);

    /**
     * The channels of a channel profile, @p count entries of 32 bits when @p v4, else of 16: those valid, at 2.4 GHz,
     * at 5 GHz when @p band_5 and at 6 GHz when @p uhb, in @p channels, each with the widths it allows: how many.
     */
    unsigned iwx_channel_map(const void *profile, unsigned count, bool v4, bool uhb, bool band_5,
                             iwx_channel *channels);

    /** The channels of the NVM_GET_INFO response: how many. */
    unsigned iwx_nvm_channels(const void *response, bool v4, bool uhb, bool band_5, iwx_channel *channels);

    /** The channels of an MCC_UPDATE response of @p length bytes, and its country in @p mcc: how many, -1 when bad. */
    int iwx_mcc_channels(const void *response, size_t length, bool uhb, bool band_5, iwx_channel *channels,
                         uint16_t *mcc);

    /** The address in the MAC_ADDR registers, iwx_flip_hw_address(). */
    void iwx_flip_hw_address(uint32_t mac_addr0, uint32_t mac_addr1, uint8_t address[6]);

    /** Whether an address is one of a device: not multicast, broadcast, zero or Intel's reserved one. */
    bool iwx_valid_mac_address(const uint8_t address[6]);

    /// Commands (iwx_phy_ctxt_cmd(), iwx_mac_ctxt_cmd(), iwx_binding_cmd(), iwx_add_sta_cmd(), iwx_tx()).

    /** The center frequency of channel @p number: 2.4 GHz to 14, 5 GHz from 32. */
    unsigned iwx_channel_mhz(unsigned number);

    /** A channel as the PHY context takes it: its primary channel's frequency, its width and its centre frequency. */
    typedef struct
    {
        uint16_t mhz;
        uint16_t width;       ///< 20, 40, 80 or 160 MHz.
        uint16_t center_mhz;  ///< mhz at 20 MHz.
    } iwx_chandef;

    /** The PHY context's width and control channel position of @p def, IWX_PHY_VHT_*, as iwx_get_vht_ctrl_pos(). */
    void iwx_chandef_info(const iwx_chandef *def, uint8_t *width, uint8_t *ctrl_pos);

    /** What a command is: its ID, with its group and version, iwx_cmd_id(), and its bytes. */
    typedef struct
    {
        uint32_t id;
        uint16_t length;
        uint8_t  data[IWX_DEF_CMD_PAYLOAD_SIZE];
    } iwx_command;

/** The context IDs IWX.SYS uses: one PHY context, one MAC context, both of color 0. */
#define IWX_PHY_ID 0
#define IWX_MAC_ID 0
#define IWX_COLOR  0

#define IWX_MONITOR_STA_ID 2  ///< if_iwxvar.h's: the station of a listener.

    /**
     * Its PHY context on @p def, its band, channel, width and control channel position, as iwx_phy_ctxt_cmd(), of
     * @p chains receive chains, idle and active, 1, or 2 for a network with MIMO, as iwx_run() updates it: false for a
     * version it does not know, or 6 GHz without the firmware's ultra high band channels.
     */
    bool iwx_build_phy_context(iwx_command *c, uint32_t action, const iwx_chandef *def, uint8_t valid_rx_ant, bool uhb,
                               bool cdb, int cmd_version, bool rlc_v2, unsigned chains);

    /** The RLC_CONFIG command of the PHY context, iwx_phy_send_rlc(), of @p chains receive chains. */
    void iwx_build_rlc(iwx_command *c, uint8_t valid_rx_ant, unsigned chains);

    /**
     * Its MAC context: a listener, taking every frame, as iwx_mac_ctxt_cmd() makes in monitor mode, @p assoc as
     * iwx_run() modifies it once added.
     */
    void iwx_build_listener_mac(iwx_command *c, uint32_t action, const uint8_t address[6], bool assoc);

    /** The binding of the MAC context to the PHY context, as iwx_binding_cmd(), on the LMAC of frequency @p mhz. */
    void iwx_build_binding(iwx_command *c, uint32_t action, unsigned mhz, bool cdb);

    /** The station of the monitor, iwx_add_sta_cmd() in monitor mode. */
    void iwx_build_monitor_station(iwx_command *c);

    /** The queue @p qid of station @p sta_id and TID @p tid, of @p slots entries, iwx_enable_txq(). */
    bool iwx_build_queue(iwx_command *c, int cmd_version, uint8_t sta_id, uint8_t tid, unsigned slots,
                         uint64_t descriptors, uint64_t byte_counts);

    /** The rate_n_flags of a frame sent at @p rate, in 500 kbit/s, as iwx_tx_fill_cmd() for a management frame. */
    uint32_t iwx_rate_n_flags(unsigned rate, int version);

    /**
     * The TX command of an 802.11 frame of @p length bytes: its header, @p header bytes of it, goes in the command, of
     * the AX210's layout when @p gen3, padded to 4 bytes. Not encrypted by the firmware, IWX_TX_FLAGS_ENCRYPT_DIS,
     * unless @p encrypt: a protected data frame whose key the firmware has, given without its CCMP header and MIC, as
     * iwx_tx() gives it. @p rate_n_flags is the rate to send at, 0 for the firmware's rate scaling; @p flags adds
     * IWX_TX_FLAGS_* to those. The size of the command, without its header and padding.
     */
    size_t iwx_build_tx(uint8_t *command, bool gen3, const uint8_t *frame, size_t header, size_t length,
                        uint32_t rate_n_flags, uint32_t flags, bool encrypt);

    /**
     * iwx_tx_fill_cmd()'s choice for a frame: a management, control or group frame at @p rate, in 500 kbit/s; a data
     * frame to the access point at the firmware's rate scaling when @p rate_scaling, else at @p data_rate. An EAPOL
     * frame goes at high priority. Its rate_n_flags in @p rate_n_flags, 0 for rate scaling; its IWX_TX_FLAGS_*.
     */
    uint32_t iwx_tx_flags(const uint8_t *frame, size_t length, bool rate_scaling, unsigned rate, unsigned data_rate,
                          int version, uint32_t *rate_n_flags);

    /// Station mode (iwx_auth(), iwx_run(), iwx_run_stop(), iwx_deauth()).

#define IWX_STATION_ID 0     ///< if_iwxvar.h's: the station of the access point joined.
#define IWX_RATES_MAX  16    ///< Rates an access point lists, of both its elements.
#define IWX_MAX_LEN    2312  ///< net80211's IEEE80211_MAX_LEN: the longest MPDU of a non-HT station.
#define IWX_HT_MAX_LEN 3839  ///< And of an HT station, as iwx tells TLC_MNG_CONFIG,
#define IWX_HE_MAX_LEN 3895  ///< and of an HE station, the HE 6 GHz Band Capabilities' it declares.

    /** An access category's EDCA parameters, as net80211's ieee80211_edca_ac_params. */
    typedef struct
    {
        uint8_t  ecwmin, ecwmax, aifsn;
        uint16_t txop;  ///< In units of 32 microseconds.
    } iwx_edca;

    /** What the driver knows of an access point, from its beacons, probe responses and association response. */
    typedef struct
    {
        uint8_t  bssid[6];
        uint16_t interval;      ///< Beacon interval, in TUs; 0 when not heard.
        uint16_t capabilities;  ///< Its capability information.
        uint8_t  dtim_period;   ///< From its TIM element; 0 when no beacon was heard.
        uint8_t  dtim_count;
        bool     protection;            ///< Its ERP element asks for protection of OFDM frames.
        uint8_t  rates[IWX_RATES_MAX];  ///< In 500 kbit/s, with the basic bit, 0x80.
        uint8_t  rate_count;
        uint16_t aid;      ///< From the association response, without its two top bits.
        uint64_t tsf;      ///< The timestamp of its last beacon or probe response.
        uint32_t rx_time;  ///< The device's time, in microseconds, at which that was received.

        // What the 802.11 layer tells of the connection, with set_peer, as net80211's node gives iwx: 0 until then.
        bool     ht;             ///< The connection is 802.11n's: the access point's HT capabilities below apply.
        bool     qos;            ///< Its data frames are QoS ones: edca is the network's, WMM's.
        uint16_t ht_caps;        ///< The access point's HT Capability Information,
        uint8_t  ampdu;          ///< its A-MPDU Parameters,
        uint8_t  rx_mcs[2];      ///< the MCS 0 to 7 and 8 to 15 it receives,
        uint8_t  ht_protection;  ///< and its HT Operation's protection mode, 0 to 3.
        iwx_edca edca[4];        ///< By access category: best effort, background, video, voice.
        bool     vht;            ///< The connection is 802.11ac's: the access point's VHT capabilities below apply.
        uint32_t vht_caps;       ///< Its VHT Capabilities Information,
        uint16_t vht_rx_mcs;     ///< and the VHT-MCS it receives, two bits a number of streams.
        bool     he;             ///< The connection is 802.11ax's: the access point's HE capabilities below apply.
        uint8_t  he_phy[11];     ///< Its HE PHY capabilities,
        uint16_t he_mcs[4];      ///< and its RX and TX HE-MCS maps up to 80 MHz and at 160 MHz;
        uint32_t he_params;      ///< its HE Operation Parameters, 24 bits,
        uint8_t  he_color;       ///< and BSS Color Information.
        uint16_t width;          ///< The channel's width the station uses, in MHz; 0 until told, as 20.
        uint16_t center_mhz;     ///< And its centre frequency.
    } iwx_bss;

    /**
     * The width the station uses on the channel of @p mhz, as the 802.11 layer chose it, @p width MHz centred on
     * @p center_mhz, into @p bss, whose ht, vht and he are set: 40 MHz at most for an 802.11n connection, 80 for an
     * 802.11ac one, 160 for an 802.11ax one, and 20 for any other, or for a centre that is not one of that width
     * around the primary channel.
     */
    void iwx_bss_set_width(iwx_bss *bss, unsigned mhz, unsigned width, unsigned center_mhz);

    /**
     * Takes @p bss back to the 20 MHz of its primary channel, @p mhz, for a firmware that refused the wider PHY
     * context: ADD_STA, the MAC context and TLC_MNG_CONFIG are then of 20 MHz. Whether it was wider.
     */
    bool iwx_bss_narrow(iwx_bss *bss, unsigned mhz);

/// What a MONITOR_NOTIF asks of the station (D342).
#define IWX_MONITOR_IGNORE 0  ///< Nothing: another type, or a station already of 20 MHz.
#define IWX_MONITOR_NARROW 1  ///< The extension channel is busy at 2.4 GHz: the station goes to its 20 MHz.
#define IWX_MONITOR_NARROW_TX \
    2  ///< It is busy at 5 or 6 GHz: the station sends on its primary 20 MHz, and still receives on the whole channel
       ///< (D355).

    /**
     * What the MONITOR_NOTIF of @p length bytes at @p payload asks of a station on @p mhz, @p width MHz wide:
     * IWX_MONITOR_*, or -1 when it is too short; its type in @p type. The firmware tells the extension channel's clear
     * channel assessment busy, and its frames wider than 20 MHz stop going, where neighbours on a secondary channel
     * take the air: at 2.4 GHz on 40 MHz, and at 6 GHz on 160 MHz in runs on the card.
     */
    int iwx_monitor_action(const void *payload, size_t length, unsigned mhz, unsigned width, uint32_t *type);

#define IWX_TX_STALL_MS 500  ///< Frames queued without a TX response for this long: the queue counts as stalled.

    /**
     * Whether @p queued frames waiting since @p since, the last TX response or the first frame queued after none, are
     * stalled at @p now, in milliseconds.
     */
    bool iwx_tx_stalled(unsigned queued, uint64_t since, uint64_t now);

/// A-MPDUs sent (D355), as OpenBSD's iwx_sta_tx_agg_start(), iwx_rx_tx_cmd() and iwx_rx_compressed_ba() do them.
#define IWX_AGG_TIDS   8   ///< The TIDs of QoS data that have an aggregation queue: 0 to 7.
#define IWX_AGG_WINDOW 64  ///< The window the firmware's scheduler sends in: a session of a smaller one is refused.

    /**
     * The TID of a frame of @p length bytes that an aggregation queue may take: a QoS data frame with data (not a
     * QoS Null), to a unicast address, of TID 0 to 7. -1 for any other.
     */
    int iwx_agg_tid(const uint8_t *frame, size_t length);

    /** A queue's progress in a compressed Block Ack notification. */
    typedef struct
    {
        uint16_t queue;  ///< The firmware's number of the queue.
        uint16_t index;  ///< The queue's index its frames are done up to, not included: of the ring's hardware count.
        uint8_t  tid;
    } iwx_ba_tfd;

    /** A compressed Block Ack notification (BA_NOTIF), what iwx_rx_compressed_ba() reads of it. */
    typedef struct
    {
        uint32_t   flags;  ///< IWX_MVM_BA_RESP_*'s bits: why it came.
        uint16_t   txed;   ///< Frames sent in the A-MPDU, of every TID,
        uint16_t   done;   ///< and those the Block Ack acknowledged.
        uint32_t   rate;   ///< The rate_n_flags it was sent at.
        unsigned   count;  ///< The queues in tfd,
        iwx_ba_tfd tfd[IWX_AGG_TIDS];
    } iwx_ba_notif;

    /**
     * Reads the BA_NOTIF of @p length bytes at @p payload into @p n, its queues' progress kept up to IWX_AGG_TIDS of
     * them. false when it is too short for its counts, of another station than @p sta_id, or tells no queue.
     */
    bool iwx_parse_compressed_ba(const void *payload, size_t length, uint8_t sta_id, iwx_ba_notif *n);

    /**
     * The frames of the TX response of @p length bytes at @p payload in @p frames, 1 for a frame sent alone and more
     * for an A-MPDU, and the index of its queue its frames are done up to, not included, in @p ssn: on these devices
     * the scheduler's SSN counts the ring's slots, not sequence numbers. false when it is too short.
     */
    bool iwx_tx_resp_ssn(const void *payload, size_t length, unsigned *frames, uint32_t *ssn);

    /**
     * The slots of a ring of @p ring_size, whose hardware index wraps at @p hw_size, done from @p tail and
     * @p tail_hw up to the hardware index @p to, not included, both moved there: how many. 0 when @p to is beyond
     * the @p queued slots there are, as an index of a queue started again.
     */
    unsigned iwx_ring_advance(unsigned *tail, unsigned *tail_hw, unsigned to, unsigned queued, unsigned ring_size,
                              unsigned hw_size);

/// Block Ack sessions of A-MPDUs received (D342), as iwx_sta_rx_agg() sets them up.
#define IWX_NO_BAID    0xFF  ///< A TID without a session.
#define IWX_BAR_LENGTH 20    ///< A Block Ack Request, without its FCS.
#define IWX_BA_TIDS    8     ///< The TIDs sessions are kept for, the layer's.

    /**
     * The command that starts, @p start, or ends the Block Ack session of the access point's station for @p tid, from
     * sequence number @p ssn with a window of @p window frames, in @p c: RX_BAID_ALLOCATION_CONFIG of version
     * @p baid_version on a firmware of BAID_ML_SUPPORT, @p baid_cmd, as iwx_sta_rx_agg_baid_cfg_cmd() sends it, else
     * ADD_STA as iwx_sta_rx_agg_sta_cmd(); an end names the session's @p baid for version 1.
     */
    void iwx_build_rx_ba(iwx_command *c, bool baid_cmd, int baid_version, bool start, uint8_t tid, uint16_t ssn,
                         uint16_t window, uint8_t baid);

    /**
     * The commands that end every Block Ack session the station has, by the BAID of each TID in @p baid, put in
     * @p ends with their TIDs in @p tids, in the TIDs' order: how many. Sent before the station goes, as
     * iwx_run_stop() ends them before iwx_rm_sta(): the AX210's firmware asserts at a REMOVE_STA of a station that
     * still has its BAIDs.
     */
    unsigned iwx_rx_ba_ends(const uint8_t baid[IWX_BA_TIDS], bool baid_cmd, int baid_version,
                            iwx_command ends[IWX_BA_TIDS], uint8_t tids[IWX_BA_TIDS]);

    /** The BAID the firmware gave a session started, by the answer's @p status: -1 when it gave none. */
    int iwx_rx_ba_baid(bool baid_cmd, uint32_t status);

    /**
     * A BAR_FRAME_RELEASE notification of @p length bytes at @p payload: the firmware took the access point's Block
     * Ack Request of station @p sta's TID @p tid, of session @p baid, which moves its window to @p nssn. False when it
     * is too short.
     */
    bool iwx_parse_bar_release(const void *payload, size_t length, unsigned *sta, unsigned *tid, unsigned *baid,
                               uint16_t *nssn);

    /**
     * The compressed Block Ack Request (IEEE 802.11-2020 9.3.1.7) of the access point @p bssid to the station @p own
     * for @p tid, from sequence number @p ssn, in @p frame, IWX_BAR_LENGTH bytes: what the firmware took, given to
     * the layer, whose window it moves, as DOS64_WIFI_DEVICE_AMPDU_RX asks.
     */
    void iwx_build_bar(uint8_t *frame, const uint8_t own[6], const uint8_t bssid[6], unsigned tid, uint16_t ssn);

#define IWX_NOTIFY_WIDTH_LENGTH 27  ///< A Notify Channel Width frame.

    /**
     * The Notify Channel Width frame (IEEE 802.11-2020 9.6.11.2) of the station @p address to its access point
     * @p bssid, in @p frame, IWX_NOTIFY_WIDTH_LENGTH bytes: it receives on 20 MHz alone, or, @p wide, on any width its
     * HT capabilities told. Sent when the firmware refused the wider PHY context after the association request told
     * of 40 MHz, so that the access point sends on the primary channel. Its length.
     */
    size_t iwx_build_notify_width(uint8_t *frame, const uint8_t address[6], const uint8_t bssid[6], bool wide);

    /**
     * Takes what a beacon or a probe response of @p length bytes tells into @p bss, its BSSID too: false for another
     * frame. @p rx_time is the device's time of its reception.
     */
    bool iwx_parse_beacon(const uint8_t *frame, size_t length, uint32_t rx_time, iwx_bss *bss);

    /**
     * Reads an (re)association response of @p length bytes: false for another frame. Its status in @p status, and
     * when it is 0, its association ID and rates into @p bss.
     */
    bool iwx_parse_assoc_response(const uint8_t *frame, size_t length, uint16_t *status, iwx_bss *bss);

    /**
     * The MAC context of a station of the network of @p bss, on @p channel, as iwx_mac_ctxt_cmd() makes it: associated
     * when @p assoc, with the AID and the beacon timing of @p bss; the network's EDCA parameters and
     * IWX_MAC_QOS_FLG_UPDATE_EDCA for a QoS one, the HT protection of its HT operation and IWX_MAC_QOS_FLG_TGN for an
     * 802.11n one.
     */
    void iwx_build_station_mac(iwx_command *c, uint32_t action, const uint8_t address[6], const iwx_bss *bss,
                               unsigned mhz, bool assoc);

    /** The ack rates of iwx_ack_rates(): the basic rates of @p bss, and the mandatory ones below them, on @p mhz. */
    void iwx_ack_rates(const iwx_bss *bss, unsigned mhz, uint32_t *cck, uint32_t *ofdm);

    /**
     * The access point's station, IWX_STATION_ID, iwx_add_sta_cmd(): added, or modified; of an HT node when @p bss is
     * an 802.11n network's and @p caps has 802.11n: its largest A-MPDU and MPDU density, MIMO2 when both have two
     * streams; of an HE node at 6 GHz, MIMO2 by its HE-MCS map; the channel's width, FAT_EN, of the connection's.
     * @p bss and @p caps may be NULL, for a non-HT node.
     */
    void iwx_build_ap_station(iwx_command *c, const uint8_t bssid[6], bool update, const iwx_bss *bss,
                              const iwx_ht_caps *caps);

    /** iwx_rm_sta_cmd() of station @p sta_id. */
    void iwx_build_remove_station(iwx_command *c, uint8_t sta_id);

    /** iwx_drain_sta(): station @p sta_id's frames drained, or no longer. */
    void iwx_build_drain(iwx_command *c, uint8_t sta_id, bool drain);

    /** iwx_flush_sta_tids(): the frames queued for station @p sta_id's TIDs @p tids dropped. */
    void iwx_build_flush(iwx_command *c, uint8_t sta_id, uint16_t tids);

    /** iwx_disable_txq(): the queue of station @p sta_id and TID @p tid taken away. */
    bool iwx_build_queue_remove(iwx_command *c, int cmd_version, uint8_t sta_id, uint8_t tid);

    /** iwx_schedule_session_protection() and iwx_unprotect_session(): the firmware kept on the channel. */
    void iwx_build_session_protection(iwx_command *c, uint32_t action, uint32_t duration_tu);

    /** The device's 802.11ac, as iwx_attach() and iwx_setup_vht_rates() set net80211's up. */
    typedef struct
    {
        bool     vht;           ///< The NVM's SKU enables 802.11ac.
        uint32_t capabilities;  ///< VHT Capabilities Information.
        uint16_t mcs;           ///< The VHT-MCS received and sent, two bits a number of streams.
    } iwx_vht_caps;

    /**
     * The device's 802.11ac of its NVM and antennas, as iwx_setup_vht_rates(): MPDUs of 3895 bytes, A-MPDUs of 1 MiB,
     * short GI at 80 MHz, RX STBC of one stream, TX STBC with two sending antennas, the antenna pattern bits of one
     * antenna, VHT-MCS 0 to 9 of one stream, of two with MIMO. Without iwx's 160 MHz, which the 802.11 layer does not
     * use at 5 GHz: an access point would otherwise send it 160 MHz frames. @p caps all 0 without it.
     */
    bool iwx_vht_capabilities(const iwx_nvm *nvm, const iwx_ht_caps *ht, uint8_t valid_tx_ant, iwx_vht_caps *caps);

    /** The device's 802.11ax: the HE capabilities it declares, as the HE Capabilities element carries them. */
    typedef struct
    {
        bool     he;         ///< The NVM's SKU enables 802.11ax.
        bool     mimo;       ///< Two streams.
        uint8_t  mac[6];     ///< HE MAC Capabilities Information.
        uint8_t  phy[11];    ///< HE PHY Capabilities Information.
        uint16_t mcs[6];     ///< RX and TX HE-MCS maps up to 80 MHz, at 160 MHz, at 80+80 MHz.
        uint16_t band_6ghz;  ///< HE 6 GHz Band Capabilities Information: 0 without 6 GHz.
    } iwx_he_caps;

    /**
     * The device's 802.11ax of its NVM, its antennas and its channels: 40 MHz at 2.4 GHz, 40 and 80 MHz at 5 and 6
     * GHz, and 160 MHz when one of its channels allows it; LDPC, the 0.8 us guard interval with 1x HE-LTF, RX STBC, TX
     * STBC with two sending antennas, 16 us of nominal packet padding as no PPE thresholds are given; HE-MCS 0 to 11
     * of one stream, or two with MIMO; and at 6 GHz the 802.11n's A-MPDU parameters, 3895-byte MPDUs and SM power save
     * off. @p caps all 0 without it: whether it has it.
     */
    bool iwx_he_capabilities(const iwx_nvm *nvm, const iwx_ht_caps *ht, uint8_t valid_tx_ant, bool uhb,
                             const iwx_channel *channels, unsigned count, iwx_he_caps *caps);

    /** The HE-MCS bitmap, MCS 0 to 7, 9 or 11 from bit 0, that both HE-MCS maps give for @p nss streams: 0 for none. */
    uint16_t iwx_he_mcs_bitmap(uint16_t a, uint16_t b, unsigned nss);

    /**
     * TLC_MNG_CONFIG of iwx_rs_init_v3() and iwx_rs_init_v4() for the access point's station, with the rates of
     * @p bss: of an HE node when it is an 802.11ax network's and @p he, which may be NULL, has 802.11ax, the HE-MCS
     * both have of each number of streams by width, LDPC and STBC when both take them; else of a VHT node when it is an
     * 802.11ac network's and @p vht, which may be NULL, has 802.11ac, as iwx_rs_vht_rates(); else of an HT node when it
     * is an 802.11n network's and @p caps, which may be NULL, has 802.11n: the MCS both have of one stream, and of two
     * with MIMO, short GI at 20 and 40 MHz when both have it, STBC when the device sends it and the access point
     * receives it; the width of @p bss. False for a version iwx does not know, or no rate.
     */
    bool iwx_build_tlc(iwx_command *c, int cmd_version, const iwx_bss *bss, const iwx_ht_caps *caps,
                       const iwx_vht_caps *vht, const iwx_he_caps *he);

    /**
     * STA_HE_CTXT_CMD of the access point's station, of version @p cmd_version, 1 or 2 (or unknown, as 1), for an HE
     * node: its BSS color, or color disabled; the HE Operation's default PE duration and TXOP duration RTS threshold;
     * the packet extension its nominal packet padding asks for, 16 us for all when it gives PPE thresholds, which the
     * layer does not keep; no +HTC, fragmentation, multiple BSSID nor random access; multi-TID aggregation not
     * supported; and, without the MU EDCA Parameter Set element the layer does not read, the network's EDCA parameters
     * in trig_based_txf, IWX_STA_CTXT_HE_MU_EDCA_CW clear. False for another version or a node that is not HE.
     */
    bool iwx_build_he_sta(iwx_command *c, int cmd_version, const iwx_bss *bss);

    /** MCC_UPDATE of country @p alpha2, as iwx_send_update_mcc_cmd() sends "ZZ", from source @p source. */
    void iwx_build_mcc(iwx_command *c, const char alpha2[2], uint8_t source);

    /// The firmware's own scan (D345): SCAN_REQ_UMAC of versions 14 to 17, as iwx_umac_scan_v14() and
    /// iwx_umac_scan_v17() send it, and its 6 GHz scan.

#define IWX_SCAN_AP_SHORT_SSID 0x01  ///< iwx_scan_ap's flags: its short SSID is known.

    /** A 6 GHz access point another named in its Reduced Neighbor Report, which a scan of 6 GHz probes for. */
    typedef struct
    {
        uint8_t  bssid[6];
        uint16_t mhz;
        uint32_t short_ssid;
        uint8_t  flags;  ///< IWX_SCAN_AP_*.
    } iwx_scan_ap;

    /** What a scan goes through, and what the device's probe requests say. */
    typedef struct
    {
        const uint16_t    *mhz;  ///< The channels, by frequency: 2.4 and 5 GHz's, or 6 GHz's alone.
        unsigned           count;
        unsigned           max_channels;  ///< What the firmware takes, its TLV's.
        const uint8_t     *ssid;          ///< The network looked for, probed for by name; NULL for any.
        uint8_t            ssid_length;
        const iwx_scan_ap *aps;  ///< At 6 GHz, the access points reported there.
        unsigned           ap_count;
        bool passive_6ghz;  ///< Of 2.4 and 5 GHz: the firmware listens on 6 GHz's 15 preferred scanning channels too.
        bool hidden_6ghz;   ///< The firmware probes for a 6 GHz network by its SSID too, not by its short SSID alone.
        bool ds_param;      ///< The firmware writes the channel in a DS Parameter Set element of the probe requests.
        const uint8_t      *mac;
        const iwx_ht_caps  *ht;
        const iwx_vht_caps *vht;
        const iwx_he_caps  *he;
    } iwx_scan_params;

    /**
     * Builds SCAN_REQ_UMAC of version @p cmd_version, 14 to 17, in @p cmd: the scan of @p p's channels once, with the
     * adaptive dwell, every beacon and probe response passed up, and the iteration's end notified, as
     * iwx_umac_scan_v14() and v17() ask; actively, probe requests to any network, and by name to @p p's. Of 2.4 and 5
     * GHz, with the firmware's passive scan of 6 GHz's preferred scanning channels when @p p asks for it, as iwlwifi
     * adds them when no 6 GHz channel is enabled. Of 6 GHz, as iwlwifi's 6 GHz scan: the reported access points' BSSIDs
     * and short SSIDs probed for on their channels, the preferred scanning channels probed and listened to, the others
     * left out. The channels the firmware does not take beyond max_channels are left out too. Its length, or 0 for
     * another version.
     */
    size_t iwx_build_scan(struct iwx_scan_req_umac_v17 *cmd, int cmd_version, const iwx_scan_params *p,
                          unsigned *channels);

    /** Whether @p mhz is one of 6 GHz's 15 preferred scanning channels, 5, 21, 37 to 229. */
    bool iwx_psc(unsigned mhz);

    /** The short SSID of an SSID, IEEE 802.11-2020 9.4.2.170.3: the CRC-32 of its bytes. */
    uint32_t iwx_short_ssid(const uint8_t *ssid, size_t length);

    /** iwx_allow_mcast(): every group frame of the network of @p bssid passed up. */
    void iwx_build_mcast_filter(iwx_command *c, const uint8_t bssid[6]);

    /** iwx_set_pslevel() at level 0: the device's power command, and the MAC's with its keep-alive period. */
    void iwx_build_power(iwx_command *device, iwx_command *mac, const iwx_bss *bss);

    /**
     * iwx_sf_config(): the smart FIFO in @p state, IWX_SF_*, of a network joined when @p joined, with the watermark of
     * @p streams, 0 for a legacy network, 1 for an HT one of one stream, 2 of two.
     */
    void iwx_build_sf(iwx_command *c, uint32_t state, bool joined, unsigned streams);

    /** The length of an 802.11 header: 24 bytes, and the fourth address, QoS and HT control when it has them. */
    size_t iwx_header_length(const uint8_t *frame);

    /// CCMP in the firmware (iwx_add_sta_key(), iwx_delete_key(), iwx_tx(), iwx_rx_hwdecrypt(), iwx_ccmp_decap()).

#define IWX_CCMP_HEADER 8  ///< The CCMP header, after the MAC header: the packet number and the key ID.
#define IWX_CCMP_MIC    8  ///< And its MIC, after the data.

    /**
     * The keys the 802.11 layer was told the firmware took, with set_key (D298, D313): the firmware encrypts and
     * decrypts the data frames of those, and the layer those of the others.
     */
    typedef struct
    {
        bool    pairwise;        ///< The pairwise key,
        uint8_t pairwise_index;  ///< of this key ID.
        bool    group[4];        ///< The group keys, by key ID.
    } iwx_keys;

    /**
     * The command that gives the firmware a CCMP key of station @p sta_id, or with @p remove takes it out, as
     * iwx_add_sta_key() and iwx_delete_key() choose it of SEC_KEY_CMD's version in the firmware, @p sec_key_version:
     * SEC_KEY_CMD, iwx_mld_set_sta_key_cmd(), when it has one, which the microcode of API 77 does, and ADD_STA_KEY,
     * iwx_add_sta_key_cmd(), when it has none. The pairwise key, or with @p group the group key, of key ID @p index;
     * @p key is its 16 bytes, or NULL for none, as a key taken out. The firmware counts the packet numbers of what it
     * sends from 0. With @p mfp, a pairwise key of a connection that protects its management frames, the management
     * frame protection flag, as iwlwifi gives it for such a station: the firmware then protects its own management
     * frames, its Block Ack sessions' requests among them; the layer's stay the layer's (D298, D355).
     */
    void iwx_build_key(iwx_command *c, int sec_key_version, uint8_t sta_id, bool group, uint8_t index,
                       const uint8_t *key, bool mfp, bool remove);

    /**
     * Whether the association or reassociation request of @p length bytes at @p frame asks for protected management
     * frames: its RSN element's capabilities with MFPC, which the 802.11 layer gives only when the connection protects
     * them (D355).
     */
    bool iwx_assoc_mfp(const uint8_t *frame, size_t length);

    /** Whether the firmware of SEC_KEY_CMD version @p sec_key_version takes keys with it, and not with ADD_STA_KEY. */
    bool iwx_has_sec_key(int sec_key_version);

    /**
     * What the firmware does of a frame to send, of @p length bytes, as the layer gives it to a device with its key,
     * with its CCMP header and without its MIC: IWX_CCMP_HEADER when the firmware encrypts it, a protected data frame
     * to the access point of the pairwise key in @p keys, which goes without that header, the firmware writing its
     * own with its packet number, as iwx_tx(); 0 for every other, sent as it is.
     */
    size_t iwx_tx_crypto(const uint8_t *frame, size_t length, const iwx_keys *keys);

    /// Notifications (iwx_rx_pkt(), iwx_rx_mpdu_mq()).

    /** Whether a packet in a receive buffer is one, iwx_rx_pkt_valid(). */
    bool iwx_packet_valid(const struct iwx_rx_packet *packet);

    /** A packet's command code, its group in the high byte, as iwx_rx_pkt() makes it. */
    uint32_t iwx_packet_code(const struct iwx_rx_packet *packet);

#define IWX_BAND_UNKNOWN 0xFF  ///< iwx_rx_frame's band: the descriptor does not tell it.

    /** An 802.11 frame received: where it starts in the buffer, and what the device told of it. */
    typedef struct
    {
        const uint8_t *frame;
        uint32_t       length;
        int            signal;  ///< dBm.
        uint8_t        channel;
        uint8_t  band;  ///< Its band, IWX_PHY_BAND_*, as the AX210's descriptor tells it; IWX_BAND_UNKNOWN before.
        uint32_t rate_n_flags;
        uint32_t status;      ///< IWX_RX_MPDU_RES_STATUS_*: the CRC, the decryption.
        uint32_t rx_time;     ///< The device's time, in microseconds, at which it began.
        uint8_t  mac_flags1;  ///< IWX_RX_MPDU_MFLG1_*: the MIC and CRC's length the firmware tells.
        uint8_t  mac_flags2;  ///< IWX_RX_MPDU_MFLG2_*: a subframe of an A-MSDU the firmware took apart.
        uint8_t  amsdu_info;  ///< IWX_RX_MPDU_AMSDU_*: that subframe's index, and whether it is the last.
    } iwx_rx_frame;

    /**
     * Takes the frame out of an RX_MPDU notification's payload, @p length bytes, as iwx_rx_mpdu_mq(): false when it is
     * dropped, for its CRC, an overrun or its length. A header padded by the device is moved up, in @p payload.
     */
    bool iwx_parse_mpdu(uint8_t *payload, size_t length, bool gen3, iwx_rx_frame *frame);

/// What becomes of a frame received, by the keys the firmware has: iwx_rx_hwdecrypt()'s checks, for D298's contract.
#define IWX_RX_AS_IS         0  ///< Not the firmware's to decrypt, and not decrypted: handed on as it came.
#define IWX_RX_DECRYPTED     1  ///< A data frame of a key in the firmware, decrypted, its MIC right: handed on.
#define IWX_RX_NOT_DECRYPTED 2  ///< A data frame of a key in the firmware that it did not decrypt: dropped.
#define IWX_RX_BAD_MIC       3  ///< One whose MIC the firmware found wrong: dropped.
#define IWX_RX_UNEXPECTED    4  ///< A data frame decrypted with a key the layer does not know it has: dropped.
#define IWX_RX_OTHER_KEY     5  ///< A frame to the station of another key ID than the pairwise key's: dropped.
#define IWX_RX_MGMT_DECRYPTED \
    6  ///< A management frame of the pairwise key the firmware decrypted, its MIC right: handed on, without its
       ///< MIC, as DOS64_WIFI_DEVICE_MGMT_DECRYPT says (D342).

    /**
     * What becomes of frame @p f, IWX_RX_*, by the RX_MPDU status, as iwx_rx_hwdecrypt() reads it, and the keys the
     * layer was told the firmware has, @p keys, of the access point @p bssid: a protected data frame it sent, of one
     * of those, must come decrypted by CCMP with its MIC right, and one of any other key, every management frame and
     * every frame of another sender, as it came.
     */
    int iwx_rx_crypto(const iwx_rx_frame *f, const iwx_keys *keys, const uint8_t bssid[6]);

    /**
     * The length of the MSDU that starts at @p msdu, @p size bytes with whatever follows it, when its LLC/SNAP header
     * and its protocol tell it: IPv4's and IPv6's lengths, ARP's, EAPOL's. 0 for another protocol.
     */
    size_t iwx_msdu_length(const uint8_t *msdu, size_t size);

    /**
     * The bytes of MIC the firmware left after a frame it decrypted, whose data starts at @p msdu, @p size bytes: 8
     * when the MSDU's own length is known and exactly 8 bytes follow it, 0 otherwise. iwx_ccmp_decap() leaves the MIC
     * some firmware versions keep; D298's contract takes it off, which this does when it is sure of it.
     */
    size_t iwx_mic_left(const uint8_t *msdu, size_t size);

    /**
     * The bytes of MIC the firmware left after management frame @p f it decrypted, by what its descriptor tells: 8, or
     * 0. Unlike a data frame's, a management frame's MIC stays, and the descriptor says so (D342).
     */
    size_t iwx_mgmt_mic_left(const iwx_rx_frame *f);

/// What the firmware gives after the headers of a frame it took out of an A-MSDU.
#define IWX_SUBFRAME_MSDU    0  ///< The MSDU, from LLC/SNAP: what iwx_rx_mpdu_mq() takes it for.
#define IWX_SUBFRAME_WHOLE   1  ///< The A-MSDU's subframe as it was, with its destination, source and length.
#define IWX_SUBFRAME_UNKNOWN 2  ///< Neither: no LLC/SNAP header where either has it.

    /**
     * Which of those the @p size bytes at @p body are, IWX_SUBFRAME_*, by where the LLC/SNAP header is. iwx takes the
     * MSDU for granted; no card was at hand to see it (D313), and one byte tells.
     */
    int iwx_subframe_shape(const uint8_t *body, size_t size);

#define IWX_AMSDU_ROOM 3891  ///< The longest frame the 802.11 layer takes.

    /**
     * An A-MSDU put together again. The firmware takes apart an A-MSDU it decrypted, and gives each MSDU as a frame of
     * the same header and the same packet number (iwx_rx_mpdu_mq(), IWX_RX_MPDU_MFLG2_AMSDU), which iwx lets through
     * net80211's replay check with IEEE80211_RXI_HWDEC_SAME_PN; the 802.11 layer's check takes a packet number once,
     * so the driver hands it the A-MSDU whole, as a device that leaves it whole would.
     */
    typedef struct
    {
        uint8_t  frame[IWX_AMSDU_ROOM];
        size_t   length;     ///< Of what is in frame: 0 for none.
        size_t   body;       ///< Where its subframes start, after the MAC and CCMP headers.
        unsigned subframes;  ///< Those in it,
        unsigned whole;      ///< and of them, those that came with their subframe header.
        int      signal;     ///< The first one's signal,
        uint8_t  channel;    ///< channel
        uint8_t  band;       ///< and band.
    } iwx_amsdu;

    /**
     * Whether frame @p frame of @p length bytes, a subframe the firmware took out of an A-MSDU, is of the A-MSDU in
     * @p a: from the same sender, of the same TID, sequence number and packet number.
     */
    bool iwx_amsdu_continues(const iwx_amsdu *a, const uint8_t *frame, size_t length);

    /**
     * Adds such a subframe, a protected QoS data frame of three addresses with its CCMP header, without the last
     * @p trim bytes, to @p a, which it starts when empty, with the frame's header, the A-MSDU Present bit set: the
     * subframe's header is the frame's destination and source, addresses 1 and 3, and its length, or its own when the
     * firmware left it (IWX_SUBFRAME_WHOLE). False when it is not such a frame, or has no room: nothing is changed
     * then.
     */
    bool iwx_amsdu_add(iwx_amsdu *a, const uint8_t *frame, size_t length, size_t trim);

    /** What an ALIVE notification tells, of each version iwx knows. */
    typedef struct
    {
        bool     ok;
        int      version;
        uint32_t lmac_error_table, umac_error_table;
        uint32_t sku_id[3];
    } iwx_alive;

    bool iwx_parse_alive(const void *payload, size_t length, int version, iwx_alive *alive);

    /** A rate the firmware tells, as iwx_rs_update() reads it, and its speed. */
    typedef struct
    {
        uint32_t kbps;      ///< 0 for one IWX.SYS does not know: VHT's.
        uint8_t  mcs;       ///< 802.11n's MCS, the HE-MCS with he, or 0xFF for a legacy rate.
        bool     short_gi;  ///< Of the short guard interval, 802.11n's.
        bool     wide;      ///< Of a 40 MHz channel or wider.
        bool     vht;       ///< A VHT rate, of nss streams.
        bool     he;        ///< An HE rate:
        uint8_t  nss;       ///< its streams,
        uint8_t  gi;        ///< its guard interval, 0 for 0.8 us, 1 for 1.6, 2 for 3.2,
        uint8_t  ltf;       ///< its HE-LTF, 1, 2 or 4 times,
        uint16_t width;     ///< and its channel's width, in MHz, as of every rate.
    } iwx_rate;

    /** Reads a rate_n_flags, of its second version when @p v2, the TLC notification's from its third. */
    void iwx_rate_info(uint32_t rate_n_flags, bool v2, iwx_rate *rate);

    /** The name of a firmware error, iwx_desc_lookup(). */
    const char *iwx_error_name(uint32_t error_id);

#ifdef __cplusplus
}
#endif

#endif  // IWX_IWX_H
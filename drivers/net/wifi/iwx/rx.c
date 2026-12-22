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
 * @file rx.c
 * @brief IWX.SYS: the packets the firmware writes in a receive buffer, the frames received and the ALIVE
 * notification.
 *
 * Ported from OpenBSD's if_iwx.c 1.230: iwx_rx_pkt_valid(), the command code iwx_rx_pkt() makes of a packet's header,
 * iwx_rx_mpdu_mq() up to the frame handed on, without the reordering of block acknowledgements and the duplicate
 * detection, iwx_rxmq_get_signal_strength(), the ALIVE case of iwx_rx_pkt(), and iwx_rx_hwdecrypt()'s reading of the
 * RX_MPDU status for the frames of a key in the firmware (D313): which were decrypted, and which are dropped for D298's
 * contract. iwx_ccmp_decap()'s replay check is the 802.11 layer's; where iwx lets the subframes of an A-MSDU the
 * firmware took apart through it with the same packet number, the A-MSDU is put together again here for the layer,
 * and the MIC some firmware leaves is taken off when the MSDU's own length shows it.
 *
 * The 802.11 layer does the joining, and tells the driver only the BSSID: what the firmware must know of the access
 * point, which net80211 keeps in its node for iwx (the beacon interval, the DTIM, the rates, the association ID), is
 * read here from the access point's beacons, probe responses and association response as they go by, written from
 * IEEE 802.11-2020 (9.3.3.2, 9.3.3.6, 9.3.3.10, 9.4.2.3, 9.4.2.5, 9.4.2.6, 9.4.2.12, 9.4.2.13). The rate the firmware's
 * rate scaling tells is read as iwx_rs_update() reads it, its speed from 802.11n's MCS (IEEE 802.11-2020, 19.5).
 */

#include <string.h>

#include "iwx.h"

bool iwx_packet_valid(const struct iwx_rx_packet *packet)
{
    int qid  = packet->hdr.qid & ~0x80;
    int idx  = packet->hdr.idx;
    int code = IWX_WIDE_ID(packet->hdr.flags, packet->hdr.code);

    return !(qid == 0 && idx == 0 && code == 0) && packet->len_n_flags != IWX_FH_RSCSR_FRAME_INVALID;
}

uint32_t iwx_packet_code(const struct iwx_rx_packet *packet)
{ return (uint32_t)IWX_WIDE_ID(packet->hdr.flags, packet->hdr.code); }

size_t iwx_header_length(const uint8_t *frame)
{
    unsigned type    = (frame[0] >> 2) & 3;
    unsigned subtype = frame[0] >> 4;

    if(type == 1)
    {
        // Control frames: CTS and ACK have one address, the others two.
        if(subtype == 0xC || subtype == 0xD) return 10;

        return 16;
    }

    size_t length = 24;

    if(type == 2)
    {
        if((frame[1] & 3) == 3) length += 6;

        if(subtype & 8)
        {
            length += 2;

            // HT control, with the order bit.
            if(frame[1] & 0x80) length += 4;
        }
    }
    else if(frame[1] & 0x80)
        length += 4;

    return length;
}

bool iwx_parse_mpdu(uint8_t *payload, size_t maxlen, bool gen3, iwx_rx_frame *f)
{
    size_t desc_size = gen3 ? sizeof(struct iwx_rx_mpdu_desc) : IWX_RX_DESC_SIZE_V1;

    if(maxlen < desc_size) return false;

    struct iwx_rx_mpdu_desc desc;

    memset(&desc, 0, sizeof(desc));
    memcpy(&desc, payload, desc_size);

    if(!(desc.status & IWX_RX_MPDU_RES_STATUS_CRC_OK) || !(desc.status & IWX_RX_MPDU_RES_STATUS_OVERRUN_OK))
        return false;

    uint32_t len = desc.mpdu_len;

    // As in monitor mode: control frames too, the shortest of them a CTS.
    if(len < 10 || len > maxlen - desc_size) return false;

    uint8_t *frame = payload + desc_size;

    // The device puts two bytes after a header whose length is not a multiple of 4: the header goes up to them.
    if(desc.mac_flags2 & IWX_RX_MPDU_MFLG2_PAD)
    {
        size_t hdrlen = iwx_header_length(frame);

        if((desc.status & IWX_RX_MPDU_RES_STATUS_SEC_ENC_MSK) == IWX_RX_MPDU_RES_STATUS_SEC_CCM_ENC) hdrlen += 8;

        if(len < hdrlen + 2) return false;

        memmove(frame + 2, frame, hdrlen);
        frame += 2;
        len -= 2;
    }

    int energy_a, energy_b;

    if(gen3)
    {
        energy_a   = desc.v3.energy_a;
        energy_b   = desc.v3.energy_b;
        f->channel = desc.v3.channel;
        f->band =
            (uint8_t)((desc.mac_phy_idx & IWX_RX_MPDU_MAC_PHY_BAND_BAND_MASK) >> IWX_RX_MPDU_MAC_PHY_BAND_BAND_SHIFT);
        f->rate_n_flags = desc.v3.rate_n_flags;
        f->rx_time      = desc.v3.gp2_on_air_rise;
    }
    else
    {
        energy_a        = desc.v1.energy_a;
        energy_b        = desc.v1.energy_b;
        f->channel      = desc.v1.channel;
        f->band         = IWX_BAND_UNKNOWN;
        f->rate_n_flags = desc.v1.rate_n_flags;
        f->rx_time      = desc.v1.gp2_on_air_rise;
    }

    // iwx_rxmq_get_signal_strength(): the stronger chain, in dBm.
    energy_a      = energy_a ? -energy_a : -256;
    energy_b      = energy_b ? -energy_b : -256;
    f->signal     = energy_a > energy_b ? energy_a : energy_b;
    f->frame      = frame;
    f->length     = len;
    f->status     = desc.status;
    f->mac_flags1 = desc.mac_flags1;
    f->mac_flags2 = desc.mac_flags2;
    f->amsdu_info = desc.amsdu_info;
    return true;
}

int iwx_rx_crypto(const iwx_rx_frame *f, const iwx_keys *keys, const uint8_t bssid[6])
{
    const uint8_t *p = f->frame;

    if(f->length < 24 || !(p[1] & 0x40)) return IWX_RX_AS_IS;

    unsigned type = (p[0] >> 2) & 3;

    // iwx_rx_hwdecrypt(): decrypted when the security is CCM's and the decryption was done; its MIC right or not.
    bool ccm  = (f->status & IWX_RX_MPDU_RES_STATUS_SEC_ENC_MSK) == IWX_RX_MPDU_RES_STATUS_SEC_CCM_ENC;
    bool done = ccm && (f->status & IWX_RX_MPDU_RES_STATUS_DEC_DONE);

    // Another network's frames, which the filter may let through, are of no key of the firmware's.
    if(memcmp(p + 10, bssid, 6) != 0) return done ? IWX_RX_UNEXPECTED : IWX_RX_AS_IS;

    // A management frame to the station, of the pairwise key the firmware has: decrypted as its data frames, whatever
    // the key's flags, and handed on so, as DOS64_WIFI_DEVICE_MGMT_DECRYPT tells the layer (D342); one it did not
    // decrypt is dropped, the layer taking what it is handed for decrypted.
    if(type == 0)
    {
        if(!keys->pairwise || (p[4] & 1)) return done ? IWX_RX_UNEXPECTED : IWX_RX_AS_IS;

        if(!done) return IWX_RX_NOT_DECRYPTED;

        return f->status & IWX_RX_MPDU_RES_STATUS_MIC_OK ? IWX_RX_MGMT_DECRYPTED : IWX_RX_BAD_MIC;
    }

    if(type != 2) return IWX_RX_AS_IS;

    size_t header = iwx_header_length(p);

    // Too short for a CCMP header, or without its Extended IV: the layer drops it.
    if(f->length < header + IWX_CCMP_HEADER || !(p[header + 3] & 0x20)) return done ? IWX_RX_UNEXPECTED : IWX_RX_AS_IS;

    unsigned index = p[header + 3] >> 6;
    bool     group = p[4] & 1;

    // The layer takes a frame to the station as the pairwise key's, whatever its key ID: a group key's must not pass.
    if(!group && keys->pairwise && index != keys->pairwise_index) return IWX_RX_OTHER_KEY;

    if(!(group ? keys->group[index] : keys->pairwise)) return done ? IWX_RX_UNEXPECTED : IWX_RX_AS_IS;

    if(!done) return IWX_RX_NOT_DECRYPTED;

    return f->status & IWX_RX_MPDU_RES_STATUS_MIC_OK ? IWX_RX_DECRYPTED : IWX_RX_BAD_MIC;
}

size_t iwx_mgmt_mic_left(const iwx_rx_frame *f)
{
    // The bytes of MIC and CRC the descriptor tells, in 2-byte words: 8 for the MIC the firmware leaves after a
    // management frame's body, 0 after a data frame's, the CRC being gone. A frame too short to hold it keeps it.
    size_t told = (size_t)((f->mac_flags1 & IWX_RX_MPDU_MFLG1_MIC_CRC_LEN_MASK) >> IWX_RX_MPDU_MFLG1_MIC_CRC_LEN_SHIFT);

    return told >= IWX_CCMP_MIC && f->length >= 24 + IWX_CCMP_HEADER + IWX_CCMP_MIC ? IWX_CCMP_MIC : 0;
}

/** Whether an MSDU starts at @p msdu: RFC 1042's LLC/SNAP header, or 802.1H's bridge tunnel. */
static bool is_snap(const uint8_t *msdu, size_t size)
{
    return size >= 8 && msdu[0] == 0xAA && msdu[1] == 0xAA && msdu[2] == 0x03 && msdu[3] == 0 && msdu[4] == 0 &&
           (msdu[5] == 0 || msdu[5] == 0xF8);
}

int iwx_subframe_shape(const uint8_t *body, size_t size)
{
    if(is_snap(body, size)) return IWX_SUBFRAME_MSDU;

    // An A-MSDU subframe header, destination, source and length, then the MSDU of that length.
    if(size >= 14 + 8 && is_snap(body + 14, size - 14))
    {
        size_t n = (size_t)body[12] << 8 | body[13];

        if(n >= 8 && n <= size - 14) return IWX_SUBFRAME_WHOLE;
    }

    return IWX_SUBFRAME_UNKNOWN;
}

size_t iwx_msdu_length(const uint8_t *msdu, size_t size)
{
    static const uint8_t snap[6] = {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00};

    if(size < 8 || memcmp(msdu, snap, sizeof(snap)) != 0) return 0;

    const uint8_t *p     = msdu + 8;
    size_t         left  = size - 8;
    unsigned       proto = (unsigned)msdu[6] << 8 | msdu[7];

    switch(proto)
    {
        case 0x0800:  // IPv4: its total length.
            if(left < 20 || (p[0] >> 4) != 4) return 0;

            return 8 + ((size_t)p[2] << 8 | p[3]);
        case 0x86DD:  // IPv6: its header and its payload length.
            if(left < 40 || (p[0] >> 4) != 6) return 0;

            return 8 + 40 + ((size_t)p[4] << 8 | p[5]);
        case 0x0806:  // ARP: its header and its four addresses.
            if(left < 8) return 0;

            return 8 + 8 + 2 * ((size_t)p[4] + p[5]);
        case 0x888E:  // EAPOL: its header and its body length.
            if(left < 4) return 0;

            return 8 + 4 + ((size_t)p[2] << 8 | p[3]);
        default:
            return 0;
    }
}

size_t iwx_mic_left(const uint8_t *msdu, size_t size)
{
    size_t exact = iwx_msdu_length(msdu, size);

    return exact >= 8 + 4 && size == exact + IWX_CCMP_MIC ? IWX_CCMP_MIC : 0;
}

/** Whether @p frame is what the firmware gives of an A-MSDU it took apart: protected QoS data, of three addresses. */
static bool amsdu_subframe(const uint8_t *frame, size_t length)
{
    if(length < 26 + IWX_CCMP_HEADER) return false;

    // Data, of a QoS subtype with data; from the network or to it, but not both; protected.
    if(((frame[0] >> 2) & 3) != 2 || (frame[0] & 0xC0) != 0x80 || (frame[1] & 3) == 3 || !(frame[1] & 0x40))
        return false;

    return length >= iwx_header_length(frame) + IWX_CCMP_HEADER;
}

bool iwx_amsdu_continues(const iwx_amsdu *a, const uint8_t *frame, size_t length)
{
    if(!a->length || !amsdu_subframe(frame, length)) return false;

    size_t header = iwx_header_length(frame);

    // The sender, the sequence number, the TID, and the packet number with its key ID.
    return header + IWX_CCMP_HEADER == a->body && memcmp(frame + 10, a->frame + 10, 6) == 0 &&
           memcmp(frame + 22, a->frame + 22, 2) == 0 && (frame[24] & 0x0F) == (a->frame[24] & 0x0F) &&
           memcmp(frame + header, a->frame + header, IWX_CCMP_HEADER) == 0;
}

bool iwx_amsdu_add(iwx_amsdu *a, const uint8_t *frame, size_t length, size_t trim)
{
    if(!amsdu_subframe(frame, length)) return false;

    size_t header = iwx_header_length(frame);
    size_t body   = header + IWX_CCMP_HEADER;

    if(trim > length - body) return false;

    size_t         msdu = length - body - trim;
    const uint8_t *from = frame + body;

    // The subframe's destination and source: of a frame from the network, addresses 1 and 3; of one to it, 3 and 2.
    const uint8_t *da = frame[1] & 2 ? frame + 4 : frame + 16, *sa = frame[1] & 2 ? frame + 16 : frame + 10;

    // A firmware that left the subframe its own header gives them, and the MSDU's length, there.
    bool whole = iwx_subframe_shape(from, msdu) == IWX_SUBFRAME_WHOLE;

    if(whole)
    {
        da   = from;
        sa   = from + 6;
        msdu = (size_t)from[12] << 8 | from[13];
        from += 14;
    }

    // An A-MSDU's subframes are padded to 4 bytes, but for the last.
    size_t at = a->length ? (a->length - a->body + 3) / 4 * 4 + a->body : body;

    if(msdu > 0xFFFF || at + 14 + msdu > sizeof(a->frame)) return false;

    if(!a->length)
    {
        // The header of the A-MSDU: the frame's, its address 3 the BSSID an A-MSDU has there, which is the sender of a
        // frame from the network and the receiver of one to it, and A-MSDU Present in its QoS control.
        memcpy(a->frame, frame, body);
        memcpy(a->frame + 16, frame[1] & 2 ? frame + 10 : frame + 4, 6);
        a->frame[24] |= 0x80;
        a->body      = body;
        a->subframes = 0;
        a->whole     = 0;
    }
    else
        memset(a->frame + a->length, 0, at - a->length);

    // The subframe: destination, source, length, MSDU.
    uint8_t *sub = a->frame + at;

    memmove(sub, da, 6);
    memmove(sub + 6, sa, 6);
    sub[12] = (uint8_t)(msdu >> 8);
    sub[13] = (uint8_t)msdu;
    memmove(sub + 14, from, msdu);
    a->length = at + 14 + msdu;
    a->subframes++;

    if(whole) a->whole++;

    return true;
}

bool iwx_parse_alive(const void *payload, size_t length, int version, iwx_alive *alive)
{
    memset(alive, 0, sizeof(*alive));
    alive->version = version;

    // From version 5 the version tells the size; before, the size tells the version.
    if(version == 6 || version == 7)
    {
        struct iwx_alive_resp_v6 r;

        if(length != sizeof(r)) return false;

        memcpy(&r, payload, sizeof(r));
        alive->lmac_error_table = r.lmac_data[0].dbg_ptrs.error_event_table_ptr;
        alive->umac_error_table = r.umac_data.dbg_ptrs.error_info_addr;
        memcpy(alive->sku_id, r.sku_id.data, sizeof(alive->sku_id));
        alive->ok = r.status == IWX_ALIVE_STATUS_OK;
        return true;
    }

    if(version == 5)
    {
        struct iwx_alive_resp_v5 r;

        if(length != sizeof(r)) return false;

        memcpy(&r, payload, sizeof(r));
        alive->lmac_error_table = r.lmac_data[0].dbg_ptrs.error_event_table_ptr;
        alive->umac_error_table = r.umac_data.dbg_ptrs.error_info_addr;
        memcpy(alive->sku_id, r.sku_id.data, sizeof(alive->sku_id));
        alive->ok = r.status == IWX_ALIVE_STATUS_OK;
        return true;
    }

    struct iwx_alive_resp_v4 r;

    if(length != sizeof(r)) return false;

    memcpy(&r, payload, sizeof(r));
    alive->version          = 4;
    alive->lmac_error_table = r.lmac_data[0].dbg_ptrs.error_event_table_ptr;
    alive->umac_error_table = r.umac_data.dbg_ptrs.error_info_addr;
    alive->ok               = r.status == IWX_ALIVE_STATUS_OK;
    return true;
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/**
 * The elements from @p at of a frame of @p subtype: Supported Rates and Extended Supported Rates into @p bss when it
 * has any, the TIM of a beacon, the ERP element of a beacon or a probe response.
 */
static void parse_elements(const uint8_t *frame, size_t length, size_t at, iwx_bss *bss, unsigned subtype)
{
    uint8_t rates[IWX_RATES_MAX];
    uint8_t count = 0;

    while(at + 2 <= length && at + 2 + frame[at + 1] <= length)
    {
        uint8_t        id = frame[at], n = frame[at + 1];
        const uint8_t *e = frame + at + 2;

        if(id == 1 || id == 50)
        {
            // The BSS membership selectors, 127 and up, are no rates.
            for(unsigned i = 0; i < n && count < IWX_RATES_MAX; i++)
                if((e[i] & 0x7F) != 0 && (e[i] & 0x7F) < 127) rates[count++] = e[i];
        }
        else if(subtype == 8 && id == 5 && n >= 2)
        {
            // TIM: DTIM count, DTIM period.
            bss->dtim_count  = e[0];
            bss->dtim_period = e[1];
        }
        else if((subtype == 8 || subtype == 5) && id == 42 && n >= 1)
            bss->protection = (e[0] & 0x02) != 0;

        at += 2u + n;
    }

    if(count)
    {
        memcpy(bss->rates, rates, count);
        bss->rate_count = count;
    }
}

bool iwx_parse_beacon(const uint8_t *frame, size_t length, uint32_t rx_time, iwx_bss *bss)
{
    // A management frame, of subtype 8 or 5; 24 bytes of header, then timestamp, interval and capabilities.
    if(length < 36 || (frame[0] & 0x0C) != 0 || ((frame[0] >> 4) != 8 && (frame[0] >> 4) != 5)) return false;

    size_t at = 24;

    if(frame[1] & 0x80) at += 4;

    if(length < at + 12) return false;

    uint64_t tsf = 0;

    for(int i = 7; i >= 0; i--) tsf = tsf << 8 | frame[at + i];

    memcpy(bss->bssid, frame + 16, 6);
    bss->tsf          = tsf;
    bss->rx_time      = rx_time;
    bss->interval     = le16(frame + at + 8);
    bss->capabilities = le16(frame + at + 10);
    parse_elements(frame, length, at + 12, bss, frame[0] >> 4u);
    return true;
}

bool iwx_parse_assoc_response(const uint8_t *frame, size_t length, uint16_t *status, iwx_bss *bss)
{
    // Subtype 1 or 3: capabilities, status, association ID, then the rates.
    if(length < 30 || (frame[0] & 0x0C) != 0 || ((frame[0] >> 4) != 1 && (frame[0] >> 4) != 3)) return false;

    size_t at = 24;

    if(frame[1] & 0x80) at += 4;

    if(length < at + 6) return false;

    *status = le16(frame + at + 2);

    if(*status != 0) return true;

    bss->capabilities = le16(frame + at);
    bss->aid          = le16(frame + at + 4) & 0x3FFF;
    parse_elements(frame, length, at + 6, bss, frame[0] >> 4u);
    return true;
}

/// 802.11n's rates of one stream, in kbit/s, at 20 MHz and 40 MHz, of the long and the short guard interval: MCS 0 to 7
/// of one stream, and n times them for n streams (Tables 19-27 and 19-28 and on).
// clang-format off
static const uint32_t ht_kbps[2][2][8] = {
    {{ 6500, 13000, 19500, 26000, 39000,  52000,  58500,  65000},
     { 7200, 14400, 21700, 28900, 43300,  57800,  65000,  72200}},
    {{13500, 27000, 40500, 54000, 81000, 108000, 121500, 135000},
     {15000, 30000, 45000, 60000, 90000, 120000, 135000, 150000}},
};
// clang-format on

/// The legacy rates in kbit/s: the 11b set and the 11a set, by their index in each, rate_n_flags' second version.
static const uint32_t cck_kbps[4]  = {1000, 2000, 5500, 11000};
static const uint32_t ofdm_kbps[8] = {6000, 9000, 12000, 18000, 24000, 36000, 48000, 54000};

/** The rate of a legacy PLCP value, rate_n_flags' first version: 0 for none. */
static uint32_t plcp_kbps(unsigned plcp)
{
    static const struct
    {
        uint8_t  plcp;
        uint32_t kbps;
    } table[] = {
        { IWX_RATE_1M_PLCP,  1000},
        { IWX_RATE_2M_PLCP,  2000},
        { IWX_RATE_5M_PLCP,  5500},
        {IWX_RATE_11M_PLCP, 11000},
        { IWX_RATE_6M_PLCP,  6000},
        { IWX_RATE_9M_PLCP,  9000},
        {IWX_RATE_12M_PLCP, 12000},
        {IWX_RATE_18M_PLCP, 18000},
        {IWX_RATE_24M_PLCP, 24000},
        {IWX_RATE_36M_PLCP, 36000},
        {IWX_RATE_48M_PLCP, 48000},
        {IWX_RATE_54M_PLCP, 54000},
    };

    for(unsigned i = 0; i < sizeof(table) / sizeof(table[0]); i++)
        if(table[i].plcp == plcp) return table[i].kbps;

    return 0;
}

/**
 * An HE SU PPDU's rate in kbit/s (IEEE 802.11ax-2021 27.5): data subcarriers by width, coded bits a subcarrier carries
 * in twelfths by HE-MCS, the symbol in 0.1 us by guard interval. 0 for none.
 */
static uint32_t he_kbps(unsigned mcs, unsigned nss, unsigned width, unsigned gi)
{
    static const uint16_t subcarriers[] = {234, 468, 980, 1960};
    static const uint8_t  twelfths[12]  = {6, 12, 18, 24, 36, 48, 54, 60, 72, 80, 90, 100};
    static const uint8_t  symbol[3]     = {136, 144, 160};

    unsigned w = width == 20 ? 0 : width == 40 ? 1 : width == 80 ? 2 : width == 160 ? 3 : 4;

    if(mcs > 11 || nss < 1 || nss > 2 || w > 3 || gi > 2) return 0;

    uint64_t bits = (uint64_t)subcarriers[w] * twelfths[mcs] * nss * 10000;
    uint64_t per  = 12u * symbol[gi];

    return (uint32_t)((bits + per / 2) / per);
}

/** A VHT rate in kbit/s (IEEE 802.11-2020 21.5): data subcarriers by width, bits in twelfths by VHT-MCS, the symbol in
 *  0.1 us, 4 or 3.6 with the short guard interval. 0 for none. */
static uint32_t vht_kbps(unsigned mcs, unsigned nss, unsigned width, bool short_gi)
{
    static const uint16_t subcarriers[] = {52, 108, 234, 468};
    static const uint8_t  twelfths[10]  = {6, 12, 18, 24, 36, 48, 54, 60, 72, 80};

    unsigned w = width == 20 ? 0 : width == 40 ? 1 : width == 80 ? 2 : width == 160 ? 3 : 4;

    if(mcs > 9 || nss < 1 || nss > 2 || w > 3) return 0;

    uint64_t bits = (uint64_t)subcarriers[w] * twelfths[mcs] * nss * 10000;
    uint64_t per  = 12u * (short_gi ? 36u : 40u);

    return (uint32_t)((bits + per / 2) / per);
}

/**
 * The guard interval and HE-LTF of an HE rate's GI/LTF field, by its HE type, as the firmware's API tells them for
 * each version of rate_n_flags: SU and extended SU, MU, trigger-based.
 */
static void he_gi_ltf(iwx_rate *rate, unsigned type, unsigned gi_ltf, bool v1_sgi)
{
    // Guard interval 0 for 0.8 us, 1 for 1.6, 2 for 3.2.
    static const uint8_t su_gi[5] = {0, 0, 1, 2, 0}, su_ltf[5] = {1, 2, 2, 4, 4};
    static const uint8_t mu_gi[4] = {0, 0, 1, 2}, mu_ltf[4] = {4, 2, 2, 4};
    static const uint8_t tb_gi[3] = {1, 1, 2}, tb_ltf[3] = {1, 2, 4};

    // The first version's 3 is 4x HE-LTF with 3.2 us, or with 0.8 us when its bit 13 is set.
    if(type <= 1 && gi_ltf == 3 && v1_sgi) gi_ltf = 4;

    if(type <= 1 && gi_ltf < 5)
    {
        rate->gi  = su_gi[gi_ltf];
        rate->ltf = su_ltf[gi_ltf];
    }
    else if(type == 2 && gi_ltf < 4)
    {
        rate->gi  = mu_gi[gi_ltf];
        rate->ltf = mu_ltf[gi_ltf];
    }
    else if(type == 3 && gi_ltf < 3)
    {
        rate->gi  = tb_gi[gi_ltf];
        rate->ltf = tb_ltf[gi_ltf];
    }
}

void iwx_rate_info(uint32_t rate_n_flags, bool v2, iwx_rate *rate)
{
    static const uint16_t widths[8] = {20, 40, 80, 160, 320, 0, 0, 0};

    memset(rate, 0, sizeof(*rate));
    rate->mcs   = 0xFF;
    rate->width = widths[(rate_n_flags & (v2 ? IWX_RATE_MCS_CHAN_WIDTH_MSK : IWX_RATE_MCS_CHAN_WIDTH_MSK_V1)) >>
                         IWX_RATE_MCS_CHAN_WIDTH_POS];

    bool     ht, cck;
    unsigned mcs = 0;

    // 802.11ax's: the HE-MCS, its streams, the guard interval and HE-LTF of its type.
    bool he = v2 ? (rate_n_flags & IWX_RATE_MCS_MOD_TYPE_MSK) == IWX_RATE_MCS_HE_MSK
                 : (rate_n_flags & (1u << IWX_RATE_MCS_HE_POS_V1)) != 0;

    if(he)
    {
        rate->he   = true;
        rate->wide = rate->width > 20;
        rate->mcs  = (uint8_t)(rate_n_flags & IWX_RATE_MCS_CODE_MSK);

        if(v2)
        {
            rate->nss = rate_n_flags & IWX_RATE_MCS_NSS_MSK ? 2 : 1;
            he_gi_ltf(rate, (rate_n_flags & IWX_RATE_MCS_HE_TYPE_MSK) >> IWX_RATE_MCS_HE_TYPE_POS,
                      (rate_n_flags & IWX_RATE_MCS_HE_GI_LTF_MSK) >> IWX_RATE_MCS_HE_GI_LTF_POS, false);
        }
        else
        {
            rate->nss = (uint8_t)(((rate_n_flags & IWX_RATE_VHT_MCS_NSS_MSK) >> IWX_RATE_VHT_MCS_NSS_POS) + 1);
            he_gi_ltf(rate, (rate_n_flags & IWX_RATE_MCS_HE_TYPE_MSK_V1) >> IWX_RATE_MCS_HE_TYPE_POS_V1,
                      (rate_n_flags & IWX_RATE_MCS_HE_GI_LTF_MSK_V1) >> IWX_RATE_MCS_HE_GI_LTF_POS,
                      (rate_n_flags & IWX_RATE_MCS_SGI_MSK_V1) != 0);
        }

        rate->kbps = he_kbps(rate->mcs, rate->nss, rate->width, rate->gi);
        return;
    }

    // 802.11ac's: the VHT-MCS, its streams, the short guard interval.
    bool vht = v2 ? (rate_n_flags & IWX_RATE_MCS_MOD_TYPE_MSK) == IWX_RATE_MCS_VHT_MSK
                  : (rate_n_flags & IWX_RATE_MCS_VHT_MSK_V1) != 0;

    if(vht)
    {
        rate->vht      = true;
        rate->wide     = rate->width > 20;
        rate->mcs      = (uint8_t)(rate_n_flags & IWX_RATE_MCS_CODE_MSK);
        rate->short_gi = (rate_n_flags & (v2 ? IWX_RATE_MCS_SGI_MSK : IWX_RATE_MCS_SGI_MSK_V1)) != 0;
        rate->nss      = v2 ? (rate_n_flags & IWX_RATE_MCS_NSS_MSK ? 2 : 1)
                            : (uint8_t)(((rate_n_flags & IWX_RATE_VHT_MCS_NSS_MSK) >> IWX_RATE_VHT_MCS_NSS_POS) + 1);
        rate->kbps     = vht_kbps(rate->mcs, rate->nss, rate->width, rate->short_gi);
        return;
    }

    if(v2)
    {
        uint32_t type = rate_n_flags & IWX_RATE_MCS_MOD_TYPE_MSK;

        ht             = type == IWX_RATE_MCS_HT_MSK;
        cck            = type == IWX_RATE_MCS_CCK_MSK;
        rate->short_gi = (rate_n_flags & IWX_RATE_MCS_SGI_MSK) != 0;
        rate->wide     = (rate_n_flags & IWX_RATE_MCS_CHAN_WIDTH_MSK) != IWX_RATE_MCS_CHAN_WIDTH_20;

        if(ht)
            mcs = IWX_RATE_HT_MCS_INDEX(rate_n_flags);
        else if(type != IWX_RATE_MCS_CCK_MSK && type != IWX_RATE_MCS_LEGACY_OFDM_MSK)
            return;  // VHT's: not known here.
        else
        {
            unsigned index = rate_n_flags & IWX_RATE_LEGACY_RATE_MSK;

            rate->kbps = cck ? (index < 4 ? cck_kbps[index] : 0) : ofdm_kbps[index];
            return;
        }
    }
    else
    {
        ht             = (rate_n_flags & IWX_RATE_MCS_HT_MSK_V1) != 0;
        rate->short_gi = (rate_n_flags & IWX_RATE_MCS_SGI_MSK_V1) != 0;
        rate->wide     = (rate_n_flags & IWX_RATE_MCS_CHAN_WIDTH_MSK_V1) != IWX_RATE_MCS_CHAN_WIDTH_20_V1;

        if(!ht)
        {
            rate->kbps = plcp_kbps(rate_n_flags & IWX_RATE_LEGACY_RATE_MSK_V1);
            return;
        }

        mcs = rate_n_flags & (IWX_RATE_HT_MCS_RATE_CODE_MSK_V1 | IWX_RATE_HT_MCS_NSS_MSK_V1);
    }

    // MCS 0 to 31: eight of each number of streams.
    if(mcs > 31) return;

    rate->mcs  = (uint8_t)mcs;
    rate->kbps = ht_kbps[rate->wide][rate->short_gi][mcs % 8] * (mcs / 8 + 1);
}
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
 * iwx_rx_mpdu_mq() up to the frame handed on, without the reordering of block acknowledgements, hardware decryption
 * and duplicate detection that a network joined needs, iwx_rxmq_get_signal_strength(), and the ALIVE case of
 * iwx_rx_pkt().
 *
 * The 802.11 layer does the joining, and tells the driver only the BSSID: what the firmware must know of the access
 * point, which net80211 keeps in its node for iwx (the beacon interval, the DTIM, the rates, the association ID), is
 * read here from the access point's beacons, probe responses and association response as they go by, written from
 * IEEE 802.11-2020 (9.3.3.2, 9.3.3.6, 9.3.3.10, 9.4.2.3, 9.4.2.5, 9.4.2.6, 9.4.2.12, 9.4.2.13).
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
        energy_a        = desc.v3.energy_a;
        energy_b        = desc.v3.energy_b;
        f->channel      = desc.v3.channel;
        f->rate_n_flags = desc.v3.rate_n_flags;
        f->rx_time      = desc.v3.gp2_on_air_rise;
    }
    else
    {
        energy_a        = desc.v1.energy_a;
        energy_b        = desc.v1.energy_b;
        f->channel      = desc.v1.channel;
        f->rate_n_flags = desc.v1.rate_n_flags;
        f->rx_time      = desc.v1.gp2_on_air_rise;
    }

    // iwx_rxmq_get_signal_strength(): the stronger chain, in dBm.
    energy_a  = energy_a ? -energy_a : -256;
    energy_b  = energy_b ? -energy_b : -256;
    f->signal = energy_a > energy_b ? energy_a : energy_b;
    f->frame  = frame;
    f->length = len;
    f->status = desc.status;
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
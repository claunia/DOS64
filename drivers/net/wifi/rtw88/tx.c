// SPDX-License-Identifier: BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2018-2019 Realtek Corporation.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file tx.c
 * @brief RTW88.SYS: the descriptor before each frame sent, and before the data of the reserved pages.
 *
 * Ported from Linux's rtw88 (tx.c's rtw_tx_fill_tx_desc(), rtw_tx_mgmt_pkt_info_update(),
 * rtw_tx_data_pkt_info_update(), rtw_tx_pkt_info_update_rate() and rtw_tx_pkt_info_update_sec(), tx.h's
 * fill_txdesc_checksum_common(), usb.c's rtw_usb_tx_queue_mapping_to_qsel(), rtw_usb_write_data_rsvd_page() and
 * rtw_usb_fill_tx_checksum(); by Realtek, BSD-3-Clause).
 */

#include <string.h>

#include "rtw88.h"

/// The transmit descriptor (struct rtw_tx_desc): ten words of which the USB one uses the first.
#define W0_TXPKTSIZE(n)     ((uint32_t)(n) & 0xFFFF)
#define W0_OFFSET(n)        (((uint32_t)(n) & 0xFF) << 16)
#define W0_BMC              (1u << 24)
#define W0_LS               (1u << 26)
#define W0_DISQSELSEQ       (1u << 31)
#define W1_MACID(n)         ((uint32_t)(n) & 0xFF)
#define W1_QSEL(n)          (((uint32_t)(n) & 0x1F) << 8)
#define W1_RATE_ID(n)       (((uint32_t)(n) & 0x1F) << 16)
#define W1_SEC_TYPE(n)      (((uint32_t)(n) & 0x03) << 22)
#define W1_SEC_TYPE_MASK    W1_SEC_TYPE(3)
#define W2_AGG_EN           (1u << 12)
#define W2_AMPDU_DEN(n)     (((uint32_t)(n) & 0x07) << 20)
#define W3_MAX_AGG_NUM(n)   (((uint32_t)(n) & 0x1F) << 17)
#define SEC_TYPE_CCMP       3  ///< rtw_tx_pkt_info_update_sec()'s for WLAN_CIPHER_SUITE_CCMP.
#define W3_HW_SSN_SEL(n)    (((uint32_t)(n) & 0x03) << 6)
#define W3_USE_RATE         (1u << 8)
#define W3_DISDATAFB        (1u << 10)
#define W4_DATARATE(n)      ((uint32_t)(n) & 0x7F)
#define W5_DATA_BW(n)       (((uint32_t)(n) & 0x03) << 5)
#define W5_DATA_LDPC        (1u << 7)
#define W5_DATA_STBC(n)     (((uint32_t)(n) & 0x03) << 8)
#define W7_TXDESC_CHECKSUM  0x0000FFFFu
#define W7_DMA_TXAGG_NUM(n) (((uint32_t)(n) & 0xFF) << 24)
#define W8_EN_HWSEQ         (1u << 15)
#define W9_SW_SEQ(n)        (((uint32_t)(n) & 0xFFF) << 12)

/// The rate tables of the firmware's rate adaptation (enum rtw_rate_id).
#define RATEID_BG    6
#define RATEID_G     7
#define RATEID_B_20M 8

/// The frame control field's type, and a data frame's QoS subtype bit.
#define FC0_TYPE(b)  (((b) >> 2) & 3)
#define TYPE_DATA    2
#define FC0_QOS      0x80
#define QOS_TID_MASK 0x07  ///< The TIDs of 8 to 15 are not used by a station of EDCA.

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int rtw88_tx_rate(unsigned rate, bool five_ghz)
{
    static const uint8_t legacy[] = {2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108};

    if(rate == 0) return five_ghz ? RTW88_RATE_6M : RTW88_RATE_1M;

    for(int i = 0; i < (int)sizeof(legacy); i++)
        if(legacy[i] == rate) return five_ghz && i <= RTW88_RATE_11M ? -1 : i;

    return -1;
}

void rtw88_tx_checksum(uint8_t *d)
{
    uint16_t sum = 0;

    put32(d + 28, get32(d + 28) & ~W7_TXDESC_CHECKSUM);

    for(unsigned i = 0; i < 32; i += 2) sum ^= (uint16_t)(d[i] | d[i + 1] << 8);

    put32(d + 28, get32(d + 28) | sum);
}

size_t rtw88_tx_descriptor(uint8_t *d, const uint8_t *frame, size_t length, unsigned rate, bool five_ghz)
{
    // A frame to a group address (addr1's first bit) is not acknowledged.
    bool bmc = length >= 10 && (frame[4] & 0x01);

    memset(d, 0, RTW88_TX_DESCRIPTOR);

    put32(d + 0, W0_TXPKTSIZE(length) | W0_OFFSET(RTW88_TX_DESCRIPTOR) | (bmc ? W0_BMC : 0) | W0_LS | W0_DISQSELSEQ);
    put32(d + 4, W1_QSEL(RTW88_QSEL_MGMT) | W1_RATE_ID(five_ghz ? RATEID_G : RATEID_B_20M));
    put32(d + 12, W3_HW_SSN_SEL(0) | W3_USE_RATE | W3_DISDATAFB);
    put32(d + 16, W4_DATARATE(rate));
    // One frame in the transfer (rtw_usb_tx_agg_skb()'s agg_num).
    put32(d + 28, W7_DMA_TXAGG_NUM(1));
    put32(d + 32, W8_EN_HWSEQ);

    rtw88_tx_checksum(d);
    return RTW88_TX_DESCRIPTOR;
}

bool rtw88_tx_is_data(const uint8_t *frame, size_t length) { return length >= 24 && FC0_TYPE(frame[0]) == TYPE_DATA; }

unsigned rtw88_tx_data_qsel(const uint8_t *frame, size_t length)
{
    // Four addresses (To DS and From DS both set) put the QoS Control field 6 bytes further.
    size_t qos = (frame[1] & 0x03) == 0x03 ? 30 : 24;

    if(!(frame[0] & FC0_QOS) || length < qos + 2) return 0;

    return frame[qos] & QOS_TID_MASK;
}

size_t rtw88_tx_data_descriptor(uint8_t *d, const uint8_t *frame, size_t length, unsigned rate, bool five_ghz)
{
    bool     bmc = frame[4] & 0x01;
    unsigned seq = (unsigned)(frame[22] | frame[23] << 8) >> 4;

    memset(d, 0, RTW88_TX_DESCRIPTOR);

    // The chip numbers a frame without QoS, from the counter its management frames take too: the layer leaves it to
    // the device. A QoS data frame keeps the number the layer gave it, its TID's, as rtw88 keeps mac80211's: a Block
    // Ack session's window is of those numbers.
    bool hwseq = !(frame[0] & FC0_QOS);

    put32(d + 0, W0_TXPKTSIZE(length) | W0_OFFSET(RTW88_TX_DESCRIPTOR) | (bmc ? W0_BMC : 0) | W0_LS |
                     (hwseq ? W0_DISQSELSEQ : 0));
    // MAC ID 0, the access point's; the queue of the frame's TID; no security type, which rtw88_tx_encrypt() sets.
    put32(d + 4, W1_QSEL(rtw88_tx_data_qsel(frame, length)) | W1_RATE_ID(five_ghz ? RATEID_G : RATEID_BG));
    // The layer's rate, as dm_info->fix_rate gives it, without falling back; the chip retries and waits for the ACK.
    put32(d + 12, W3_HW_SSN_SEL(0) | W3_USE_RATE | W3_DISDATAFB);
    put32(d + 16, W4_DATARATE(rate));
    put32(d + 28, W7_DMA_TXAGG_NUM(1));
    put32(d + 32, hwseq ? W8_EN_HWSEQ : 0);
    put32(d + 36, W9_SW_SEQ(seq));

    rtw88_tx_checksum(d);
    return RTW88_TX_DESCRIPTOR;
}

size_t rtw88_tx_data_descriptor_rc(uint8_t *d, const uint8_t *frame, size_t length, const rtw88_tx_rc *rc)
{
    bool     bmc = frame[4] & 0x01;
    unsigned seq = (unsigned)(frame[22] | frame[23] << 8) >> 4;

    memset(d, 0, RTW88_TX_DESCRIPTOR);

    // The layer's sequence number for a QoS data frame, the chip's for another, as above.
    bool hwseq = !(frame[0] & FC0_QOS);

    put32(d + 0, W0_TXPKTSIZE(length) | W0_OFFSET(RTW88_TX_DESCRIPTOR) | (bmc ? W0_BMC : 0) | W0_LS |
                     (hwseq ? W0_DISQSELSEQ : 0));
    put32(d + 4, W1_MACID(rc->mac_id) | W1_QSEL(rtw88_tx_data_qsel(frame, length)) | W1_RATE_ID(rc->rate_id));
    // Neither USE_RATE nor DISDATAFB: the firmware's RA chooses the rate, starting from the highest both have.
    put32(d + 12, W3_HW_SSN_SEL(0));
    put32(d + 16, W4_DATARATE(rc->rate));
    put32(d + 20, W5_DATA_BW(rc->bw) | (rc->ldpc ? W5_DATA_LDPC : 0) | W5_DATA_STBC(rc->stbc ? 1 : 0));
    put32(d + 28, W7_DMA_TXAGG_NUM(1));
    put32(d + 32, hwseq ? W8_EN_HWSEQ : 0);
    put32(d + 36, W9_SW_SEQ(seq));

    rtw88_tx_checksum(d);
    return RTW88_TX_DESCRIPTOR;
}

unsigned rtw88_tx_max_agg(uint8_t ampdu, unsigned window)
{
    // get_tx_ampdu_factor(): the exponent of the longest A-MPDU, 8 KiB at least, in the descriptor's unit of two
    // frames; and no more than the window the access point agreed to.
    unsigned max = (4u << (ampdu & 3)) - 1;

    if(window < 2) return 0;

    return max > window / 2 ? window / 2 : max;
}

void rtw88_tx_aggregate(uint8_t *d, uint8_t ampdu, unsigned max_agg)
{
    // rtw_tx_fill_tx_desc()'s ampdu_en, ampdu_density (get_tx_ampdu_density()) and ampdu_factor.
    put32(d + 8, get32(d + 8) | W2_AGG_EN | W2_AMPDU_DEN(ampdu >> 2));
    put32(d + 12, get32(d + 12) | W3_MAX_AGG_NUM(max_agg));
    rtw88_tx_checksum(d);
}

bool rtw88_tx_is_eapol(const uint8_t *frame, size_t length)
{
    if(!rtw88_tx_is_data(frame, length)) return false;

    // After the header, with QoS Control, and the CCMP header of a protected frame: LLC/SNAP's EtherType, 888E.
    size_t at = 24 + (frame[0] & FC0_QOS ? 2 : 0) + (frame[1] & 0x40 ? 8 : 0) + 6;

    return length >= at + 2 && frame[at] == 0x88 && frame[at + 1] == 0x8E;
}

size_t rtw88_tx_h2c_descriptor(uint8_t *d, size_t size)
{
    // rtw_usb_write_data_h2c(): a pkt_info of its size and queue alone, no offset, not even the last segment.
    memset(d, 0, RTW88_TX_DESCRIPTOR);
    put32(d + 0, W0_TXPKTSIZE(size));
    put32(d + 4, W1_QSEL(RTW88_QSEL_H2C));

    rtw88_tx_checksum(d);
    return RTW88_TX_DESCRIPTOR;
}

void rtw88_tx_encrypt(uint8_t *d)
{
    put32(d + 4, (get32(d + 4) & ~W1_SEC_TYPE_MASK) | W1_SEC_TYPE(SEC_TYPE_CCMP));
    rtw88_tx_checksum(d);
}

size_t rtw88_tx_reserved_descriptor(uint8_t *d, size_t size)
{
    memset(d, 0, RTW88_TX_DESCRIPTOR);

    put32(d + 0, W0_TXPKTSIZE(size) | W0_OFFSET(RTW88_TX_DESCRIPTOR) | W0_LS);
    put32(d + 4, W1_QSEL(RTW88_QSEL_BEACON));

    rtw88_tx_checksum(d);
    return RTW88_TX_DESCRIPTOR;
}
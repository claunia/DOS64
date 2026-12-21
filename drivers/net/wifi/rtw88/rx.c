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
 * @file rx.c
 * @brief RTW88.SYS: the frames of a bulk IN transfer, and their signal.
 *
 * Ported from Linux's rtw88 (usb.c's rtw_usb_rx_handler(), rx.c's rtw_rx_query_rx_desc() and
 * rtw_rx_fill_rx_status()'s frames decrypted, rtw8821c.c's query_phy_status() and get_cck_rx_pwr(); by Realtek,
 * BSD-3-Clause). What mac80211 does with a frame decrypted, taking its MIC off, is the driver's, for the 802.11 layer.
 * The ring the transfers wait in, between the interrupt that copies them and the deferred work that takes them apart,
 * is DOS64's, the same as RTL8XXXU.SYS's.
 */

#include <string.h>

#include "rtw88.h"

/// The receive descriptor (struct rtw_rx_desc).
#define W0_PKT_LEN(w)       ((w) & 0x3FFF)
#define W0_CRC32            (1u << 14)
#define W0_ICV_ERR          (1u << 15)
#define W0_DRV_INFO_SIZE(w) (((w) >> 16) & 0x0F)
#define W0_ENC_TYPE(w)      (((w) >> 20) & 0x07)
#define W0_SHIFT(w)         (((w) >> 24) & 0x03)
#define W0_PHYST            (1u << 26)
#define W0_SWDEC            (1u << 27)
#define W2_C2H              (1u << 28)
#define W3_RX_RATE(w)       ((w) & 0x7F)
#define W4_BW(w)            (((w) >> 4) & 0x03)

#define PHY_STATUS_SIZE 4  ///< The PHY status's size, in units of 8 bytes.
#define MPDU_MAX        11454

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/// The LNA's gain by index, for the board without and with an external LNA (lna_gain_table_0 and _1).
static const int8_t lna_gain_0[8]  = {22, 8, -6, -22, -31, -40, -46, -52};
static const int8_t lna_gain_1[16] = {10, 6, 2, -2, -6, -10, -14, -17, -20, -24, -28, -31, -34, -37, -40, -44};

bool rtw88_rx_signal(const uint8_t *phy_status, uint8_t rfe_option, int8_t *signal)
{
    switch(phy_status[0] & 0x0F)
    {
        case 0:
        {
            // CCK: the LNA's index from two fields, and the VGA's.
            uint32_t w3  = le32(phy_status + 12);
            unsigned vga = (w3 >> 8) & 0x1F;
            unsigned lna = ((w3 >> 23) & 1) << 3 | ((w3 >> 13) & 0x07);

            if(rfe_option == 0 ? lna >= sizeof(lna_gain_0) : lna >= sizeof(lna_gain_1))
                *signal = -120;
            else
                *signal = (int8_t)((rfe_option == 0 ? lna_gain_0[lna] : lna_gain_1[lna]) - 2 * (int)vga);

            return true;
        }
        case 1:
        {
            // OFDM: path A's power, from -110 dBm, and no lower than -120.
            int power = (int)((le32(phy_status) >> 8) & 0xFF) - 110;

            *signal = (int8_t)(power < -120 ? -120 : power);
            return true;
        }
        default:
            return false;
    }
}

unsigned rtw88_rx_transfer(const uint8_t *data, uint32_t length, uint8_t rfe_option, rtw88_rx_handler handler,
                           void *context, rtw88_rx_stats *stats)
{ return rtw88_rx_transfer_c2h(data, length, rfe_option, handler, NULL, context, stats); }

unsigned rtw88_rx_transfer_c2h(const uint8_t *data, uint32_t length, uint8_t rfe_option, rtw88_rx_handler handler,
                               rtw88_c2h_handler c2h, void *context, rtw88_rx_stats *stats)
{
    unsigned handed = 0;
    uint32_t at     = 0;

    stats->transfers++;

    while(at + RTW88_RX_DESCRIPTOR < length)
    {
        const uint8_t *d          = data + at;
        uint32_t       w0         = le32(d);
        uint32_t       pkt_len    = W0_PKT_LEN(w0);
        uint32_t       drv_info   = W0_DRV_INFO_SIZE(w0);
        uint32_t       shift      = W0_SHIFT(w0);
        bool           phy_status = (w0 & W0_PHYST) != 0;
        uint8_t        rate       = (uint8_t)W3_RX_RATE(le32(d + 12));

        // What rtw_rx_query_rx_desc() refuses ends the transfer, as there is no telling where the next one is.
        if(rate >= RTW88_RATE_MAX || (drv_info && drv_info != PHY_STATUS_SIZE) || (phy_status && !drv_info) ||
           pkt_len > MPDU_MAX)
        {
            stats->invalid++;
            break;
        }

        drv_info *= 8;

        uint32_t offset = RTW88_RX_DESCRIPTOR + drv_info + shift;
        uint32_t size   = offset + pkt_len;

        if(at + size > length)
        {
            stats->truncated++;
            break;
        }

        if(le32(d + 8) & W2_C2H)
        {
            // The firmware's report: its ID, a sequence number and the payload, as rtw_fw_c2h_cmd_rx_irqsafe() reads
            // it, without the descriptor and the PHY status.
            stats->c2h++;

            if(c2h && pkt_len >= 2) c2h(context, d + offset, pkt_len);
        }
        else if(pkt_len <= RTW88_FCS)
            stats->invalid++;
        else if(w0 & W0_CRC32)
            stats->crc_errors++;
        else
        {
            rtw88_rx_frame f = {
                .frame     = d + offset,
                .length    = pkt_len - RTW88_FCS,
                .rate      = rate,
                .bw        = (uint8_t)W4_BW(le32(d + 16)),
                .enc_type  = (uint8_t)W0_ENC_TYPE(w0),
                .swdec     = (w0 & W0_SWDEC) != 0,
                .icv_error = (w0 & W0_ICV_ERR) != 0,
            };

            f.decrypted = !f.swdec && f.enc_type != 0;

            if(f.icv_error) stats->icv_errors++;

            if(f.decrypted) stats->decrypted++;

            if(phy_status) f.signal_known = rtw88_rx_signal(d + RTW88_RX_DESCRIPTOR + shift, rfe_option, &f.signal);

            stats->frames++;
            handed++;
            handler(context, &f);
        }

        // The next one, 8 bytes aligned.
        at += (size + 7) & ~7u;
    }

    return handed;
}

/** The bytes of a data frame's MAC header: 24, 30 with four addresses, 2 more with QoS, 4 more with HT Control. */
static uint32_t data_header(const uint8_t *frame)
{
    uint32_t length = (frame[1] & 0x03) == 0x03 ? 30 : 24;

    if(frame[0] & 0x80)
    {
        length += 2;

        if(frame[1] & 0x80) length += 4;
    }

    return length;
}

unsigned rtw88_rx_security(const rtw88_rx_frame *f, int pairwise_index, uint8_t group_keys)
{
    const uint8_t *frame = f->frame;
    uint32_t       type  = (frame[0] >> 2) & 3;

    if(f->length < 24 || !(frame[1] & 0x40) || type == 1) return RTW88_RX_AS_IS;

    // Management frames are the layer's to decrypt: one the chip decrypted could not be told from one it did not.
    if(type == 0) return f->decrypted ? RTW88_RX_DROP : RTW88_RX_AS_IS;

    bool     group  = frame[4] & 0x01;
    uint32_t header = data_header(frame);
    bool     ccmp   = f->length >= header + 16 && (frame[header + 3] & 0x20);
    unsigned id     = ccmp ? frame[header + 3] >> 6 : 0;
    bool     ours   = group ? ccmp && (group_keys & (1u << id)) : pairwise_index >= 0;

    // Of no key the chip has: as it came, for the layer, unless the chip decrypted it all the same.
    if(!ours) return f->decrypted ? RTW88_RX_DROP : RTW88_RX_AS_IS;

    if(!ccmp || f->icv_error || !f->decrypted || (!group && (int)id != pairwise_index)) return RTW88_RX_DROP;

    return RTW88_RX_DECRYPTED;
}

#define RING_WRAP   0xFFFFFFFFu  ///< In place of a length: the next transfer is at the ring's start.
#define RING_HEADER 4            ///< A transfer's length, before it.

/// The ring of transfers: each is its length, in the host's order, and its bytes, up to a multiple of 4. The head
/// never catches the tail up, so that they are equal only when the ring is empty.

static uint32_t ring_word(const rtw88_ring *ring, uint32_t at)
{
    uint32_t word;

    memcpy(&word, ring->data + at, sizeof(word));
    return word;
}

void rtw88_ring_init(rtw88_ring *ring, uint8_t *data, uint32_t size)
{
    ring->data = data;
    ring->size = size & ~3u;
    ring->head = 0;
    ring->tail = 0;
}

bool rtw88_ring_put(rtw88_ring *ring, const uint8_t *data, uint32_t length)
{
    uint32_t head = ring->head, tail = ring->tail;
    uint32_t need = RING_HEADER + ((length + 3) & ~3u);

    if(length >= RING_WRAP - 8 || need >= ring->size) return false;

    if(head >= tail)
    {
        // After the head, to the ring's end; at the very end only when the head may go round to the start.
        if(head + need > ring->size || (head + need == ring->size && tail == 0))
        {
            // At the start, before the tail: the rest of the ring is skipped.
            if(need >= tail) return false;

            uint32_t wrap = RING_WRAP;

            if(head < ring->size) memcpy(ring->data + head, &wrap, sizeof(wrap));

            head = 0;
        }
    }
    else if(need >= tail - head)
        return false;

    memcpy(ring->data + head, &length, sizeof(length));
    memcpy(ring->data + head + RING_HEADER, data, length);
    head += need;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    ring->head = head == ring->size ? 0 : head;
    return true;
}

const uint8_t *rtw88_ring_peek(rtw88_ring *ring, uint32_t *length)
{
    uint32_t head = ring->head;

    __atomic_thread_fence(__ATOMIC_ACQUIRE);

    if(ring->tail == head) return NULL;

    // The rest of the ring was skipped: the transfer is at its start.
    if(ring_word(ring, ring->tail) == RING_WRAP) ring->tail = 0;

    *length = ring_word(ring, ring->tail);
    return ring->data + ring->tail + RING_HEADER;
}

void rtw88_ring_drop(rtw88_ring *ring)
{
    uint32_t tail = ring->tail + RING_HEADER + ((ring_word(ring, ring->tail) + 3) & ~3u);

    ring->tail = tail == ring->size ? 0 : tail;
}
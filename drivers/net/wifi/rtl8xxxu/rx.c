// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015 Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2016 Nathanial Sloss <nathanialsloss@yahoo.com.au>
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
 */
/**
 * @file rx.c
 * @brief RTL8XXXU.SYS: the frames of a bulk IN transfer, and their signal.
 *
 * Ported from OpenBSD's if_urtwn.c (1.115) and rtwn.c (1.63), ISC license: urtwn_rxeof()'s walk through the frames
 * the chip packs in a transfer, with the RTL8188E's reports of frames sent counted as urtwn counts them for AMRR,
 * urtwn_rx_frame()'s checks of each, rtwn_get_rssi() for the RTL8192C and rtwn_r88e_get_rssi() for the RTL8188E, and
 * urtwn_rx_frame()'s and urtwn_ccmp_decap()'s telling of a frame the chip decrypted with a key of its CAM. OpenBSD's
 * radiotap header is left out, and the average of the signal for the firmware is ht.c's. The ring the transfers wait
 * in, between the interrupt that copies them and the deferred work that takes them apart, is DOS64's. Nothing here
 * touches the device, so the host's unit tests compile it.
 */

#include <string.h>

#include "rtl8xxxu.h"

#define DESCRIPTOR 24   ///< sizeof(struct r92c_rx_desc_usb).
#define ALIGNMENT  127  ///< Each frame of a transfer starts 128 bytes aligned.
#define SHORTEST   10   ///< The shortest 802.11 frame, an ACK: frame control, duration, address, FCS.

#define RING_WRAP   0xFFFFFFFFu  ///< In place of a length: the next transfer is at the ring's start.
#define RING_HEADER 4            ///< A transfer's length, before it.

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/// The ring of transfers: each is its length, in the host's order, and its bytes, up to a multiple of 4. The head
/// never catches the tail up, so that they are equal only when the ring is empty.

static uint32_t ring_word(const rtl8xxxu_ring *ring, uint32_t at)
{
    uint32_t word;

    memcpy(&word, ring->data + at, sizeof(word));
    return word;
}

void rtl8xxxu_ring_init(rtl8xxxu_ring *ring, uint8_t *data, uint32_t size)
{
    ring->data = data;
    ring->size = size & ~3u;
    ring->head = 0;
    ring->tail = 0;
}

bool rtl8xxxu_ring_put(rtl8xxxu_ring *ring, const uint8_t *data, uint32_t length)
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

const uint8_t *rtl8xxxu_ring_peek(rtl8xxxu_ring *ring, uint32_t *length)
{
    uint32_t head = ring->head;

    __atomic_thread_fence(__ATOMIC_ACQUIRE);

    if(ring->tail == head) return NULL;

    // The rest of the ring was skipped: the transfer is at its start.
    if(ring_word(ring, ring->tail) == RING_WRAP) ring->tail = 0;

    *length = ring_word(ring, ring->tail);
    return ring->data + ring->tail + RING_HEADER;
}

void rtl8xxxu_ring_drop(rtl8xxxu_ring *ring)
{
    uint32_t tail = ring->tail + RING_HEADER + ((ring_word(ring, ring->tail) + 3) & ~3u);

    ring->tail = tail == ring->size ? 0 : tail;
}

/** rtwn_r88e_get_rssi(): the RTL8188E's PHY status is struct r88e_rx_phystat. */
static int8_t r88e_rssi(uint8_t rate, const uint8_t *phy_status, bool cck_high_power)
{
    static const int8_t cckoff[] = {20, 14, 10, -4, -16, -22, -38, -40};

    if(rate <= RTL8XXXU_RATE_CCK11)
    {
        // The CCK report: agc_rpt, the LNA's index and the VGA's.
        uint8_t agc  = phy_status[5];
        uint8_t rpt  = (agc >> 5) & 0x7;
        int     rssi = (agc & 0x1F) << 1;

        if(cck_high_power && rpt == 2) rssi -= 6;

        return (int8_t)((agc & 0x1F) > 27 ? -94 : cckoff[rpt] - rssi);
    }

    // OFDM and HT: sq_rpt, the byte OpenBSD reads.
    return (int8_t)((int)((phy_status[4] >> 1) & 0x7F) - 110);
}

int8_t rtl8xxxu_rssi(uint32_t chip, uint8_t rate, const uint8_t *phy_status, bool cck_high_power)
{
    static const int8_t cckoff[] = {16, -12, -26, -46};

    if(chip & RTL8XXXU_CHIP_88E) return r88e_rssi(rate, phy_status, cck_high_power);

    if(rate <= RTL8XXXU_RATE_CCK11)
    {
        // The CCK report: struct r92c_rx_cck's agc_rpt.
        uint8_t agc = phy_status[5], rpt;
        int     rssi;

        if(cck_high_power)
        {
            rpt  = (agc >> 5) & 0x3;
            rssi = (agc & 0x1F) << 1;
        }
        else
        {
            rpt  = (agc >> 6) & 0x3;
            rssi = agc & 0x3E;
        }

        return (int8_t)(cckoff[rpt] - rssi);
    }

    // OFDM and HT: struct r92c_rx_phystat's phydw1.
    return (int8_t)((int)((le32(phy_status + 4) >> 1) & 0x7F) - 110);
}

unsigned rtl8xxxu_rx_transfer(const uint8_t *data, uint32_t length, uint32_t chip, bool cck_high_power,
                              rtl8xxxu_rx_handler handler, void *context, rtl8xxxu_rx_stats *stats)
{
    unsigned handed = 0;

    stats->transfers++;

    if(length < DESCRIPTOR)
    {
        stats->truncated++;
        return 0;
    }

    bool r88e = (chip & RTL8XXXU_CHIP_88E) != 0;

    // An RTL8188E's report of frames sent fills its transfer, after the first descriptor.
    if(r88e && MS(le32(data + 12), R88E_RXDW3_RPT) == R88E_RXDW3_RPT_TX1)
    {
        stats->reports++;

        // urtwn_rxeof() counts the frame AMRR is told of: acknowledged, and retried.
        if(length >= DESCRIPTOR + 8)
        {
            const uint8_t *report = data + DESCRIPTOR;

            if(report[1] & R88E_RPTB1_PKT_OK) stats->tx_acked++;

            if(MS(report[2], R88E_RPTB2_RETRY_CNT) > 0) stats->tx_retried++;

            stats->tx_final_rate = report[R88E_RPT_FINAL_RATE];
        }

        return 0;
    }

    // The first descriptor tells how many frames there are.
    unsigned count = MS(le32(data + 8), R92C_RXDW2_PKTCNT);

    if(count == 0) stats->empty++;

    while(count-- > 0)
    {
        if(length < DESCRIPTOR)
        {
            stats->truncated++;
            break;
        }

        uint32_t rxdw0  = le32(data);
        uint32_t rxdw3  = le32(data + 12);
        uint32_t pktlen = MS(rxdw0, R92C_RXDW0_PKTLEN);

        if(pktlen == 0) break;

        uint32_t infosz = MS(rxdw0, R92C_RXDW0_INFOSZ) * 8;
        uint32_t total  = DESCRIPTOR + infosz + pktlen;

        // Everything must fit in the transfer.
        if(total > length)
        {
            stats->truncated++;
            break;
        }

        if(r88e && MS(rxdw3, R88E_RXDW3_RPT) != R88E_RXDW3_RPT_RX)
            stats->reports++;
        else if(rxdw0 & R92C_RXDW0_CRCERR)
            stats->crc_errors++;
        else if(rxdw0 & R92C_RXDW0_ICVERR)
            stats->icv_errors++;
        else if(pktlen < SHORTEST)
            stats->too_short++;
        else
        {
            rtl8xxxu_rx_frame frame = {
                .frame  = data + DESCRIPTOR + infosz,
                .length = pktlen,
                .rate   = (uint8_t)MS(rxdw3, R92C_RXDW3_RATE),
                .ht     = (rxdw3 & R92C_RXDW3_HT) != 0,
                .rxdw0  = rxdw0,
            };

            // The PHY status comes before the frame, when the chip adds it.
            if(infosz >= 8 && rxdw0 & R92C_RXDW0_PHYST)
            {
                frame.rssi_known = true;
                frame.rssi       = rtl8xxxu_rssi(chip, frame.rate, data + DESCRIPTOR, cck_high_power);
            }

            stats->frames++;
            handed++;

            if(handler) handler(context, &frame);
        }

        // The next frame starts 128 bytes aligned.
        total = (total + ALIGNMENT) & ~(uint32_t)ALIGNMENT;

        if(total >= length) break;

        data += total;
        length -= total;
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

unsigned rtl8xxxu_rx_security(const uint8_t *frame, uint32_t length, int pairwise_index, uint8_t group_keys)
{
    // Only protected data frames: management frames go to the layer as they came, and control frames have no key.
    if(length < 24 || !(frame[1] & 0x40) || ((frame[0] >> 2) & 3) != 2) return RTL8XXXU_RX_AS_IS;

    bool     group  = frame[4] & 0x01;
    uint32_t header = data_header(frame);

    // Too short for a CCMP header and a MIC, or without the Extended IV: not CCMP, nor the chip's to decrypt.
    if(length < header + 16 || !(frame[header + 3] & 0x20))
        return (group ? group_keys : pairwise_index >= 0) ? RTL8XXXU_RX_DROP : RTL8XXXU_RX_AS_IS;

    unsigned id = frame[header + 3] >> 6;

    if(group) return group_keys & (1u << id) ? RTL8XXXU_RX_DECRYPTED : RTL8XXXU_RX_AS_IS;

    if(pairwise_index < 0) return RTL8XXXU_RX_AS_IS;

    return (int)id == pairwise_index ? RTL8XXXU_RX_DECRYPTED : RTL8XXXU_RX_DROP;
}
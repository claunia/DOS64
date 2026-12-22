// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2016 Nathanial Sloss <nathanialsloss@yahoo.com.au>
 * Copyright (c) 2016 Andriy Voskoboinyk <avos@FreeBSD.org>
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
 * @file tx.c
 * @brief RTL8XXXU.SYS: the transmit descriptor of a frame sent, and the bulk OUT endpoint it goes by.
 *
 * Ported from OpenBSD's if_urtwn.c (1.115), ISC license: urtwn_tx_fill_desc()'s descriptors, for a frame that is not
 * unicast data, which goes in the management queue at a rate the driver chooses, and for a unicast data frame, which
 * goes in the best effort queue to the BSS's MAC ID; their checksum as urtwn_tx() reckons it, and urtwn_open_pipes()'s
 * mapping of the access categories to the bulk OUT endpoints. A data frame is sent at the rate the 802.11 layer gives,
 * as urtwn's RTL8188E branch sends at AMRR's, rather than at the firmware's rate adaptation; that branch's MAC ID and
 * aggregation break are the RTL8188E's. A protected data frame of the CCMP key in the CAM has the descriptor's CIPHER
 * of AES, as urtwn_tx_fill_desc() sets it, for the chip to encrypt. Once the access point is known (D297), a data
 * frame goes as urtwn_tx_fill_desc() sends it to the rate adaptation, the firmware's or AMRR's with the RTL8188E's
 * report of it asked for, by the queue of its TID as FreeBSD's r92c_fill_tx_desc() selects it, with the short guard
 * interval at an MCS; and in an A-MPDU, in a Block Ack session (D309), as FreeBSD's r92c_fill_tx_desc() and
 * r88e_tx_enable_ampdu() ask for one: the aggregation's enable bit, the least spacing of its frames and their
 * number. Its protection (D310) is FreeBSD's r92c_tx_protection(): an RTS or a CTS to itself before the frame, by the
 * HT Operation's protection mode and the ERP element's, at a rate the stations to be told hear, and the short
 * preamble at CCK's rates. The RTL8192E's descriptor is left out. Nothing here touches the
 * device, so the host's unit tests compile it.
 */

#include <string.h>

#include "rtl8xxxu.h"

/** The rates of the descriptor's DATARATE, by their index: CCK 1 to 11, OFDM 6 to 54, in 500 kbit/s. */
static const uint8_t rates[] = {2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108};

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

int rtl8xxxu_tx_rate(unsigned rate)
{
    // The driver's choice: CCK's 1 Mbit/s, a basic rate of every 2.4 GHz network, as urtwn forces it.
    if(rate == 0) return 0;

    for(unsigned i = 0; i < sizeof(rates); i++)
        if(rates[i] == rate) return (int)i;

    return -1;
}

/** The descriptor's checksum: its first 16-bit words, exclusive-ored. */
static void checksum(uint8_t *descriptor)
{
    uint16_t sum = 0;

    for(unsigned i = 0; i < R92C_TXDESC_SUMSIZE / 2; i++)
        sum ^= (uint16_t)(descriptor[2 * i] | descriptor[2 * i + 1] << 8);

    put16(descriptor + 2 * R92C_TXDESC_SUMOFFSET, sum);
}

size_t rtl8xxxu_tx_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, unsigned rate_index)
{
    uint32_t txdw0, txdw1, txdw4, txdw5;
    uint16_t txdseq;

    memset(descriptor, 0, RTL8XXXU_TX_DESCRIPTOR);

    txdw0 = SM(R92C_TXDW0_PKTLEN, (uint32_t)length) | SM(R92C_TXDW0_OFFSET, RTL8XXXU_TX_DESCRIPTOR) | R92C_TXDW0_OWN |
            R92C_TXDW0_FSG | R92C_TXDW0_LSG;

    // To a group: the chip expects no acknowledgement, and does not retry.
    if(frame[4] & 0x01) txdw0 |= R92C_TXDW0_BMCAST;

    // A management frame: the management queue, 802.11b's rates, at the rate given.
    txdw1 = SM(R92C_TXDW1_MACID, 0) | SM(R92C_TXDW1_QSEL, R92C_TXDW1_QSEL_MGNT) | SM(R92C_TXDW1_RAID, R92C_RAID_11B);
    txdw4 = R92C_TXDW4_DRVRATE;
    txdw5 = SM(R92C_TXDW5_DATARATE, rate_index);

    // The frame's sequence number; a frame without QoS has the chip's own.
    txdseq = (uint16_t)((frame[22] | frame[23] << 8) >> 4);
    txdw4 |= R92C_TXDW4_HWSEQ;
    txdseq |= R92C_TXDW3_HWSEQEN;

    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw0), txdw0);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw1), txdw1);
    put16(descriptor + offsetof(struct r92c_tx_desc_usb, txdseq), txdseq);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw4), txdw4);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw5), txdw5);
    checksum(descriptor);
    return RTL8XXXU_TX_DESCRIPTOR;
}

bool rtl8xxxu_tx_is_data(const uint8_t *frame, size_t length)
{
    // A data frame, to one station: the access point, in a station's frames.
    return length >= 24 && ((frame[0] >> 2) & 3) == 2 && !(frame[4] & 0x01);
}

size_t rtl8xxxu_tx_data_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, unsigned rate_index,
                                   uint32_t chip)
{
    uint32_t txdw0, txdw1, txdw2 = 0, txdw4, txdw5;
    uint16_t txdseq;
    bool     cck = rate_index <= RTL8XXXU_RATE_CCK11;

    memset(descriptor, 0, RTL8XXXU_TX_DESCRIPTOR);

    txdw0 = SM(R92C_TXDW0_PKTLEN, (uint32_t)length) | SM(R92C_TXDW0_OFFSET, RTL8XXXU_TX_DESCRIPTOR) | R92C_TXDW0_OWN |
            R92C_TXDW0_FSG | R92C_TXDW0_LSG;

    // The best effort queue, to the BSS; 802.11b's rate table for a CCK rate, else 802.11b and g's.
    txdw1 = SM(R92C_TXDW1_QSEL, R92C_TXDW1_QSEL_BE) | SM(R92C_TXDW1_RAID, cck ? R92C_RAID_11B : R92C_RAID_11BG);

    // The RTL8188E's MAC ID is wider, and its aggregation break is TXDW2's.
    if(chip & RTL8XXXU_CHIP_88E)
    {
        txdw1 |= SM(R88E_TXDW1_MACID, R92C_MACID_BSS);
        txdw2 |= R88E_TXDW2_AGGBK;
    }
    else
        txdw1 |= SM(R92C_TXDW1_MACID, R92C_MACID_BSS) | R92C_TXDW1_AGGBK;

    // The rate given, and RTS at CCK's 1 Mbit/s or OFDM's 24, should the chip protect it; its fallback limits.
    txdw4 = SM(R92C_TXDW4_RTSRATE, cck ? 0 : 8) | R92C_TXDW4_DRVRATE;
    txdw5 = 0x0001FF00 | SM(R92C_TXDW5_DATARATE, rate_index);

    // The frame's sequence number; one without QoS has the chip's own.
    txdseq = (uint16_t)((frame[22] | frame[23] << 8) >> 4);

    if(frame[0] & 0x80)
        txdw4 |= R92C_TXDW4_QOS;
    else
    {
        txdw4 |= R92C_TXDW4_HWSEQ;
        txdseq |= R92C_TXDW3_HWSEQEN;
    }

    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw0), txdw0);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw1), txdw1);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw2), txdw2);
    put16(descriptor + offsetof(struct r92c_tx_desc_usb, txdseq), txdseq);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw4), txdw4);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw5), txdw5);
    checksum(descriptor);
    return RTL8XXXU_TX_DESCRIPTOR;
}

unsigned rtl8xxxu_tx_tid(const uint8_t *frame, size_t length)
{
    // A QoS data frame's QoS Control follows its three or four addresses.
    if(length < 26 || ((frame[0] >> 2) & 3) != 2 || !(frame[0] & 0x80)) return 0;

    size_t at = (frame[1] & 0x03) == 0x03 ? 30 : 24;

    return length >= at + 2 ? frame[at] & 0x0F : 0;
}

unsigned rtl8xxxu_tid_ac(unsigned tid)
{
    // 802.11's user priorities: 1 and 2 background, 0 and 3 best effort, 4 and 5 video, 6 and 7 voice.
    switch(tid & 7)
    {
        case 1:
        case 2:
            return RTL8XXXU_AC_BK;
        case 4:
        case 5:
            return RTL8XXXU_AC_VI;
        case 6:
        case 7:
            return RTL8XXXU_AC_VO;
        default:
            return RTL8XXXU_AC_BE;
    }
}

size_t rtl8xxxu_tx_link_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, uint32_t chip,
                                   const rtl8xxxu_link *link, int rate_index, bool report)
{
    uint32_t txdw0, txdw1, txdw2 = 0, txdw4, txdw5;
    uint16_t txdseq;
    bool     r88e = (chip & RTL8XXXU_CHIP_88E) != 0;

    memset(descriptor, 0, RTL8XXXU_TX_DESCRIPTOR);

    txdw0 = SM(R92C_TXDW0_PKTLEN, (uint32_t)length) | SM(R92C_TXDW0_OFFSET, RTL8XXXU_TX_DESCRIPTOR) | R92C_TXDW0_OWN |
            R92C_TXDW0_FSG | R92C_TXDW0_LSG;

    // The queue of the frame's TID, as FreeBSD's r92c_fill_tx_desc() selects it, the best effort's for one without
    // QoS; the link's rate adaptation mode; to the BSS, without aggregation.
    txdw1 = SM(R92C_TXDW1_QSEL, rtl8xxxu_tx_tid(frame, length)) | SM(R92C_TXDW1_RAID, link->mode);

    if(r88e)
    {
        txdw1 |= SM(R88E_TXDW1_MACID, R92C_MACID_BSS);
        txdw2 |= R88E_TXDW2_AGGBK;

        // The report of the frame sent, which AMRR counts.
        if(report) txdw2 |= R92C_TXDW2_CCX_RPT;
    }
    else
        txdw1 |= SM(R92C_TXDW1_MACID, R92C_MACID_BSS) | R92C_TXDW1_AGGBK;

    // RTS at CCK's 1 Mbit/s in 802.11b's mode, else at OFDM's 24, should the chip protect it; the fallback limits.
    txdw4 = SM(R92C_TXDW4_RTSRATE, link->mode == R92C_RAID_11B ? 0 : 8);
    txdw5 = 0x0001FF00;

    if(rate_index < 0)
        // The firmware's rate adaptation chooses: urtwn's DATARATE of OFDM's 54, which it does not use.
        txdw5 |= SM(R92C_TXDW5_DATARATE, RTL8XXXU_RATE_OFDM54);
    else
    {
        // The driver's rate: AMRR's, as urtwn's RTL8188E branch sends.
        txdw4 |= R92C_TXDW4_DRVRATE;
        txdw5 |= SM(R92C_TXDW5_DATARATE, (uint32_t)rate_index);

        if(rate_index >= RTL8XXXU_RATE_MCS0 && link->short_gi) txdw5 |= R92C_TXDW5_SGI;
    }

    // At 40 MHz, FreeBSD's r92c_tx_set_ht40(): the frame's width and its secondary channel's side, at an MCS of the
    // driver's or at the firmware's rate. The RTL8188C's firmware sends at 20 MHz without them, at 40 MHz with them,
    // as an RTL8188CUS's frames, captured from the air, show. Its short guard interval is asked for in the descriptor
    // too, as in the MACID configuration.
    bool ht = rate_index >= RTL8XXXU_RATE_MCS0 || (rate_index < 0 && link->ht);

    if(ht && link->bw40) txdw4 |= R92C_TXDW4_DATA_BW40 | SM(R92C_TXDW4_DATA_SCO, (uint32_t)link->sco);

    if(rate_index < 0 && link->ht && link->short_gi) txdw5 |= R92C_TXDW5_SGI;

    // The frame's sequence number; one without QoS has the chip's own.
    txdseq = (uint16_t)((frame[22] | frame[23] << 8) >> 4);

    if(frame[0] & 0x80)
        txdw4 |= R92C_TXDW4_QOS;
    else
    {
        txdw4 |= R92C_TXDW4_HWSEQ;
        txdseq |= R92C_TXDW3_HWSEQEN;
    }

    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw0), txdw0);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw1), txdw1);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw2), txdw2);
    put16(descriptor + offsetof(struct r92c_tx_desc_usb, txdseq), txdseq);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw4), txdw4);
    put32(descriptor + offsetof(struct r92c_tx_desc_usb, txdw5), txdw5);
    checksum(descriptor);
    return RTL8XXXU_TX_DESCRIPTOR;
}

/** A 32-bit word of a descriptor. */
static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

unsigned rtl8xxxu_tx_protection(const rtl8xxxu_link *link, int rate_index)
{
    bool ht = rate_index >= RTL8XXXU_RATE_MCS0 || (rate_index < 0 && link->ht);

    if(ht)
    {
        // Stations that are not HT ones, in the network or on its channel; or, at 20 MHz protection, a 40 MHz frame.
        if(link->erp_protection || link->ht_protection == 1 || link->ht_protection == 3 ||
           (link->ht_protection == 2 && link->bw40))
            return RTL8XXXU_PROT_RTSCTS;

        return RTL8XXXU_PROT_NONE;
    }

    // An OFDM rate, the driver's or the firmware's on a network without HT but with OFDM's rates.
    bool ofdm = rate_index >= RTL8XXXU_RATE_OFDM6 || (rate_index < 0 && link->max_rate >= RTL8XXXU_RATE_OFDM6);

    return ofdm && link->erp_protection ? RTL8XXXU_PROT_CTSONLY : RTL8XXXU_PROT_NONE;
}

unsigned rtl8xxxu_tx_rts_rate(const rtl8xxxu_link *link, int rate_index)
{
    // For stations of 802.11b to hear: the fastest basic CCK rate, 1 Mbit/s when the network names none.
    if(link->erp_protection)
    {
        unsigned rate = 0;

        for(unsigned i = 0; i <= RTL8XXXU_RATE_CCK11; i++)
            if(link->basic & 1u << i) rate = i;

        return rate;
    }

    // The firmware's rate is not known: OFDM's 24 Mbit/s, which the driver puts in INIRTS_RATE_SEL, the register the
    // chip takes an RTS's rate from before such a frame.
    if(rate_index < 0) return RTL8XXXU_RATE_OFDM6 + 4;

    // MCS 0 answers at 6 Mbit/s, 1 and 2 at 12, the others at 24, each stream alike; OFDM's 6 and 9 at 6, 12 and 18
    // at 12, the others at 24.
    unsigned step = rate_index >= RTL8XXXU_RATE_MCS0 ? (unsigned)(rate_index - RTL8XXXU_RATE_MCS0) % 8
                                                     : (unsigned)(rate_index - RTL8XXXU_RATE_OFDM6) / 2 * 2;

    if(rate_index >= RTL8XXXU_RATE_MCS0) step = step == 0 ? 0 : step <= 2 ? 2 : 4;

    return RTL8XXXU_RATE_OFDM6 + (step > 4 ? 4 : step);
}

void rtl8xxxu_tx_protect(uint8_t *descriptor, const rtl8xxxu_link *link, int rate_index)
{
    uint8_t *w4         = descriptor + offsetof(struct r92c_tx_desc_usb, txdw4);
    uint32_t txdw4      = get32(w4);
    unsigned protection = rtl8xxxu_tx_protection(link, rate_index);

    if(protection != RTL8XXXU_PROT_NONE)
    {
        unsigned rts = rtl8xxxu_tx_rts_rate(link, rate_index);

        txdw4 |= protection == RTL8XXXU_PROT_CTSONLY ? R92C_TXDW4_CTS2SELF : R92C_TXDW4_RTSEN;
        txdw4 = RW(txdw4, R92C_TXDW4_RTSRATE, rts);

        if(rts > 0 && rts <= RTL8XXXU_RATE_CCK11 && link->short_preamble) txdw4 |= R92C_TXDW4_RTS_SHORT;
    }

    // The frame's own preamble, at a CCK rate of the driver's but 1 Mbit/s.
    if(rate_index > 0 && rate_index <= RTL8XXXU_RATE_CCK11 && link->short_preamble) txdw4 |= R92C_TXDW4_DATA_SHPRE;

    put32(w4, txdw4);
    put16(descriptor + 2 * R92C_TXDESC_SUMOFFSET, 0);
    checksum(descriptor);
}

unsigned rtl8xxxu_tx_max_agg(unsigned buffer)
{
    unsigned window = buffer / 2;

    return window == 0 ? 1 : window > 0x1F ? 0x1F : window;
}

void rtl8xxxu_tx_aggregate(uint8_t *descriptor, uint32_t chip, unsigned density, unsigned max_agg)
{
    uint8_t *w1    = descriptor + offsetof(struct r92c_tx_desc_usb, txdw1);
    uint8_t *w2    = descriptor + offsetof(struct r92c_tx_desc_usb, txdw2);
    uint8_t *w6    = descriptor + offsetof(struct r92c_tx_desc_usb, txdw6);
    uint32_t txdw1 = get32(w1), txdw2 = get32(w2);

    // The enable bit where the break bit was: the RTL8188E's are TXDW2's.
    if(chip & RTL8XXXU_CHIP_88E)
        txdw2 = (txdw2 & ~(uint32_t)R88E_TXDW2_AGGBK) | R88E_TXDW2_AGGEN;
    else
        txdw1 = (txdw1 & ~(uint32_t)R92C_TXDW1_AGGBK) | R92C_TXDW1_AGGEN;

    put32(w1, txdw1);
    put32(w2, RW(txdw2, R92C_TXDW2_AMPDU_DEN, density & 7));
    put32(w6, RW(get32(w6), R92C_TXDW6_MAX_AGG, max_agg & 0x1F));
    put16(descriptor + 2 * R92C_TXDESC_SUMOFFSET, 0);
    checksum(descriptor);
}

bool rtl8xxxu_tx_is_eapol(const uint8_t *frame, size_t length)
{
    if(length < 24 || ((frame[0] >> 2) & 3) != 2) return false;

    // After the header, with QoS Control, and the CCMP header of a protected frame: LLC/SNAP's EtherType, 888E.
    size_t at = 24 + (frame[0] & 0x80 ? 2 : 0) + (frame[1] & 0x40 ? 8 : 0) + 6;

    return length >= at + 2 && frame[at] == 0x88 && frame[at + 1] == 0x8E;
}

void rtl8xxxu_tx_encrypt(uint8_t *descriptor)
{
    uint8_t *w1    = descriptor + offsetof(struct r92c_tx_desc_usb, txdw1);
    uint32_t txdw1 = (uint32_t)w1[0] | (uint32_t)w1[1] << 8 | (uint32_t)w1[2] << 16 | (uint32_t)w1[3] << 24;

    // The checksum is reckoned with its own word at zero, as urtwn_tx() reckons it on a descriptor just filled.
    put32(w1, RW(txdw1, R92C_TXDW1_CIPHER, R92C_TXDW1_CIPHER_AES));
    put16(descriptor + 2 * R92C_TXDESC_SUMOFFSET, 0);
    checksum(descriptor);
}

unsigned rtl8xxxu_tx_pipe(unsigned ntx, unsigned ac)
{
    switch(ac)
    {
        case RTL8XXXU_AC_BK:
        case RTL8XXXU_AC_BE:
            return ntx == 3 ? 2 : ntx == 2 ? 1 : 0;
        case RTL8XXXU_AC_VI:
            return ntx == 3 ? 1 : 0;
        default:
            // Voice, and management frames: always the highest priority.
            return 0;
    }
}
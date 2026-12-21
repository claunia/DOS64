// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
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
 * @file tx.c
 * @brief RTL8XXXU.SYS: the transmit descriptor of a frame sent, and the bulk OUT endpoint it goes by.
 *
 * Ported from OpenBSD's if_urtwn.c (1.115), ISC license: urtwn_tx_fill_desc()'s descriptors, for a frame that is not
 * unicast data, which goes in the management queue at a rate the driver chooses, and for a unicast data frame, which
 * goes in the best effort queue to the BSS's MAC ID; their checksum as urtwn_tx() reckons it, and urtwn_open_pipes()'s
 * mapping of the access categories to the bulk OUT endpoints. A data frame is sent at the rate the 802.11 layer gives,
 * as urtwn's RTL8188E branch sends at AMRR's, rather than at the firmware's rate adaptation; that branch's MAC ID and
 * aggregation break are the RTL8188E's. A protected data frame of the CCMP key in the CAM has the descriptor's CIPHER
 * of AES, as urtwn_tx_fill_desc() sets it, for the chip to encrypt. RTS and CTS protection, the RTL8188E's reports of
 * frames sent for AMRR and the RTL8192E's descriptor are left out. Nothing here touches the device, so the host's unit
 * tests compile it.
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
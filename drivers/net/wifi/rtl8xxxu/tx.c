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
 * Ported from OpenBSD's if_urtwn.c (1.115), ISC license: urtwn_tx_fill_desc()'s descriptor for a frame that is not
 * unicast data, which goes in the management queue at a rate the driver chooses, its checksum as urtwn_tx() reckons
 * it, and urtwn_open_pipes()'s mapping of the access categories to the bulk OUT endpoints. Data frames, their rate
 * adaptation and protection, encryption (CCMP's header) and the RTL8188E's and RTL8192E's descriptors are left out
 * until the 802.11 layer joins networks. Nothing here touches the device, so the host's unit tests compile it.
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

    // The checksum: the descriptor's 16-bit words, exclusive-ored.
    uint16_t sum = 0;

    for(unsigned i = 0; i < R92C_TXDESC_SUMSIZE / 2; i++)
        sum ^= (uint16_t)(descriptor[2 * i] | descriptor[2 * i + 1] << 8);

    put16(descriptor + 2 * R92C_TXDESC_SUMOFFSET, sum);
    return RTL8XXXU_TX_DESCRIPTOR;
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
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
 * the chip packs in a transfer, urtwn_rx_frame()'s checks of each, and rtwn_get_rssi() for the RTL8192C. OpenBSD's
 * hardware decryption, its radiotap header and its average of the signal for the firmware are left out. Nothing here
 * touches the device, so the host's unit tests compile it.
 */

#include "rtl8xxxu.h"

#define DESCRIPTOR 24   ///< sizeof(struct r92c_rx_desc_usb).
#define ALIGNMENT  127  ///< Each frame of a transfer starts 128 bytes aligned.
#define SHORTEST   10   ///< The shortest 802.11 frame, an ACK: frame control, duration, address, FCS.

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int8_t rtl8xxxu_rssi(uint8_t rate, const uint8_t *phy_status, bool cck_high_power)
{
    static const int8_t cckoff[] = {16, -12, -26, -46};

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

unsigned rtl8xxxu_rx_transfer(const uint8_t *data, uint32_t length, bool cck_high_power, rtl8xxxu_rx_handler handler,
                              void *context, rtl8xxxu_rx_stats *stats)
{
    unsigned handed = 0;

    stats->transfers++;

    if(length < DESCRIPTOR)
    {
        stats->truncated++;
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

        if(rxdw0 & R92C_RXDW0_CRCERR)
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
            };

            // The PHY status comes before the frame, when the chip adds it.
            if(infosz >= 8 && rxdw0 & R92C_RXDW0_PHYST)
            {
                frame.rssi_known = true;
                frame.rssi       = rtl8xxxu_rssi(frame.rate, data + DESCRIPTOR, cck_high_power);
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
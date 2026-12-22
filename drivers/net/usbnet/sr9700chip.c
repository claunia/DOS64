// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file sr9700chip.c
 * @brief SR9700.SYS: the SR9700's start, its receiver, and its frames' headers on the bulk endpoints.
 *
 * Nothing here touches the device but through an sr9700_bus, so the host's unit tests compile it.
 */

#include <string.h>

#include "sr9700.h"

#define RESET_WAIT_MS   1   ///< Between two looks at the reset bit.
#define RESET_TRIES     50  ///< Looks at the reset bit before the chip is given up.
#define PHY_RESET_MS    20  ///< How long the PHY's reset is held.
#define PHY_SETTLE_MS   2   ///< How long the PHY is let settle after it.
#define ETHERNET_HEADER 14
#define ETHERNET_MAX    1514  ///< The longest frame, without its CRC.

sr9700_start_result sr9700_start(const sr9700_bus *bus, uint8_t mac[6])
{
    if(bus->write1(bus->context, SR9700_NCR, SR9700_NCR_RESET) < 0) return SR9700_NO_RESET;

    // The chip clears the bit once its reset is done, in microseconds; it is looked at each millisecond.
    uint8_t ncr = SR9700_NCR_RESET;

    for(unsigned i = 0; i < RESET_TRIES && (ncr & SR9700_NCR_RESET); i++)
    {
        bus->sleep(bus->context, RESET_WAIT_MS);

        if(bus->read(bus->context, SR9700_NCR, &ncr, 1) != 1) ncr = SR9700_NCR_RESET;
    }

    if(ncr & SR9700_NCR_RESET) return SR9700_STILL_RESET;

    if(bus->read(bus->context, SR9700_PAR, mac, 6) != 6) return SR9700_NO_ADDRESS;

    if(bus->write1(bus->context, SR9700_PRR, SR9700_PRR_RESET) < 0) return SR9700_NO_PHY;

    bus->sleep(bus->context, PHY_RESET_MS);

    if(bus->write1(bus->context, SR9700_PRR, 0) < 0) return SR9700_NO_PHY;

    bus->sleep(bus->context, PHY_SETTLE_MS);
    return SR9700_STARTED;
}

bool sr9700_set_address(const sr9700_bus *bus, const uint8_t mac[6])
{ return bus->write(bus->context, SR9700_PAR, mac, 6) == 6; }

uint8_t sr9700_receive_control(bool promiscuous, bool all_multicast)
{
    uint8_t rcr = SR9700_RCR_ENABLE | SR9700_RCR_NO_CRC | SR9700_RCR_NO_LONG;

    if(promiscuous) rcr |= SR9700_RCR_PROMISC;

    if(all_multicast) rcr |= SR9700_RCR_ALL;

    return rcr;
}

bool sr9700_set_receiver(const sr9700_bus *bus, bool promiscuous, bool all_multicast)
{ return bus->write1(bus->context, SR9700_RCR, sr9700_receive_control(promiscuous, all_multicast)) >= 0; }

void sr9700_unpack(const uint8_t *data, uint32_t length, sr9700_frame_fn fn, void *context, sr9700_rx_counts *counts)
{
    uint32_t at = 0;

    while(length - at > SR9700_RX_HEADER)
    {
        uint8_t  status = data[at];
        uint32_t size   = (uint32_t)(data[at + 1] | data[at + 2] << 8);  // The frame and its CRC.

        if(!(status & SR9700_RSR_FRAME))
        {
            counts->lost++;
            return;
        }

        if(size > length - at - SR9700_RX_HEADER)
        {
            // Past the transfer's end: the rest is given up.
            counts->errors++;
            counts->length_errors++;
            return;
        }

        const uint8_t *frame = data + at + SR9700_RX_HEADER;

        if(status & SR9700_RSR_CRC)
        {
            counts->errors++;
            counts->crc_errors++;
        }
        else if(status & SR9700_RSR_FIFO)
        {
            counts->errors++;
            counts->fifo_errors++;
        }
        else if(status & SR9700_RSR_ALIGNMENT)
            counts->errors++;
        else if(size < ETHERNET_HEADER + SR9700_CRC || size - SR9700_CRC > ETHERNET_MAX)
        {
            counts->errors++;
            counts->length_errors++;
        }
        else
            fn(context, frame, size - SR9700_CRC);

        at += SR9700_RX_HEADER + size;
    }
}

uint32_t sr9700_pack(uint8_t *out, uint32_t room, const uint8_t *frame, uint32_t length, uint16_t max_packet)
{
    uint32_t transfer = SR9700_TX_HEADER + length;
    uint32_t told     = length;

    // A transfer of whole packets would need a zero-length one after it: a byte more ends it instead.
    if(max_packet && transfer % max_packet == 0)
    {
        transfer++;
        told++;
    }

    if(length == 0 || transfer > room || told > 0xFFFF) return 0;

    out[0] = (uint8_t)told;
    out[1] = (uint8_t)(told >> 8);
    memcpy(out + SR9700_TX_HEADER, frame, length);

    if(told > length) out[SR9700_TX_HEADER + length] = 0;

    return transfer;
}

bool sr9700_status(const uint8_t *data, uint32_t length, uint8_t *nsr)
{
    if(length < SR9700_STATUS_LENGTH) return false;

    *nsr = data[0];
    return true;
}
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
 * @file iso.c
 * @brief Isochronous streams' schedule, and each host controller's isochronous descriptors (D347).
 *
 * Written from the xHCI 1.2, EHCI 1.0, OHCI 1.0a and UHCI 1.1 specifications.
 */

#include "iso.h"

#define SPEED_HIGH 3  ///< core.h's USB_SPEED_HIGH; SuperSpeed's IDs are above it.

uint32_t iso_interval(uint8_t speed, uint8_t interval)
{
    uint32_t exponent = interval ? interval - 1u : 0;

    if(exponent > 15) exponent = 15;

    return speed >= SPEED_HIGH ? 1u << exponent : 8u << exponent;
}

uint64_t iso_frame_extend(uint64_t last, uint32_t counter, unsigned bits)
{
    uint64_t mask = (1ULL << bits) - 1;

    return last + ((counter - last) & mask);
}

uint64_t iso_schedule(iso_clock *clock, uint64_t earliest)
{
    uint64_t interval = clock->interval ? clock->interval : 1;
    uint64_t at       = clock->next;

    if(at < earliest) at = (earliest + interval - 1) / interval * interval;

    clock->next = at + interval;
    return at;
}

uint32_t iso_xhci_control(uint32_t length, uint16_t max_packet, uint8_t max_burst, bool in)
{
    uint32_t packet = max_packet ? max_packet : 1;
    uint32_t count  = length ? (length + packet - 1) / packet : 1;  // TDPC: a TD of no bytes is still one packet.
    uint32_t burst  = max_burst + 1u;
    uint32_t bursts = (count + burst - 1) / burst;  // TBC is this less one.
    uint32_t last   = count % burst ? count % burst - 1 : max_burst;

    return ISO_XHCI_SIA | (last & 15) << 16 | ISO_XHCI_TRB_ISOCH << 10 | ((bursts - 1) & 3) << 7 | 1u << 5 |
           (in ? 1u << 2 : 0);
}

void iso_itd_setup(uint32_t itd[ISO_ITD_DWORDS], uint8_t address, uint8_t endpoint, bool in, uint16_t max_packet,
                   uint8_t mult, uint64_t physical)
{
    for(unsigned t = 1; t <= 8; t++) itd[t] = 0;

    for(unsigned p = 0; p < 7; p++)
    {
        uint64_t page = (physical & ~(uint64_t)0xFFF) + p * 0x1000ULL;

        itd[9 + p]  = (uint32_t)page;
        itd[16 + p] = (uint32_t)(page >> 32);
    }

    itd[9] |= (uint32_t)(endpoint & 15) << 8 | (address & 0x7F);
    itd[10] |= (in ? 1u << 11 : 0) | (max_packet & 0x7FF);
    itd[11] |= mult < 1 ? 1 : mult > 3 ? 3 : mult;
}

uint32_t iso_itd_transaction(uint32_t offset, uint32_t length, bool ioc)
{ return ISO_ITD_ACTIVE | (length & 0xFFF) << 16 | (ioc ? 1u << 15 : 0) | (offset >> 12 & 7) << 12 | (offset & 0xFFF); }

bool iso_itd_result(uint32_t transaction, uint32_t *length)
{
    *length = transaction >> 16 & 0xFFF;
    return !(transaction & ISO_ITD_ERRORS);
}

void iso_sitd_fill(uint32_t sitd[ISO_SITD_DWORDS], uint8_t address, uint8_t endpoint, bool in, uint8_t hub,
                   uint8_t port, uint64_t physical, uint32_t length)
{
    uint32_t splits = length ? (length + 187) / 188 : 1;  // A start split carries 188 bytes at most.
    uint64_t page1  = (physical & ~(uint64_t)0xFFF) + 0x1000;

    if(length > 1023) length = 1023;
    if(splits > 6) splits = 6;

    sitd[1] = (in ? 1u << 31 : 0) | (uint32_t)(port & 0x7F) << 24 | (uint32_t)(hub & 0x7F) << 16 |
              (uint32_t)(endpoint & 15) << 8 | (address & 0x7F);

    // IN: a start split in microframe 0, complete splits in 2 to 7; OUT: a start split for each part, from 0 on.
    sitd[2] = in ? 0xFCu << 8 | 0x01 : (1u << splits) - 1;
    sitd[4] = (uint32_t)physical;

    // OUT: the transaction position, all of it in one split, or its beginning, and the count of splits.
    sitd[5] = (uint32_t)page1 | (in ? 0 : (splits > 1 ? 1u << 3 : 0) | splits);
    sitd[6] = 1;  // No back pointer.
    sitd[7] = (uint32_t)(physical >> 32);
    sitd[8] = (uint32_t)(page1 >> 32);
    sitd[3] = length << 16 | ISO_SITD_ACTIVE;
}

bool iso_sitd_result(const uint32_t sitd[ISO_SITD_DWORDS], uint32_t asked, uint32_t *length)
{
    uint32_t left = sitd[3] >> 16 & 0x3FF;

    *length = left < asked ? asked - left : 0;
    return !(sitd[3] & ISO_SITD_ERRORS);
}

#define OHCI_NOT_ACCESSED  0xEu  ///< 1110b and 1111b: the controller has not written the condition code.
#define OHCI_DATA_UNDERRUN 9u

void iso_ohci_fill(uint32_t td[ISO_OHCI_TD_DWORDS], uint16_t frame, uint32_t physical, uint32_t length, uint32_t next)
{
    // One frame (FrameCount 0), no interrupt (DelayInterrupt 7): the driver looks at the TDs.
    td[0] = 0xFu << 28 | 7u << 21 | frame;
    td[1] = physical & ~0xFFFu;
    td[2] = next;
    td[3] = physical + length - 1;  // BufferEnd: a packet that crosses a page boundary ends in the next page.
    td[4] = OHCI_NOT_ACCESSED << 12 | (physical & 0xFFF);
    td[5] = td[6] = td[7] = 0;
}

bool iso_ohci_retired(const uint32_t td[ISO_OHCI_TD_DWORDS]) { return td[0] >> 28 < OHCI_NOT_ACCESSED; }

bool iso_ohci_result(const uint32_t td[ISO_OHCI_TD_DWORDS], bool in, uint32_t asked, uint32_t *length)
{
    uint32_t psw  = td[4] & 0xFFFF;
    uint32_t code = psw >> 12;

    *length = in ? psw & 0x7FF : asked;

    if(code == 0 || (in && code == OHCI_DATA_UNDERRUN)) return true;

    *length = 0;
    return false;
}

#define UHCI_ACTIVE 0x00800000u
#define UHCI_IOS    0x02000000u
#define UHCI_FAILED 0x00760000u  ///< Bit stuffing, CRC or timeout, babble, data buffer and stall errors.

uint32_t iso_uhci_status(void) { return UHCI_IOS | UHCI_ACTIVE | 0x7FF; }

uint32_t iso_uhci_token(uint8_t address, uint8_t endpoint, bool in, uint32_t length)
{
    return ((length - 1) & 0x7FF) << 21 | (uint32_t)(endpoint & 15) << 15 | (uint32_t)(address & 0x7F) << 8 |
           (in ? 0x69u : 0xE1u);
}

bool iso_uhci_result(uint32_t status, uint32_t *length)
{
    *length = (status + 1) & 0x7FF;
    return !(status & UHCI_FAILED);
}
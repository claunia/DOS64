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
 * @file iso.h
 * @brief Isochronous streams: their schedule, and the descriptors of each host controller that carry them (D347).
 *
 * What the four host controller drivers share for isochronous transfers and what touches no controller, tested on the
 * host: a stream's service interval, the (micro)frame each packet goes in, a controller's frame counter made 64 bits
 * long, and the fields of xHCI's Isoch TRBs, EHCI's iTDs and siTDs, OHCI's isochronous TDs and UHCI's isochronous TDs,
 * built from and read back into plain values.
 */

#ifndef DOS64_DRIVERS_USB_ISO_H
#define DOS64_DRIVERS_USB_ISO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * An isochronous endpoint's service interval in microframes, from its bInterval at @p speed (core.h's USB_SPEED_*,
     * xHCI's port speed IDs: 1 full, 3 high, 4 and above SuperSpeed): 2^(bInterval - 1) frames of 8 microframes at full
     * speed, 2^(bInterval - 1) microframes at high speed and above.
     * bInterval is taken from 1 to 16; 0 counts as 1.
     */
    uint32_t iso_interval(uint8_t speed, uint8_t interval);

    /**
     * Extends a controller's frame counter of @p bits bits, just read as @p counter, to 64 bits, from @p last, the
     * value it extended last: the counter must be read at least once each time it wraps.
     */
    uint64_t iso_frame_extend(uint64_t last, uint32_t counter, unsigned bits);

    /** Where a stream's packets go, in the (micro)frames of the controller's schedule. */
    typedef struct
    {
        uint64_t next;      ///< The (micro)frame after the last packet queued; 0 before the first.
        uint32_t interval;  ///< Between two packets, at least 1.
    } iso_clock;

    /**
     * The (micro)frame of a stream's next packet, which the clock then moves past: one interval after the last one
     * queued, or, when that is before @p earliest, the first (micro)frame the controller can still be given, the first
     * multiple of the interval from @p earliest on. A stream that fell behind starts again there.
     */
    uint64_t iso_schedule(iso_clock *clock, uint64_t earliest);

    /// xHCI's Isoch TRB (xHCI 1.2, 6.4.1.3).

#define ISO_XHCI_TRB_ISOCH 5u
#define ISO_XHCI_SIA       (1u << 31)  ///< Start Isoch ASAP: one interval after the endpoint's last TD.

    /**
     * The control dword of an Isoch TRB of one packet of @p length bytes (its own TD, of one TRB), started as soon as
     * possible, with an event at its end, for an endpoint of @p max_packet bytes a packet and @p max_burst more packets
     * in a burst (SuperSpeed's bMaxBurst, or a high speed endpoint's extra transactions): its Transfer Burst Count and
     * its Transfer Last Burst Packet Count. Its cycle bit is left 0.
     */
    uint32_t iso_xhci_control(uint32_t length, uint16_t max_packet, uint8_t max_burst, bool in);

    /// EHCI's iTD (EHCI 1.0, 3.3) and siTD (3.4), in dwords.

#define ISO_ITD_DWORDS  23  ///< With the extended buffer pointers of 64-bit controllers.
#define ISO_SITD_DWORDS 9

#define ISO_ITD_ACTIVE  (1u << 31)
#define ISO_ITD_ERRORS  (7u << 28)  ///< Data buffer error, babble, transaction error.
#define ISO_SITD_ACTIVE (1u << 7)
#define ISO_SITD_ERRORS 0x7Cu  ///< ERR, data buffer error, babble, transaction error, missed microframe.

    /**
     * Sets up iTD @p itd for an endpoint: the device's @p address, endpoint number @p endpoint, its direction, its
     * packet size @p max_packet and @p mult transactions a microframe (1 to 3), and its buffer: up to seven pages from
     * @p physical, page aligned. The transactions are left inactive, and the next link pointer as it is.
     */
    void iso_itd_setup(uint32_t itd[ISO_ITD_DWORDS], uint8_t address, uint8_t endpoint, bool in, uint16_t max_packet,
                       uint8_t mult, uint64_t physical);

    /**
     * The status and control dword of a transaction of an iTD: @p length bytes at @p offset bytes into its buffer,
     * which may cross into the next page, active, with an interrupt on its completion when @p ioc.
     */
    uint32_t iso_itd_transaction(uint32_t offset, uint32_t length, bool ioc);

    /**
     * What an iTD's transaction moved, once inactive: the bytes in @p length (an IN's received, an OUT's sent) and
     * whether it went without an error.
     */
    bool iso_itd_result(uint32_t transaction, uint32_t *length);

    /**
     * Fills siTD @p sitd for a full speed endpoint behind a high speed hub's transaction translator, at the hub's
     * address
     * @p hub and port @p port, for one packet of @p length bytes from @p physical, active, its back pointer invalid: an
     * OUT's start splits in microframes 0 onwards, one each 188 bytes; an IN's start split in microframe 0 and its
     * complete splits in microframes 2 to 7. The next link pointer is left as it is.
     */
    void iso_sitd_fill(uint32_t sitd[ISO_SITD_DWORDS], uint8_t address, uint8_t endpoint, bool in, uint8_t hub,
                       uint8_t port, uint64_t physical, uint32_t length);

    /** What an siTD moved, once inactive: the bytes in @p length of the @p asked, and whether it went without an error.
     */
    bool iso_sitd_result(const uint32_t sitd[ISO_SITD_DWORDS], uint32_t asked, uint32_t *length);

    /// OHCI's isochronous TD (OHCI 1.0a, 4.3.2), of one packet here.

#define ISO_OHCI_TD_DWORDS 8
#define ISO_OHCI_ED_FORMAT (1u << 15)  ///< F: the endpoint's TDs are isochronous.

    /**
     * Fills isochronous TD @p td with one packet of @p length bytes from @p physical, in frame @p frame (the low 16
     * bits of the frame number), not accessed yet; its NextTD is @p next. A packet may cross one page boundary.
     */
    void iso_ohci_fill(uint32_t td[ISO_OHCI_TD_DWORDS], uint16_t frame, uint32_t physical, uint32_t length,
                       uint32_t next);

    /** Whether the controller has retired the TD. */
    bool iso_ohci_retired(const uint32_t td[ISO_OHCI_TD_DWORDS]);

    /**
     * What a retired TD's packet moved: the bytes in @p length (an IN's received, an OUT's @p asked), and whether it
     * went without an error; an IN shorter than asked (data underrun) is no error.
     */
    bool iso_ohci_result(const uint32_t td[ISO_OHCI_TD_DWORDS], bool in, uint32_t asked, uint32_t *length);

    /// UHCI's isochronous TD (UHCI 1.1, 3.2).

    /** A TD's control and status dword: isochronous, active, at full speed. */
    uint32_t iso_uhci_status(void);

    /** A TD's token: @p length bytes, to or from endpoint @p endpoint of the device at @p address. */
    uint32_t iso_uhci_token(uint8_t address, uint8_t endpoint, bool in, uint32_t length);

    /** What an inactive TD moved: the bytes in @p length, and whether it went without an error. */
    bool iso_uhci_result(uint32_t status, uint32_t *length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_USB_ISO_H
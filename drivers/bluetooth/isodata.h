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
 * @file isodata.h
 * @brief LE's isochronous channels as HCI carries them, what touches no controller (D386): ISO data packets built,
 * cut and put together, and the return parameters of the commands the kernel watches.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 4, part E, 5.4.5 (HCI ISO Data packets), 7.8.2 (LE Read
 * Buffer Size [v2]) and 7.8.97 (LE Set CIG Parameters). Over USB, ISO data goes on the bulk endpoints, as ACL data
 * does (volume 4, part B): the host tells the two apart by their connection handles, a CIS's being those LE Set CIG
 * Parameters returned.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_ISODATA_H
#define DOS64_DRIVERS_BLUETOOTH_ISODATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define ISO_HEADER     4     ///< The handle, the PB and TS flags, and the data load's length.
#define ISO_SDU_HEADER 4     ///< The packet sequence number and the SDU's length, in an SDU's first packet.
#define ISO_TIMESTAMP  4     ///< The time stamp before them, when the TS flag says.
#define ISO_SDU_MAX    1024  ///< An SDU put together at most.

/// The PB flag: the packet's place in its SDU.
#define ISO_PB_FIRST    0
#define ISO_PB_CONTINUE 1
#define ISO_PB_COMPLETE 2
#define ISO_PB_LAST     3

/// The Packet Status Flag of an SDU received.
#define ISO_STATUS_VALID   0
#define ISO_STATUS_INVALID 1  ///< Possibly invalid: some of it may be wrong.
#define ISO_STATUS_LOST    2  ///< Lost: no data.

#define ISO_CIS_MAX 8  ///< CISes of a CIG the kernel follows.

    /** An ISO data packet taken apart. */
    typedef struct
    {
        uint16_t       handle;
        uint8_t        boundary;  ///< ISO_PB_*.
        bool           has_timestamp;
        uint32_t       timestamp;   ///< In microseconds, when it has one.
        uint16_t       sequence;    ///< First and complete packets only.
        uint16_t       sdu_length;  ///< First and complete packets only: the whole SDU's.
        uint8_t        status;      ///< ISO_STATUS_*, first and complete packets only.
        const uint8_t *data;
        size_t         length;
    } iso_packet;

    /** An SDU being put together from its packets. */
    typedef struct
    {
        bool     active;
        uint16_t sequence, expected;
        uint8_t  status;
        uint32_t timestamp;
        bool     has_timestamp;
        size_t   length;
        uint8_t  sdu[ISO_SDU_MAX];
    } iso_reassembly;

    /** The connection handle of an ISO data packet, its first 12 bits: false when it is too short to have one. */
    bool iso_packet_handle(const uint8_t *packet, size_t length, uint16_t *handle);

    /** Takes an ISO data packet apart: false when it is malformed (lengths that do not agree, RFU bits set). */
    bool iso_parse(const uint8_t *packet, size_t length, iso_packet *out);

    /**
     * Writes into @p out the next ISO data packet of an SDU of @p length bytes, from @p offset, no longer than @p mtu
     * bytes of data load (the controller's ISO_Data_Packet_Length): the bytes of the SDU it carries; *@p size is the
     * packet's, its header included. The first packet carries @p sequence and the SDU's length; with no time stamp.
     * @p out must hold ISO_HEADER + @p mtu bytes.
     */
    size_t iso_fragment(uint8_t *out, size_t *size, uint16_t handle, uint16_t sequence, const uint8_t *sdu,
                        size_t length, size_t offset, size_t mtu);

    /**
     * Adds a packet to an SDU being put together: true when it ends one, which is then in @p r (its status, sequence
     * and bytes). A packet out of place drops what was being put together, as does an SDU too long or whose packets
     * do not add up to its length, which is then given as lost.
     */
    bool iso_reassemble(iso_reassembly *r, const iso_packet *p);

    /**
     * LE Read Buffer Size [v2]'s return parameters after the status: LE's ACL buffers and ISO's, @p iso_packets 0
     * when the controller has none. False when they are too short.
     */
    bool iso_buffer_size(const uint8_t *reply, size_t length, uint16_t *le_mtu, uint8_t *le_packets, uint16_t *iso_mtu,
                         uint8_t *iso_packets);

    /**
     * LE Set CIG Parameters' return parameters after the status: the CIG and its CISes' handles, at most @p max: their
     * count, or -1 when malformed.
     */
    int iso_cig_handles(const uint8_t *reply, size_t length, uint8_t *cig, uint16_t *handles, int max);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_ISODATA_H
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
 * @file link.h
 * @brief FILELINK's link: DR DOS 6's frames, acknowledgements and resynchronization over a serial cable.
 *
 * A frame is SOH, a sequence number, a command, the payload's length (big-endian), the payload, and the CRC-16 of
 * XMODEM (big-endian) of everything after the SOH. The receiver answers each frame with ACK, or NAK when it is broken
 * or a byte of it does not come in time; the sender sends it again until it is acknowledged. A frame whose sequence
 * number is below the one expected, or more than 100 above, is acknowledged and dropped, as it was sent again when
 * an ACK was lost. Three SYNs connect: the slave starts its numbers again and acknowledges them; a master that gets
 * them has lost its slave. Six SYNs end a session (D245).
 */

#ifndef FILELINK_LINK_H
#define FILELINK_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FL_SOH 0x01
#define FL_ACK 0x06
#define FL_NAK 0x15
#define FL_SYN 0x16

#define FL_DATA_MAX 0x800  ///< The most a payload has: DR DOS 6's FILELINK does not take more.

#define FL_BYTE_WAIT    4300   ///< Milliseconds the next byte of a frame is waited for.
#define FL_ANSWER_WAIT  16200  ///< Milliseconds the answer to a frame is waited for.
#define FL_CONNECT_WAIT 2200   ///< Milliseconds the answer to the SYNs is waited for.
#define FL_WINDOW       100    ///< How far above the expected sequence number a frame is still taken.

/** What fl_io's read gives besides a byte. */
#define FL_TIMEOUT (-1)
#define FL_BREAK   (-2)  ///< The user pressed Ctrl-C: the link gives up.

    /** The cable: how the link reads and writes the serial port. */
    typedef struct
    {
        /** A byte, FL_TIMEOUT after @p milliseconds without one, or FL_BREAK. 0 milliseconds does not wait. */
        int (*read)(void *context, uint32_t milliseconds);
        void (*write)(void *context, const uint8_t *bytes, size_t length);
        void *context;
    } fl_io;

    typedef enum
    {
        FL_OK,      ///< Sent and acknowledged, or received.
        FL_RESYNC,  ///< The slave got three SYNs: its master started again, and whatever it did is abandoned.
        FL_LOST,    ///< The master got three SYNs: its slave ended.
        FL_BROKEN   ///< Ctrl-C.
    } fl_status;

    typedef struct
    {
        fl_io    io;
        bool     slave;
        uint8_t  sent;      ///< The sequence number of the next frame sent.
        uint8_t  expected;  ///< The sequence number of the next frame received.
        uint8_t  command;   ///< The frame fl_receive() took: its command, its length and its payload.
        uint16_t length;
        uint8_t  data[FL_DATA_MAX];
    } fl_link;

    /** CRC-16/XMODEM of @p length bytes, from @p crc. */
    uint16_t fl_crc(uint16_t crc, const uint8_t *bytes, size_t length);

    /** Writes a frame to @p out, which takes FL_DATA_MAX + 7 bytes; returns its length. */
    size_t fl_frame(uint8_t sequence, uint8_t command, const void *data, uint16_t length, uint8_t *out);

    void fl_init(fl_link *link, fl_io io, bool slave);

    /** Reads and drops what has come in. */
    void fl_drain(fl_link *link);

    /** Sends a frame until it is acknowledged. */
    fl_status fl_send(fl_link *link, uint8_t command, const void *data, uint16_t length);

    /** Waits for the next frame, as long as it takes; its command, length and payload are in @p link. */
    fl_status fl_receive(fl_link *link);

    /** The master's call to its slave: three SYNs, and true when they are acknowledged. */
    bool fl_connect(fl_link *link);

    /** The end of a session: six SYNs. */
    void fl_hang_up(fl_link *link);

#ifdef __cplusplus
}
#endif

#endif
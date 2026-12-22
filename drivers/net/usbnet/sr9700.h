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
 * @file sr9700.h
 * @brief SR9700.SYS: CoreChip's SR9700, its registers, and what the driver does with them away from the device.
 *
 * sr9700chip.c holds what touches the chip only through its registers, given as a bus of three requests, and the
 * frames' headers on its bulk endpoints, so that the host's unit tests compile it; sr9700.c is the module, on the USB
 * network common part.
 */

#ifndef DOS64_SR9700_H
#define DOS64_SR9700_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** The vendor requests on endpoint 0: registers read, registers written, and one register written from wValue. */
#define SR9700_READ_REGISTERS  0x00
#define SR9700_WRITE_REGISTERS 0x01
#define SR9700_WRITE_REGISTER  0x03

/** The registers the driver uses, and their bits. */
#define SR9700_NCR         0x00  ///< Network control.
#define SR9700_NCR_RESET   0x01  ///< A software reset, which the chip clears when it is done.
#define SR9700_NSR         0x01  ///< Network status.
#define SR9700_NSR_LINK    0x40  ///< The link is up.
#define SR9700_RCR         0x05  ///< Receive control.
#define SR9700_RCR_ENABLE  0x01
#define SR9700_RCR_PROMISC 0x02  ///< Every frame, whatever its destination.
#define SR9700_RCR_ALL     0x08  ///< Every multicast frame: the chip has no multicast filter.
#define SR9700_RCR_NO_CRC  0x10  ///< Frames with a wrong CRC are discarded.
#define SR9700_RCR_NO_LONG 0x20  ///< Frames longer than 1522 bytes are discarded.
#define SR9700_PAR         0x10  ///< 6 bytes: the station address, which the chip loads from its EEPROM.
#define SR9700_PRR         0x1F  ///< The PHY's reset.
#define SR9700_PRR_RESET   0x01

/** A received frame's status, the first byte of its header, and its bits. */
#define SR9700_RSR_FIFO      0x01  ///< The receive FIFO overflowed.
#define SR9700_RSR_CRC       0x02  ///< A wrong CRC.
#define SR9700_RSR_ALIGNMENT 0x04  ///< An alignment error.
#define SR9700_RSR_FRAME     0x40  ///< Set in the status of every frame the chip passes on.
#define SR9700_RX_HEADER     3     ///< The status, and the frame's length with its CRC, 2 bytes.
#define SR9700_CRC           4     ///< The CRC each received frame keeps.
#define SR9700_TX_HEADER     2     ///< The frame's length, 2 bytes.

/** The interrupt IN endpoint's status: the network status register first, then 7 others the driver does not use. */
#define SR9700_STATUS_LENGTH 8

    /** The chip's control requests, which the module makes on the device and the unit tests on a fake. */
    typedef struct
    {
        void *context;

        /// Reads @p length registers from @p reg on: the bytes read, or a negative number.
        int (*read)(void *context, uint8_t reg, void *data, uint16_t length);

        /// Writes @p length registers from @p reg on: the bytes written, or a negative number.
        int (*write)(void *context, uint8_t reg, const void *data, uint16_t length);

        /// Writes one register from the request's wValue, with no data: 0, or a negative number.
        int (*write1)(void *context, uint8_t reg, uint8_t value);

        /// Waits @p ms milliseconds.
        void (*sleep)(void *context, unsigned ms);
    } sr9700_bus;

    /** Why the chip did not start. */
    typedef enum
    {
        SR9700_STARTED = 0,
        SR9700_NO_RESET,     ///< The reset cannot be asked for.
        SR9700_STILL_RESET,  ///< The chip has not left its reset.
        SR9700_NO_ADDRESS,   ///< The station address cannot be read.
        SR9700_NO_PHY,       ///< The PHY's reset cannot be asked for.
    } sr9700_start_result;

    /**
     * Starts the chip: resets it, waits for it to leave its reset, reads its address into @p mac and resets its PHY.
     * The receiver is started by sr9700_set_receiver() afterwards.
     */
    sr9700_start_result sr9700_start(const sr9700_bus *bus, uint8_t mac[6]);

    /** Writes the station address the chip takes frames for: true when it took it. */
    bool sr9700_set_address(const sr9700_bus *bus, const uint8_t mac[6]);

    /** The receive control register: on, without bad frames, with every multicast frame and, if asked, every frame. */
    uint8_t sr9700_receive_control(bool promiscuous, bool all_multicast);

    /** Starts the receiver with sr9700_receive_control(): true when the chip took it. */
    bool sr9700_set_receiver(const sr9700_bus *bus, bool promiscuous, bool all_multicast);

    /** What sr9700_unpack() found wrong in a transfer. */
    typedef struct
    {
        uint32_t errors;         ///< Frames not passed on, for any reason below.
        uint32_t crc_errors;     ///< Frames with a wrong CRC.
        uint32_t fifo_errors;    ///< Frames of an overflowed FIFO.
        uint32_t length_errors;  ///< Frames too short, too long, or past the transfer's end.
        uint32_t lost;           ///< Transfers whose rest was not a frame, and were given up.
    } sr9700_rx_counts;

    /** Each frame sr9700_unpack() finds: its bytes without its CRC. */
    typedef void (*sr9700_frame_fn)(void *context, const uint8_t *frame, uint32_t length);

    /**
     * Takes the frames out of a bulk IN transfer: each one behind its 3-byte header, its status and its length with its
     * CRC, and followed by its CRC, one after another. A status without its frame bit means the rest is not a frame,
     * and is given up.
     */
    void sr9700_unpack(const uint8_t *data, uint32_t length, sr9700_frame_fn fn, void *context,
                       sr9700_rx_counts *counts);

    /**
     * Puts @p frame of @p length bytes in @p out, which has @p room bytes, behind its 2-byte length: the transfer's
     * length, or 0 when it does not fit. A transfer that would be a whole number of @p max_packet bytes gets a byte
     * more, which the length counts, so that the chip sees its end without a zero-length packet.
     */
    uint32_t sr9700_pack(uint8_t *out, uint32_t room, const uint8_t *frame, uint32_t length, uint16_t max_packet);

    /** From the interrupt endpoint's status of @p length bytes: true with the network status in @p nsr. */
    bool sr9700_status(const uint8_t *data, uint32_t length, uint8_t *nsr);

#ifdef __cplusplus
}
#endif

#endif
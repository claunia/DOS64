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
 * @file spp.h
 * @brief BTCOM.SYS's Serial Port Profile, its pure half (D385): a COM port's line settings as RFCOMM's Remote Port
 * Negotiation, its modem lines as RFCOMM's modem status, its breaks, and the profile's SDP record, found in a device's
 * records and built for DOS64's own.
 *
 * Written from the Serial Port Profile 1.2, RFCOMM 1.2 (its null-modem emulation, section 6.3) and the TS 07.10
 * multiplexer's control messages it takes (5.4.6.3.7, MSC, and 5.4.6.3.9, RPN). Their tables list a field's bits in
 * the order they are sent, least significant first, so a field written "1 0" there is the value 1 here. Nothing here
 * builds RFCOMM's frames or its multiplexer's message headers: the RFCOMM layer wraps what these functions make.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BTCOM_SPP_H
#define DOS64_DRIVERS_BLUETOOTH_BTCOM_SPP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#include "sdp.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// The Serial Port Profile's service class, and RFCOMM's protocol UUID.
#define SPP_UUID_SERIAL_PORT 0x1101
#define SPP_UUID_RFCOMM      0x0003

/// The profile's version DOS64 publishes: 1.2.
#define SPP_VERSION 0x0102

/// RFCOMM's server channels: 1 to 30.
#define SPP_CHANNEL_MIN 1
#define SPP_CHANNEL_MAX 30

/// RPN's bit rates (07.10, 5.4.6.3.9): its first value octet.
#define SPP_RPN_2400   0
#define SPP_RPN_4800   1
#define SPP_RPN_7200   2
#define SPP_RPN_9600   3
#define SPP_RPN_19200  4
#define SPP_RPN_38400  5
#define SPP_RPN_57600  6
#define SPP_RPN_115200 7
#define SPP_RPN_230400 8

/// RPN's parity types.
#define SPP_RPN_PARITY_ODD   0
#define SPP_RPN_PARITY_EVEN  1
#define SPP_RPN_PARITY_MARK  2
#define SPP_RPN_PARITY_SPACE 3

/// RPN's flow control octet: XON/XOFF, RTR (RTS and CTS) and RTC (DTR and DSR), on input and on output.
#define SPP_RPN_FLOW_XON_INPUT  0x01
#define SPP_RPN_FLOW_XON_OUTPUT 0x02
#define SPP_RPN_FLOW_RTR_INPUT  0x04
#define SPP_RPN_FLOW_RTR_OUTPUT 0x08
#define SPP_RPN_FLOW_RTC_INPUT  0x10
#define SPP_RPN_FLOW_RTC_OUTPUT 0x20

/// RPN's parameter mask, its two octets as one value: which parameters a message sets or accepts.
#define SPP_RPN_MASK_BAUD        0x0001
#define SPP_RPN_MASK_DATA_BITS   0x0002
#define SPP_RPN_MASK_STOP_BITS   0x0004
#define SPP_RPN_MASK_PARITY      0x0008
#define SPP_RPN_MASK_PARITY_TYPE 0x0010
#define SPP_RPN_MASK_XON_CHAR    0x0020
#define SPP_RPN_MASK_XOFF_CHAR   0x0040
#define SPP_RPN_MASK_FLOW        0x3F00  ///< The six flow control bits, as SPP_RPN_FLOW_* shifted by 8.
#define SPP_RPN_MASK_ALL         0x3F7F

/// The length of RPN's values, after the octet of the DLCI.
#define SPP_RPN_VALUES 7

    /** A port's settings as RPN carries them. */
    typedef struct
    {
        uint8_t  baud;         ///< SPP_RPN_*.
        uint8_t  data_bits;    ///< 5 to 8.
        bool     stop_15;      ///< One and a half stop bits (two, with 6 data bits or more), else one.
        bool     parity;       ///< Parity on.
        uint8_t  parity_type;  ///< SPP_RPN_PARITY_*.
        uint8_t  flow;         ///< SPP_RPN_FLOW_*.
        uint8_t  xon, xoff;    ///< The characters, 11h and 13h.
        uint16_t mask;         ///< SPP_RPN_MASK_*.
    } spp_rpn;

    /** RPN's bit rate code for @p baud: the exact one, else the nearest, 2400 for the slower speeds. */
    uint8_t spp_rpn_baud_code(uint32_t baud);

    /** The bit rate of RPN's code @p code, or 0 for a code that has none. */
    uint32_t spp_rpn_baud(uint8_t code);

    /**
     * What a COM port set up as @p settings tells the device, every parameter in its mask: the speed, the framing,
     * XON/XOFF both ways for MODE's XON=ON, RTR's input for RTS=HS and its output for OCTS=ON, RTC's input for DTR=HS
     * and its output for ODSR=ON. IDSR=ON has no RPN flag: it stays the port's.
     */
    void spp_rpn_from_settings(const dos64_port_settings *settings, spp_rpn *out);

    /**
     * Applies the parameters an RPN has in its mask to @p settings: the others, and the port's own fields, are left
     * alone. A speed past MODE's, such as 230400, is kept as it is.
     */
    void spp_rpn_to_settings(const spp_rpn *rpn, dos64_port_settings *settings);

    /** RPN's seven value octets for @p rpn. */
    void spp_rpn_encode(const spp_rpn *rpn, uint8_t out[SPP_RPN_VALUES]);

    /** Takes RPN's seven value octets apart. False when there are fewer. */
    bool spp_rpn_decode(const uint8_t *values, size_t length, spp_rpn *out);

    /**
     * The answer to a device's RPN command @p request, the port being a virtual one: every parameter it sets is taken
     * but a bit rate or a combination that has no meaning (a code past 230400, one and a half stop bits with 6 data
     * bits or more is two), whose mask bit is cleared. @p current gives the values of what is not taken.
     */
    void spp_rpn_answer(const spp_rpn *request, const spp_rpn *current, spp_rpn *out);

/// MSC's V.24 signals octet (07.10, 5.4.6.3.7), its EA bit always set.
#define SPP_V24_EA  0x01
#define SPP_V24_FC  0x02  ///< The sender cannot take frames (RFCOMM's credits make it unused).
#define SPP_V24_RTC 0x04  ///< Ready to communicate: DTR on the sender's side, DSR on the receiver's.
#define SPP_V24_RTR 0x08  ///< Ready to receive: RTS on the sender's side, CTS on the receiver's.
#define SPP_V24_IC  0x40  ///< Incoming call: RI.
#define SPP_V24_DV  0x80  ///< Data valid: DCD.

/// The 16550's modem status register, as DOS64_SYS_PORT_GET gives it: the lines and their changes.
#define SPP_MSR_DCTS 0x01
#define SPP_MSR_DDSR 0x02
#define SPP_MSR_TERI 0x04  ///< RI went off.
#define SPP_MSR_DDCD 0x08
#define SPP_MSR_CTS  0x10
#define SPP_MSR_DSR  0x20
#define SPP_MSR_RI   0x40
#define SPP_MSR_DCD  0x80

    /**
     * The signals DOS64 sends for its DTR and RTS lines (the modem control register's bits 0 and 1, as
     * uart_flow_modem_control() gives them): RTC for DTR, RTR for RTS, and DV with DTR, which a null modem wires to the
     * other end's DCD; never IC or FC.
     */
    uint8_t spp_v24_from_lines(uint8_t mcr);

    /**
     * The modem status register after the device's signals @p v24, from @p msr before: CTS from RTR, DSR from RTC, RI
     * from IC and DCD from DV, each change marked (TERI only as RI goes off), the marks already there kept.
     */
    uint8_t spp_v24_to_msr(uint8_t v24, uint8_t msr);

    /** MSC's break octet for a break of @p milliseconds, in its 200 ms units, 1 to 15 of them. */
    uint8_t spp_break_encode(unsigned milliseconds);

    /** A break octet's length in milliseconds, or 0 when it carries no break. */
    unsigned spp_break_decode(uint8_t octet);

    /** What a device's Serial Port record tells. */
    typedef struct
    {
        uint8_t        channel;  ///< RFCOMM's server channel.
        uint16_t       version;  ///< Of the profile, 0x0102 for 1.2; 0 when not told.
        const uint8_t *name;     ///< Its ServiceName, in the query's buffer, not terminated; NULL without one.
        size_t         name_length;
    } spp_service;

    /**
     * The Serial Port record @p index (from 0) of @p lists, the answer to a query for SPP_UUID_SERIAL_PORT: a record
     * whose ServiceClassIDList holds 1101h and whose ProtocolDescriptorList is L2CAP and RFCOMM with a valid server
     * channel. False when there is no such record.
     */
    bool spp_service_find(const sdp_element *lists, unsigned index, spp_service *out);

    /**
     * Builds DOS64's own Serial Port record for SDP's server, as sdp_record holds it: its ServiceRecordHandle
     * @p handle, the class 1101h, L2CAP and RFCOMM on @p channel, the public browse group, English's language base,
     * the profile at version 1.2 and the ServiceName @p name (ASCII, at most SPP_NAME_MAX characters). Its length, 0
     * when it does not fit in @p room bytes (SPP_RECORD_MAX is enough) or a value is out of range.
     */
/// The longest ServiceName of DOS64's records, and the most bytes a record built takes.
#define SPP_NAME_MAX   32
#define SPP_RECORD_MAX (75 + SPP_NAME_MAX)

    size_t spp_record_build(uint8_t *out, size_t room, uint32_t handle, uint8_t channel, const char *name);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_BTCOM_SPP_H
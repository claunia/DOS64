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
 * @file port.h
 * @brief BTCOM.SYS's COM ports, their pure half (D385): what a port buffers, its flow control, its settings and
 * status as MODE sees them, and when its connection is made and let go.
 *
 * A port keeps what the device sent and what programs wrote in rings, as the kernel's 16550 driver does, with the
 * serial driver's own flow control (uart.c): XON/XOFF, and RTS, DTR, CTS and DSR, which are RFCOMM's modem status
 * signals here. RFCOMM's credits are the transport's flow control: the port gives the device credits only for the
 * frames its receive ring has room for. Nothing here touches RFCOMM or the kernel: the driver hands over what comes and
 * sends what these functions give.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BTCOM_PORT_H
#define DOS64_DRIVERS_BLUETOOTH_BTCOM_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#include "dev/uart.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// A port's rings: as big as a 16550 port's.
#define BTCOM_RECEIVE_SIZE 4096
#define BTCOM_SEND_SIZE    2048

/// The fastest speed a port takes: RPN's fastest.
#define BTCOM_BAUD_MAX 230400

/// The line status bits a port reports: data ready, a break received, and the transmitter empty.
#define BTCOM_LSR_DATA  0x01
#define BTCOM_LSR_BREAK 0x10
#define BTCOM_LSR_THRE  0x20
#define BTCOM_LSR_TEMT  0x40

    /** A COM port over RFCOMM. */
    typedef struct
    {
        uart_ring           receive, send;
        uart_flow           flow;
        dos64_port_settings settings;  ///< The line, retry, timeout and flow control MODE set, or the device's RPN.
        uint8_t             msr;       ///< The device's signals as a modem status register, with their changes.
        uint8_t             sent;      ///< The V.24 signals last sent in an MSC, 0 before the first.
        uint8_t             status;    ///< Line status error bits since the last btcom_port_get().
        uint32_t            errors[DOS64_PORT_ERRORS];
        uint8_t             receive_data[BTCOM_RECEIVE_SIZE];
        uint8_t             send_data[BTCOM_SEND_SIZE];
    } btcom_port;

    /** Sets a port up as a 16550 port starts: 9600 baud, 8 data bits, no parity, 1 stop bit, DTR and RTS on. */
    void btcom_port_init(btcom_port *port);

    /**
     * Takes what the device sent: XON and XOFF taken by flow control, what IDSR=ON drops while DSR is off, and the rest
     * into the receive ring, the bytes that do not fit counted as lost. The bytes kept.
     */
    size_t btcom_port_received(btcom_port *port, const uint8_t *data, size_t length);

    /** Takes up to @p length bytes received; the bytes taken. */
    size_t btcom_port_read(btcom_port *port, uint8_t *buffer, size_t length);

    /** Queues up to @p length bytes to send; the bytes that fit. */
    size_t btcom_port_write(btcom_port *port, const uint8_t *data, size_t length);

    /**
     * The next frame to send, of at most @p max bytes: an XON or XOFF of flow control first, then what was written,
     * while the device lets it go on (it sent no XOFF, and gives CTS for OCTS=ON and DSR for ODSR=ON). Its length, 0
     * when there is nothing that may go now.
     */
    size_t btcom_port_next(btcom_port *port, uint8_t *out, size_t max);

    /**
     * The credits to give the device: the frames of @p frame bytes its receive ring has room for, beyond the
     * @p outstanding ones it holds already, so that whatever the device sends fits.
     */
    unsigned btcom_port_credits(const btcom_port *port, size_t frame, unsigned outstanding);

    /** Whether DOS64's signals changed since the last MSC: true, with the V.24 octet to send in @p v24. */
    bool btcom_port_signals(btcom_port *port, uint8_t *v24);

    /** Takes the device's MSC: its signals, and a break when @p break_ms is not 0. */
    void btcom_port_remote(btcom_port *port, uint8_t v24, unsigned break_ms);

    /**
     * The connection went: the device's signals go off (their changes marked), what was not sent is dropped, and the
     * next connection sends DOS64's signals again. What was received stays to be read.
     */
    void btcom_port_lost(btcom_port *port);

    /**
     * The port's settings and status, as DOS64_SYS_PORT_GET gives a serial port's: present, its line status (with the
     * error bits since the last call, which it clears), its modem status (whose change marks it clears), what waits.
     */
    void btcom_port_get(btcom_port *port, dos64_port_settings *out);

    /**
     * Sets the port up as DOS64_SYS_PORT_SET does a serial port, its speed from 50 to BTCOM_BAUD_MAX: 0, or
     * -DOS64_E_INVALID_PARAMETER, leaving it alone. @p line_changed tells whether what an RPN carries changed, to be
     * sent to the device.
     */
    int btcom_port_set(btcom_port *port, const dos64_port_settings *in, bool *line_changed);

    /// A connection's states.
    typedef enum
    {
        BTCOM_IDLE,        ///< None.
        BTCOM_CONNECTING,  ///< Being made (the link, SDP, RFCOMM's channel).
        BTCOM_OPEN,        ///< RFCOMM's channel is open.
        BTCOM_CLOSING,     ///< No program has the port open: what was written goes, then the connection is let go.
        BTCOM_LEAVING,     ///< Being let go.
    } btcom_state;

    /// What btcom_link_*() ask the driver to do.
    typedef enum
    {
        BTCOM_DO_NOTHING,
        BTCOM_DO_CONNECT,     ///< Connect, find the device's channel and open it.
        BTCOM_DO_DISCONNECT,  ///< Close the channel and let the connection go.
    } btcom_action;

    /// What a read or a write does, by btcom_link_use().
    typedef enum
    {
        BTCOM_USE_GO,    ///< The connection is open: go on.
        BTCOM_USE_WAIT,  ///< It is being made, or a server port waits for its device: wait as a 16550 port would.
        BTCOM_USE_FAIL,  ///< It could not be made a moment ago: fail as not ready.
    } btcom_use;

/// How long after a failed connection a read or write fails at once instead of calling the device again.
#define BTCOM_RETRY_MS 2000

/// How long, past its idle time, a port waits for what was written to go before it lets go anyway.
#define BTCOM_DRAIN_MS 10000

    /** When a port's connection is made and let go. */
    typedef struct
    {
        btcom_state state;
        bool        server;    ///< A device connects to DOS64; DOS64 never calls it nor lets it go.
        bool        connect;   ///< A connection is wanted once the one going has gone.
        bool        told;      ///< The driver is told of opens and closes: the port lets go as it is closed.
        unsigned    opens;     ///< Programs' handles open on the port.
        uint64_t    failed;    ///< When the last connection failed, 0 when it did not.
        uint64_t    closing;   ///< When the last handle closed.
        uint64_t    last_use;  ///< When a program last read or wrote.
        uint32_t    idle_ms;   ///< How long it stays after the last close, or, until opens are told, the last use.
    } btcom_link;

    /** Starts a port's connection: idle, a client calling the device or a server waiting for one. */
    void btcom_link_init(btcom_link *link, bool server, uint32_t idle_ms);

    /** A program opened the port: a client port connects. */
    btcom_action btcom_link_open(btcom_link *link, uint64_t now);

    /** A program's handle on the port closed: the last one starts closing a client port's connection. */
    btcom_action btcom_link_close(btcom_link *link, uint64_t now);

    /**
     * A program reads or writes: what it does, in @p use, and what the driver does, which, without the open and close
     * the driver ABI does not tell yet, is to connect an idle client port.
     */
    btcom_action btcom_link_use(btcom_link *link, uint64_t now, btcom_use *use);

    /** The connection was made (@p ok) or could not be. */
    btcom_action btcom_link_connected(btcom_link *link, bool ok, uint64_t now);

    /**
     * A program asked whether input waits: an open connection counts it as a use, so that a program waiting for what
     * the device sends keeps it, but an idle port is not connected for it.
     */
    void btcom_link_poll(btcom_link *link, uint64_t now);

    /** A device connected to a server port: whether the port takes it (it has none yet). */
    bool btcom_link_incoming(btcom_link *link);

    /** The connection went, whoever ended it. A client port still open and used calls again at its next use. */
    btcom_action btcom_link_lost(btcom_link *link, uint64_t now);

    /**
     * The driver's timer: a client port lets go its idle time after it was last closed, or, while the driver is not
     * told of opens and closes, last used, once nothing is left to send (@p unsent 0) or BTCOM_DRAIN_MS more have
     * passed. A read waiting for its first byte counts as a use each time the driver looks.
     */
    btcom_action btcom_link_tick(btcom_link *link, uint64_t now, size_t unsent);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_BTCOM_PORT_H
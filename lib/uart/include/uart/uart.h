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
 * @file uart.h
 * @brief The serial port driver's portable parts: ring buffers, line settings and flow control.
 *
 * The kernel's 16550 driver keeps what it receives and what it has to send in ring buffers, which its interrupt
 * handler fills and empties. Flow control decides, from what arrives and how full the receive buffer is, when output
 * must stop (the other end sent XOFF, or dropped CTS or DSR) and when this end must ask the other one to stop (send
 * XOFF, or drop RTS or DTR) and to go on again. None of this touches the hardware.
 */

#ifndef DOS64_UART_UART_H
#define DOS64_UART_UART_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A byte queue between an interrupt handler and the code it serves; one side puts, the other gets. */
    typedef struct
    {
        uint8_t          *data;
        uint32_t          size;  ///< A power of two.
        volatile uint32_t head;  ///< Where the next byte is taken from, counting every byte ever taken.
        volatile uint32_t tail;  ///< Where the next byte goes, counting every byte ever put.
    } uart_ring;

    /** Empties @p ring and gives it @p storage of @p size bytes, which must be a power of two. */
    void uart_ring_init(uart_ring *ring, uint8_t *storage, uint32_t size);

    /** Bytes waiting. */
    uint32_t uart_ring_count(const uart_ring *ring);

    /** Bytes that still fit. */
    uint32_t uart_ring_room(const uart_ring *ring);

    /** Adds a byte at the end; false when the ring is full. */
    bool uart_ring_put(uart_ring *ring, uint8_t byte);

    /** Takes the first byte, or -1 when the ring is empty. */
    int uart_ring_get(uart_ring *ring);

    /** Drops every byte waiting. */
    void uart_ring_clear(uart_ring *ring);

#define UART_PARITY_NONE  0
#define UART_PARITY_ODD   1
#define UART_PARITY_EVEN  2
#define UART_PARITY_MARK  3
#define UART_PARITY_SPACE 4

/// The clock the divisor divides: what a divisor of 1 gives.
#define UART_BASE_BAUD 115200

    /** A serial line's framing and speed. */
    typedef struct
    {
        uint32_t baud;         ///< 50 to 115200.
        uint8_t  data_bits;    ///< 5 to 8.
        uint8_t  stop_halves;  ///< Stop bits times two: 2, 3 (5 data bits only) or 4 (6 data bits or more).
        uint8_t  parity;       ///< UART_PARITY_*.
    } uart_line;

    /**
     * The divisor latch and the line control register for @p line. False, leaving both alone, when a value is out of
     * range or the stop bits do not go with the data bits.
     */
    bool uart_line_encode(const uart_line *line, uint16_t *divisor, uint8_t *lcr);

    /** The data bits, stop bits and parity the line control register @p lcr has; the speed is left alone. */
    void uart_line_decode(uint8_t lcr, uart_line *line);

/// Flow control: uart_flow.flags.
#define UART_FLOW_XON  0x01  ///< XON/XOFF both ways: output stops at XOFF, and this end sends XOFF when nearly full.
#define UART_FLOW_OCTS 0x02  ///< Output waits while CTS is off.
#define UART_FLOW_ODSR 0x04  ///< Output waits while DSR is off.
#define UART_FLOW_IDSR 0x08  ///< Input is dropped while DSR is off.

/// What RTS or DTR does.
#define UART_SIGNAL_OFF       0  ///< Always off.
#define UART_SIGNAL_ON        1  ///< Always on.
#define UART_SIGNAL_HANDSHAKE 2  ///< On, and off while the receive buffer is nearly full.

#define UART_XON  0x11
#define UART_XOFF 0x13

/// Modem control register bits.
#define UART_MCR_DTR 0x01
#define UART_MCR_RTS 0x02

/// Modem status register bits.
#define UART_MSR_CTS 0x10
#define UART_MSR_DSR 0x20

    /** A port's flow control: what it was set to and where it stands. */
    typedef struct
    {
        uint8_t flags;            ///< UART_FLOW_*.
        uint8_t rts;              ///< UART_SIGNAL_*.
        uint8_t dtr;              ///< UART_SIGNAL_*.
        bool    output_stopped;   ///< The other end sent XOFF.
        bool    input_throttled;  ///< This end asked the other one to stop.
        int     control;          ///< XON or XOFF to send before any other byte, or -1.
    } uart_flow;

    /**
     * Sets flow control up. A port that had asked the other end to stop with XOFF sends XON; one stopped by XOFF goes
     * on.
     */
    void uart_flow_configure(uart_flow *flow, uint8_t flags, uint8_t rts, uint8_t dtr);

    /**
     * Looks at a byte received while the modem status register was @p msr: true when it is data for the receive
     * buffer, false when flow control took it (XON or XOFF) or it is dropped (DSR off with UART_FLOW_IDSR).
     */
    bool uart_flow_receive(uart_flow *flow, uint8_t byte, uint8_t msr);

    /** Whether output may go on, with the modem status register @p msr. */
    bool uart_flow_may_send(const uart_flow *flow, uint8_t msr);

    /**
     * Follows the receive buffer: @p count of @p size bytes taken. Above three quarters this end asks the other one to
     * stop; at a quarter or less it lets it go on again.
     */
    void uart_flow_input_level(uart_flow *flow, uint32_t count, uint32_t size);

    /** The DTR and RTS bits of the modem control register. */
    uint8_t uart_flow_modem_control(const uart_flow *flow);

    /** Takes the XON or XOFF to send ahead of the output, or -1. */
    int uart_flow_next_control(uart_flow *flow);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_UART_UART_H
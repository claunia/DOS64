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
 * @file uart.c
 * @brief The serial port driver's portable parts: ring buffers, line settings and flow control.
 */

#include "uart/uart.h"

void uart_ring_init(uart_ring *ring, uint8_t *storage, uint32_t size)
{
    ring->data = storage;
    ring->size = size;
    ring->head = 0;
    ring->tail = 0;
}

uint32_t uart_ring_count(const uart_ring *ring) { return ring->tail - ring->head; }

uint32_t uart_ring_room(const uart_ring *ring) { return ring->size - uart_ring_count(ring); }

bool uart_ring_put(uart_ring *ring, uint8_t byte)
{
    if(!uart_ring_room(ring)) return false;

    ring->data[ring->tail & (ring->size - 1)] = byte;
    ring->tail                                = ring->tail + 1;

    return true;
}

int uart_ring_get(uart_ring *ring)
{
    if(!uart_ring_count(ring)) return -1;

    uint8_t byte = ring->data[ring->head & (ring->size - 1)];

    ring->head = ring->head + 1;

    return byte;
}

void uart_ring_clear(uart_ring *ring) { ring->head = ring->tail; }

bool uart_line_encode(const uart_line *line, uint16_t *divisor, uint8_t *lcr)
{
    static const uint8_t parity_bits[5] = {0x00, 0x08, 0x18, 0x28, 0x38};

    // Two stop bits are one and a half with five data bits, as the UART has them.
    bool long_stop = line->data_bits == 5 ? line->stop_halves == 3 : line->stop_halves == 4;

    if(line->baud < 50 || line->baud > UART_BASE_BAUD || line->data_bits < 5 || line->data_bits > 8 ||
       (line->stop_halves != 2 && !long_stop) || line->parity > UART_PARITY_SPACE)
        return false;

    *divisor = (uint16_t)((UART_BASE_BAUD + line->baud / 2) / line->baud);
    *lcr     = (uint8_t)((line->data_bits - 5) | (long_stop ? 0x04 : 0) | parity_bits[line->parity]);

    return true;
}

void uart_line_decode(uint8_t lcr, uart_line *line)
{
    static const uint8_t parities[8] = {UART_PARITY_NONE, UART_PARITY_ODD,  UART_PARITY_NONE, UART_PARITY_EVEN,
                                        UART_PARITY_NONE, UART_PARITY_MARK, UART_PARITY_NONE, UART_PARITY_SPACE};

    line->data_bits   = (uint8_t)(5 + (lcr & 0x03));
    line->stop_halves = !(lcr & 0x04) ? 2 : line->data_bits == 5 ? 3 : 4;
    line->parity      = parities[lcr >> 3 & 0x07];
}

void uart_flow_configure(uart_flow *flow, uint8_t flags, uint8_t rts, uint8_t dtr)
{
    // The other end was told to stop with XOFF: it must hear it may go on, whatever comes next.
    bool release = flow->input_throttled && (flow->flags & UART_FLOW_XON);

    flow->flags           = flags;
    flow->rts             = rts;
    flow->dtr             = dtr;
    flow->output_stopped  = false;
    flow->input_throttled = false;
    flow->control         = release ? UART_XON : -1;
}

bool uart_flow_receive(uart_flow *flow, uint8_t byte, uint8_t msr)
{
    if(flow->flags & UART_FLOW_XON)
    {
        if(byte == UART_XOFF)
        {
            flow->output_stopped = true;
            return false;
        }

        if(byte == UART_XON)
        {
            flow->output_stopped = false;
            return false;
        }
    }

    return !(flow->flags & UART_FLOW_IDSR) || (msr & UART_MSR_DSR);
}

bool uart_flow_may_send(const uart_flow *flow, uint8_t msr)
{
    if(flow->output_stopped) return false;

    if((flow->flags & UART_FLOW_OCTS) && !(msr & UART_MSR_CTS)) return false;

    return !(flow->flags & UART_FLOW_ODSR) || (msr & UART_MSR_DSR);
}

/** Whether the port has a way to ask the other end to stop. */
static bool can_throttle(const uart_flow *flow)
{ return (flow->flags & UART_FLOW_XON) || flow->rts == UART_SIGNAL_HANDSHAKE || flow->dtr == UART_SIGNAL_HANDSHAKE; }

void uart_flow_input_level(uart_flow *flow, uint32_t count, uint32_t size)
{
    if(!can_throttle(flow)) return;

    if(!flow->input_throttled && count > size / 4 * 3)
    {
        flow->input_throttled = true;

        if(flow->flags & UART_FLOW_XON) flow->control = UART_XOFF;
    }
    else if(flow->input_throttled && count <= size / 4)
    {
        flow->input_throttled = false;

        if(flow->flags & UART_FLOW_XON) flow->control = UART_XON;
    }
}

/** Whether a signal set to @p mode is on. */
static bool signal_on(const uart_flow *flow, uint8_t mode)
{ return mode == UART_SIGNAL_ON || (mode == UART_SIGNAL_HANDSHAKE && !flow->input_throttled); }

uint8_t uart_flow_modem_control(const uart_flow *flow)
{ return (uint8_t)((signal_on(flow, flow->dtr) ? UART_MCR_DTR : 0) | (signal_on(flow, flow->rts) ? UART_MCR_RTS : 0)); }

int uart_flow_next_control(uart_flow *flow)
{
    int control = flow->control;

    flow->control = -1;

    return control;
}
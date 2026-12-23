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
 * @file port.c
 * @brief BTCOM.SYS's COM ports, their pure half (D385): buffering, flow control, settings and status, and the
 * connection's decisions.
 */

#include "port.h"

#include "spp.h"

void btcom_port_init(btcom_port *port)
{
    uart_ring_init(&port->receive, port->receive_data, BTCOM_RECEIVE_SIZE);
    uart_ring_init(&port->send, port->send_data, BTCOM_SEND_SIZE);

    dos64_port_settings *s = &port->settings;

    *s             = (dos64_port_settings){0};
    s->present     = 1;
    s->baud        = 9600;
    s->data_bits   = 8;
    s->stop_halves = 2;
    s->parity      = DOS64_PARITY_NONE;
    s->retry       = DOS64_RETRY_NONE;
    s->rts         = DOS64_SIGNAL_ON;
    s->dtr         = DOS64_SIGNAL_ON;

    uart_flow_configure(&port->flow, 0, s->rts, s->dtr);

    port->msr    = 0;
    port->sent   = 0;
    port->status = 0;

    for(int i = 0; i < DOS64_PORT_ERRORS; i++) port->errors[i] = 0;
}

size_t btcom_port_received(btcom_port *port, const uint8_t *data, size_t length)
{
    size_t kept = 0;

    for(size_t i = 0; i < length; i++)
    {
        if(!uart_flow_receive(&port->flow, data[i], port->msr)) continue;

        if(uart_ring_put(&port->receive, data[i]))
            kept++;
        else
            port->errors[DOS64_PORT_ERROR_LOST]++;
    }

    uart_flow_input_level(&port->flow, uart_ring_count(&port->receive), BTCOM_RECEIVE_SIZE);

    return kept;
}

size_t btcom_port_read(btcom_port *port, uint8_t *buffer, size_t length)
{
    size_t taken = 0;
    int    byte;

    while(taken < length && (byte = uart_ring_get(&port->receive)) >= 0) buffer[taken++] = (uint8_t)byte;

    uart_flow_input_level(&port->flow, uart_ring_count(&port->receive), BTCOM_RECEIVE_SIZE);

    return taken;
}

size_t btcom_port_write(btcom_port *port, const uint8_t *data, size_t length)
{
    size_t queued = 0;

    while(queued < length && uart_ring_put(&port->send, data[queued])) queued++;

    return queued;
}

size_t btcom_port_next(btcom_port *port, uint8_t *out, size_t max)
{
    size_t n = 0;

    if(!max) return 0;

    int control = uart_flow_next_control(&port->flow);

    if(control >= 0) out[n++] = (uint8_t)control;

    while(n < max && uart_flow_may_send(&port->flow, port->msr))
    {
        int byte = uart_ring_get(&port->send);

        if(byte < 0) break;

        out[n++] = (uint8_t)byte;
    }

    return n;
}

unsigned btcom_port_credits(const btcom_port *port, size_t frame, unsigned outstanding)
{
    if(!frame) return 0;

    size_t frames = uart_ring_room(&port->receive) / frame;

    return frames > outstanding ? (unsigned)(frames - outstanding) : 0;
}

bool btcom_port_signals(btcom_port *port, uint8_t *v24)
{
    uint8_t now = spp_v24_from_lines(uart_flow_modem_control(&port->flow));

    if(now == port->sent) return false;

    port->sent = now;
    *v24       = now;

    return true;
}

void btcom_port_remote(btcom_port *port, uint8_t v24, unsigned break_ms)
{
    port->msr = spp_v24_to_msr(v24, port->msr);

    if(!break_ms) return;

    port->errors[DOS64_PORT_ERROR_BREAK]++;
    port->status |= BTCOM_LSR_BREAK;
}

void btcom_port_lost(btcom_port *port)
{
    port->msr                 = spp_v24_to_msr(0, port->msr);
    port->sent                = 0;
    port->flow.output_stopped = false;

    uart_ring_clear(&port->send);
}

void btcom_port_get(btcom_port *port, dos64_port_settings *out)
{
    bool empty = uart_ring_count(&port->send) == 0;

    *out              = port->settings;
    out->present      = 1;
    out->address      = 0;
    out->irq          = 0;
    out->status       = (uint8_t)(port->status | (uart_ring_count(&port->receive) ? BTCOM_LSR_DATA : 0) |
                                  (empty ? BTCOM_LSR_THRE | BTCOM_LSR_TEMT : 0));
    out->modem_status = port->msr;
    out->unread       = (uint16_t)uart_ring_count(&port->receive);
    out->unsent       = (uint16_t)uart_ring_count(&port->send);

    for(int i = 0; i < DOS64_PORT_ERRORS; i++) out->errors[i] = port->errors[i];

    port->status = 0;
    port->msr &= 0xF0;
}

/** Whether the speed and framing of @p in are a line's: the stop bits going with the data bits, as on a 16550. */
static bool valid_line(const dos64_port_settings *in)
{
    if(in->baud < 50 || in->baud > BTCOM_BAUD_MAX || in->data_bits < 5 || in->data_bits > 8 ||
       in->parity > DOS64_PARITY_SPACE)
        return false;

    switch(in->stop_halves)
    {
        case 2:
            return true;
        case 3:
            return in->data_bits == 5;
        case 4:
            return in->data_bits > 5;
        default:
            return false;
    }
}

int btcom_port_set(btcom_port *port, const dos64_port_settings *in, bool *line_changed)
{
    if(in->retry > DOS64_RETRY_READY || in->flow & ~0x0F || in->rts > DOS64_SIGNAL_HANDSHAKE ||
       in->dtr > DOS64_SIGNAL_HANDSHAKE || in->timeout > 3600 || !valid_line(in))
        return -DOS64_E_INVALID_PARAMETER;

    spp_rpn before, after;
    uint8_t old_values[SPP_RPN_VALUES], new_values[SPP_RPN_VALUES];

    spp_rpn_from_settings(&port->settings, &before);
    spp_rpn_from_settings(in, &after);
    spp_rpn_encode(&before, old_values);
    spp_rpn_encode(&after, new_values);

    *line_changed = false;

    for(int i = 0; i < SPP_RPN_VALUES; i++)
        if(old_values[i] != new_values[i]) *line_changed = true;

    dos64_port_settings *s = &port->settings;

    s->baud        = in->baud;
    s->data_bits   = in->data_bits;
    s->stop_halves = in->stop_halves;
    s->parity      = in->parity;
    s->retry       = in->retry;
    s->timeout     = in->timeout;
    s->flow        = in->flow;
    s->rts         = in->rts;
    s->dtr         = in->dtr;

    uart_flow_configure(&port->flow, s->flow, s->rts, s->dtr);
    uart_flow_input_level(&port->flow, uart_ring_count(&port->receive), BTCOM_RECEIVE_SIZE);

    return 0;
}

void btcom_link_init(btcom_link *link, bool server, uint32_t idle_ms)
{ *link = (btcom_link){.state = BTCOM_IDLE, .server = server, .idle_ms = idle_ms}; }

/** Starts a client port's connection, or asks for it once the one going has gone. */
static btcom_action call(btcom_link *link)
{
    if(link->state == BTCOM_LEAVING)
    {
        link->connect = true;
        return BTCOM_DO_NOTHING;
    }

    link->state = BTCOM_CONNECTING;

    return BTCOM_DO_CONNECT;
}

btcom_action btcom_link_open(btcom_link *link, uint64_t now)
{
    link->told = true;
    link->opens++;
    link->last_use = now;

    if(link->server) return BTCOM_DO_NOTHING;

    switch(link->state)
    {
        case BTCOM_CLOSING:
            link->state = BTCOM_OPEN;
            return BTCOM_DO_NOTHING;
        case BTCOM_IDLE:
        case BTCOM_LEAVING:
            return call(link);
        default:
            return BTCOM_DO_NOTHING;
    }
}

btcom_action btcom_link_close(btcom_link *link, uint64_t now)
{
    if(link->opens) link->opens--;

    if(!link->server && !link->opens && link->state == BTCOM_OPEN)
    {
        link->state   = BTCOM_CLOSING;
        link->closing = now;
    }

    if(!link->opens) link->connect = false;

    return BTCOM_DO_NOTHING;
}

btcom_action btcom_link_use(btcom_link *link, uint64_t now, btcom_use *use)
{
    link->last_use = now;

    if(link->state == BTCOM_OPEN)
    {
        *use = BTCOM_USE_GO;
        return BTCOM_DO_NOTHING;
    }

    *use = BTCOM_USE_WAIT;

    if(link->server) return BTCOM_DO_NOTHING;

    switch(link->state)
    {
        case BTCOM_CLOSING:
            // A program that kept a handle, or one the driver was not told of, goes on with the connection.
            link->state = BTCOM_OPEN;
            *use        = BTCOM_USE_GO;
            return BTCOM_DO_NOTHING;
        case BTCOM_IDLE:
            if(link->failed && now - link->failed < BTCOM_RETRY_MS)
            {
                *use = BTCOM_USE_FAIL;
                return BTCOM_DO_NOTHING;
            }

            return call(link);
        case BTCOM_LEAVING:
            return call(link);
        default:
            return BTCOM_DO_NOTHING;
    }
}

btcom_action btcom_link_connected(btcom_link *link, bool ok, uint64_t now)
{
    if(link->state != BTCOM_CONNECTING) return BTCOM_DO_NOTHING;

    if(!ok)
    {
        link->state  = BTCOM_IDLE;
        link->failed = now ? now : 1;
        return BTCOM_DO_NOTHING;
    }

    link->failed   = 0;
    link->last_use = now;

    // Every program closed it while it was being made: what they wrote goes, then it is let go.
    if(link->told && !link->opens)
    {
        link->state   = BTCOM_CLOSING;
        link->closing = now;
        return BTCOM_DO_NOTHING;
    }

    link->state = BTCOM_OPEN;

    return BTCOM_DO_NOTHING;
}

void btcom_link_poll(btcom_link *link, uint64_t now)
{
    if(link->state == BTCOM_OPEN) link->last_use = now;
}

bool btcom_link_incoming(btcom_link *link)
{
    if(!link->server || link->state == BTCOM_OPEN) return false;

    link->state = BTCOM_OPEN;

    return true;
}

btcom_action btcom_link_lost(btcom_link *link, uint64_t now)
{
    bool again = link->connect;

    (void)now;
    link->state   = BTCOM_IDLE;
    link->connect = false;

    return again && !link->server ? call(link) : BTCOM_DO_NOTHING;
}

btcom_action btcom_link_tick(btcom_link *link, uint64_t now, size_t unsent)
{
    if(link->server) return BTCOM_DO_NOTHING;

    bool leave = false;

    // What was written goes first, for BTCOM_DRAIN_MS at most past the idle time.
    if(link->state == BTCOM_CLOSING)
        leave =
            now - link->closing >= link->idle_ms && (!unsent || now - link->closing >= link->idle_ms + BTCOM_DRAIN_MS);
    else if(link->state == BTCOM_OPEN && !link->told)
        leave = now - link->last_use >= link->idle_ms &&
                (!unsent || now - link->last_use >= link->idle_ms + BTCOM_DRAIN_MS);

    if(!leave) return BTCOM_DO_NOTHING;

    link->state = BTCOM_LEAVING;

    return BTCOM_DO_DISCONNECT;
}
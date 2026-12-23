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
 * @file rfcomm.c
 * @brief RFCOMM's multiplexer on one L2CAP channel, what touches no controller (D383).
 *
 * Written from the Bluetooth RFCOMM specification 1.2 and ETSI TS 07.10 (the basic option, UIH frames only, no
 * retransmission). A DLC DOS64 opens is negotiated with PN first, asking for credit-based flow control, then
 * established with SABM; once open, each side sends MSC. A peer that answers PN without credit-based flow control is
 * flowed with MSC's FC bit and FCon and FCoff. Commands are answered at once, so nothing waits but SABM, DISC and PN.
 */

#include "rfcomm.h"

#define MCC_HEADER 2   ///< A control command's type and one byte of length.
#define MCC_MAX    72  ///< The longest control command DOS64 sends: a Test of 64 bytes.
#define TEST_MAX   64

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

uint8_t rfcomm_fcs(const uint8_t *data, size_t length)
{
    // CRC-8 of x^8 + x^2 + x + 1, its bits reversed as TS 07.10 sends them, from FFh; the FCS is its ones' complement.
    uint8_t crc = 0xFF;

    for(size_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for(int bit = 0; bit < 8; bit++) crc = (uint8_t)(crc & 1 ? (crc >> 1) ^ 0xE0 : crc >> 1);
    }

    return (uint8_t)(0xFF - crc);
}

size_t rfcomm_frame(uint8_t *out, uint8_t dlci, bool cr, uint8_t control, int credits, const uint8_t *data,
                    size_t length)
{
    size_t n = 0;

    out[n++] = (uint8_t)(dlci << 2 | (cr ? 2 : 0) | 1);
    out[n++] = control;

    if(length > 127)
    {
        out[n++] = (uint8_t)(length << 1);
        out[n++] = (uint8_t)(length >> 7);
    }
    else
        out[n++] = (uint8_t)(length << 1 | 1);

    // The FCS covers the address and control of a UIH, and its length too for the other frames.
    size_t covered = (control & ~RFCOMM_PF) == RFCOMM_UIH ? 2 : n;

    if(credits >= 0) out[n++] = (uint8_t)credits;

    copy(out + n, data, length);
    n += length;
    out[n] = rfcomm_fcs(out, covered);
    return n + 1;
}

bool rfcomm_parse(const uint8_t *frame, size_t length, bool cfc_credits, rfcomm_parsed *out)
{
    if(length < 4 || !(frame[0] & 1)) return false;

    size_t at = 3;
    size_t n  = frame[2] >> 1;

    if(!(frame[2] & 1))
    {
        if(length < 5) return false;

        n |= (size_t)frame[3] << 7;
        at = 4;
    }

    out->dlci    = frame[0] >> 2;
    out->cr      = frame[0] & 2;
    out->control = frame[1];
    out->credits = -1;

    bool   uih     = (frame[1] & ~RFCOMM_PF) == RFCOMM_UIH;
    size_t covered = uih ? 2 : at;

    if(uih && (frame[1] & RFCOMM_PF) && out->dlci && cfc_credits)
    {
        if(at >= length - 1) return false;

        out->credits = frame[at++];
    }

    if(at + n + 1 != length || rfcomm_fcs(frame, covered) != frame[length - 1]) return false;

    out->data   = frame + at;
    out->length = n;
    return true;
}

// ----- Sending

static void send_frame(rfcomm_session *s, uint8_t dlci, bool command, uint8_t control, int credits, const uint8_t *data,
                       size_t length)
{
    // Commands of the initiator and responses of the other side have C/R set (5.2.1.2); UIH counts as a command.
    bool   cr = command == s->initiator;
    size_t n  = rfcomm_frame(s->frame, dlci, cr, control, credits, data, length);

    s->ops->send(s->context, s, s->frame, n);
}

static void send_mcc(rfcomm_session *s, uint8_t type, bool command, const uint8_t *values, size_t length)
{
    uint8_t mcc[MCC_MAX + MCC_HEADER];

    if(length > MCC_MAX) length = MCC_MAX;

    mcc[0] = (uint8_t)(type << 2 | (command ? 2 : 0) | 1);
    mcc[1] = (uint8_t)(length << 1 | 1);
    copy(mcc + MCC_HEADER, values, length);
    send_frame(s, 0, true, RFCOMM_UIH, -1, mcc, length + MCC_HEADER);
}

static void event(rfcomm_session *s, uint8_t dlci, int what, int value, const uint8_t *data, size_t length)
{
    if(s->ops->event) s->ops->event(s->context, s, dlci, what, value, data, length);
}

// ----- DLCs

rfcomm_dlc *rfcomm_find(rfcomm_session *s, uint8_t dlci)
{
    for(int i = 0; i < RFCOMM_DLCS; i++)
        if(s->dlcs[i].state != RFCOMM_DLC_FREE && s->dlcs[i].dlci == dlci) return &s->dlcs[i];

    return NULL;
}

int rfcomm_dlcs(const rfcomm_session *s)
{
    int n = 0;

    for(int i = 0; i < RFCOMM_DLCS; i++) n += s->dlcs[i].state != RFCOMM_DLC_FREE;

    return n;
}

static rfcomm_dlc *allocate(rfcomm_session *s, uint8_t dlci)
{
    for(int i = 0; i < RFCOMM_DLCS; i++)
        if(s->dlcs[i].state == RFCOMM_DLC_FREE)
        {
            rfcomm_dlc *d = &s->dlcs[i];

            *d = (rfcomm_dlc){.dlci = dlci, .n1 = RFCOMM_N1_DEFAULT, .local_modem = RFCOMM_MODEM_DEFAULT};
            return d;
        }

    return NULL;
}

/** The longest data DOS64 takes in a frame, and sends: what both L2CAP channels carry. */
static uint16_t n1_max(const rfcomm_session *s)
{
    size_t n = s->mtu > RFCOMM_OVERHEAD ? s->mtu - RFCOMM_OVERHEAD : 0;

    return (uint16_t)(n > RFCOMM_N1_MAX ? RFCOMM_N1_MAX : n);
}

static void pn_values(const rfcomm_session *s, const rfcomm_dlc *d, uint8_t cl, uint8_t out[8])
{
    uint16_t n1 = d->n1 < n1_max(s) ? d->n1 : n1_max(s);

    out[0] = d->dlci;
    out[1] = (uint8_t)(cl << 4);  // UIH frames, and the convergence layer: credit-based flow control asked or taken.
    out[2] = 7;                   // Priority, as the specification's table gives a DLCI of 0 to 7 (5.6).
    out[3] = 0;                   // T1, N2: not negotiated over L2CAP.
    out[4] = (uint8_t)n1;
    out[5] = (uint8_t)(n1 >> 8);
    out[6] = 0;
    out[7] = cl ? (uint8_t)d->rx_credits : 0;
}

static void closed(rfcomm_session *s, rfcomm_dlc *d, int reason)
{
    uint8_t dlci = d->dlci;

    d->state = RFCOMM_DLC_FREE;
    event(s, dlci, RFCOMM_EVENT_CLOSED, reason, NULL, 0);

    // The initiator ends the session with its last DLC.
    if(s->initiator && s->state == RFCOMM_SESSION_OPEN && !rfcomm_dlcs(s)) rfcomm_end(s);
}

static void send_msc(rfcomm_session *s, const rfcomm_dlc *d, bool command, uint8_t signals)
{
    uint8_t values[2] = {(uint8_t)(d->dlci << 2 | 2 | 1), (uint8_t)(signals | 1)};

    send_mcc(s, RFCOMM_MCC_MSC, command, values, 2);
}

static void opened(rfcomm_session *s, rfcomm_dlc *d)
{
    d->state    = RFCOMM_DLC_OPEN;
    d->deadline = 0;
    send_msc(s, d, true, d->local_modem);

    if(d->state == RFCOMM_DLC_OPEN) event(s, d->dlci, RFCOMM_EVENT_OPENED, d->n1, NULL, 0);
}

static void start_dlc(rfcomm_session *s, rfcomm_dlc *d)
{
    uint8_t values[8];

    d->rx_credits = RFCOMM_CREDITS;
    d->n1         = n1_max(s);
    d->state      = RFCOMM_DLC_PN;
    d->deadline   = s->now + RFCOMM_TIMEOUT;
    pn_values(s, d, 0x0F, values);
    send_mcc(s, RFCOMM_MCC_PN, true, values, 8);
}

/** Gives the peer back the credits it used, when it has half of them left or fewer. */
static void give_credits(rfcomm_session *s, rfcomm_dlc *d)
{
    if(!d->cfc || d->state != RFCOMM_DLC_OPEN || d->rx_credits > RFCOMM_CREDITS / 2) return;

    int give      = RFCOMM_CREDITS - d->rx_credits;
    d->rx_credits = RFCOMM_CREDITS;
    send_frame(s, d->dlci, true, RFCOMM_UIH | RFCOMM_PF, give, NULL, 0);
}

static bool may_send(const rfcomm_session *s, const rfcomm_dlc *d)
{
    if(d->cfc) return d->tx_credits > 0;

    return !d->stopped && !s->fc_stopped;
}

static void tell_sent(rfcomm_session *s, rfcomm_dlc *d)
{
    if(d->want_sent && d->state == RFCOMM_DLC_OPEN && may_send(s, d))
    {
        d->want_sent = false;
        event(s, d->dlci, RFCOMM_EVENT_SENT, 0, NULL, 0);
    }
}

// ----- The session

void rfcomm_init(rfcomm_session *s, bool initiator, uint16_t mtu, const rfcomm_ops *ops, void *context)
{ *s = (rfcomm_session){.initiator = initiator, .mtu = mtu, .ops = ops, .context = context}; }

void rfcomm_start(rfcomm_session *s)
{
    if(s->state != RFCOMM_SESSION_CLOSED) return;

    s->state    = RFCOMM_SESSION_CONNECTING;
    s->deadline = s->now + RFCOMM_TIMEOUT;
    send_frame(s, 0, true, RFCOMM_SABM | RFCOMM_PF, -1, NULL, 0);
}

static void session_ended(rfcomm_session *s, int reason)
{
    s->state    = RFCOMM_SESSION_CLOSED;
    s->deadline = 0;

    for(int i = 0; i < RFCOMM_DLCS; i++)
        if(s->dlcs[i].state != RFCOMM_DLC_FREE)
        {
            uint8_t dlci = s->dlcs[i].dlci;

            s->dlcs[i].state = RFCOMM_DLC_FREE;
            event(s, dlci, RFCOMM_EVENT_CLOSED, RFCOMM_CLOSED_SESSION, NULL, 0);
        }

    event(s, 0, RFCOMM_EVENT_SESSION, reason, NULL, 0);
}

void rfcomm_end(rfcomm_session *s)
{
    if(s->state == RFCOMM_SESSION_CLOSED || s->state == RFCOMM_SESSION_CLOSING) return;

    for(int i = 0; i < RFCOMM_DLCS; i++)
        if(s->dlcs[i].state != RFCOMM_DLC_FREE)
        {
            uint8_t dlci = s->dlcs[i].dlci;

            s->dlcs[i].state = RFCOMM_DLC_FREE;
            event(s, dlci, RFCOMM_EVENT_CLOSED, RFCOMM_CLOSED_SESSION, NULL, 0);
        }

    s->state    = RFCOMM_SESSION_CLOSING;
    s->deadline = s->now + RFCOMM_TIMEOUT;
    send_frame(s, 0, true, RFCOMM_DISC | RFCOMM_PF, -1, NULL, 0);
}

void rfcomm_down(rfcomm_session *s)
{
    if(s->state == RFCOMM_SESSION_CLOSED && !rfcomm_dlcs(s)) return;

    session_ended(s, RFCOMM_CLOSED_SESSION);
}

void rfcomm_timeouts(rfcomm_session *s)
{
    if(s->deadline && s->now >= s->deadline)
    {
        s->deadline = 0;

        // The initiator's SABM had no answer, or DISC: the session is over either way.
        if(s->state == RFCOMM_SESSION_CONNECTING || s->state == RFCOMM_SESSION_CLOSING)
        {
            session_ended(s, s->state == RFCOMM_SESSION_CLOSING ? RFCOMM_CLOSED_NORMAL : RFCOMM_CLOSED_TIMEOUT);
            return;
        }
    }

    for(int i = 0; i < RFCOMM_DLCS; i++)
    {
        rfcomm_dlc *d = &s->dlcs[i];

        if(d->state == RFCOMM_DLC_FREE || !d->deadline || s->now < d->deadline) continue;

        d->deadline = 0;
        closed(s, d, d->state == RFCOMM_DLC_DISC ? RFCOMM_CLOSED_NORMAL : RFCOMM_CLOSED_TIMEOUT);
    }
}

int rfcomm_open(rfcomm_session *s, uint8_t channel, void *owner)
{
    if(!channel || channel > RFCOMM_CHANNEL_MAX || s->state == RFCOMM_SESSION_CLOSING) return RFCOMM_E_ROOM;

    // The peer's server channels: even DLCIs when DOS64 started the session, odd ones when the peer did.
    uint8_t dlci = (uint8_t)(channel << 1 | (s->initiator ? 0 : 1));

    if(rfcomm_find(s, dlci)) return RFCOMM_E_ROOM;

    rfcomm_dlc *d = allocate(s, dlci);

    if(!d) return RFCOMM_E_ROOM;

    d->owner = owner;
    d->state = RFCOMM_DLC_WAIT;

    if(s->state == RFCOMM_SESSION_OPEN)
        start_dlc(s, d);
    else
        d->deadline = s->now + 2 * RFCOMM_TIMEOUT;

    return dlci;
}

int rfcomm_send(rfcomm_session *s, uint8_t dlci, const uint8_t *data, size_t length)
{
    rfcomm_dlc *d = dlci ? rfcomm_find(s, dlci) : NULL;

    if(!d || d->state != RFCOMM_DLC_OPEN) return RFCOMM_E_STATE;
    if(length > d->n1) return RFCOMM_E_SIZE;

    if(!may_send(s, d))
    {
        d->want_sent = true;
        return RFCOMM_E_BUSY;
    }

    if(d->cfc)
    {
        // The credits the peer used go back with the data.
        int give = d->rx_credits <= RFCOMM_CREDITS / 2 ? RFCOMM_CREDITS - d->rx_credits : 0;

        d->tx_credits--;

        if(give)
        {
            d->rx_credits = RFCOMM_CREDITS;
            send_frame(s, dlci, true, RFCOMM_UIH | RFCOMM_PF, give, data, length);
            return 0;
        }
    }

    send_frame(s, dlci, true, RFCOMM_UIH, -1, data, length);
    return 0;
}

int rfcomm_modem(rfcomm_session *s, uint8_t dlci, uint8_t signals)
{
    rfcomm_dlc *d = dlci ? rfcomm_find(s, dlci) : NULL;

    if(!d || d->state != RFCOMM_DLC_OPEN) return RFCOMM_E_STATE;

    d->local_modem = (uint8_t)(signals & ~1);
    send_msc(s, d, true, d->local_modem);
    return 0;
}

int rfcomm_line_status(rfcomm_session *s, uint8_t dlci, uint8_t status)
{
    rfcomm_dlc *d = dlci ? rfcomm_find(s, dlci) : NULL;

    if(!d || d->state != RFCOMM_DLC_OPEN) return RFCOMM_E_STATE;

    uint8_t values[2] = {(uint8_t)(dlci << 2 | 2 | 1), status};

    send_mcc(s, RFCOMM_MCC_RLS, true, values, 2);
    return 0;
}

int rfcomm_port(rfcomm_session *s, uint8_t dlci, const uint8_t values[7])
{
    rfcomm_dlc *d = dlci ? rfcomm_find(s, dlci) : NULL;

    if(!d || d->state != RFCOMM_DLC_OPEN) return RFCOMM_E_STATE;

    uint8_t command[8] = {(uint8_t)(dlci << 2 | 2 | 1)};

    if(values) copy(command + 1, values, 7);

    send_mcc(s, RFCOMM_MCC_RPN, true, command, values ? 8 : 1);
    return 0;
}

int rfcomm_test(rfcomm_session *s, const uint8_t *data, size_t length)
{
    if(s->state != RFCOMM_SESSION_OPEN) return RFCOMM_E_STATE;

    send_mcc(s, RFCOMM_MCC_TEST, true, data, length > TEST_MAX ? TEST_MAX : length);
    return 0;
}

int rfcomm_close(rfcomm_session *s, uint8_t dlci)
{
    rfcomm_dlc *d = dlci ? rfcomm_find(s, dlci) : NULL;

    if(!d) return RFCOMM_E_STATE;

    switch(d->state)
    {
        case RFCOMM_DLC_WAIT:
        case RFCOMM_DLC_NEGOTIATED:
            closed(s, d, RFCOMM_CLOSED_NORMAL);
            break;
        case RFCOMM_DLC_PN:
        case RFCOMM_DLC_SABM:
        case RFCOMM_DLC_OPEN:
            d->state    = RFCOMM_DLC_DISC;
            d->deadline = s->now + RFCOMM_TIMEOUT;
            send_frame(s, dlci, true, RFCOMM_DISC | RFCOMM_PF, -1, NULL, 0);
            break;
        default:
            break;
    }

    return 0;
}

// ----- What comes

/** A DLC the peer opens to one of DOS64's server channels: its DLCI's direction bit is the peer's side's. */
static rfcomm_dlc *incoming(rfcomm_session *s, uint8_t dlci)
{
    uint8_t channel = dlci >> 1;

    if(!channel || channel > RFCOMM_CHANNEL_MAX || (dlci & 1) != (s->initiator ? 1 : 0) || !s->ops->accept) return NULL;

    rfcomm_dlc *d = allocate(s, dlci);

    if(!d) return NULL;

    d->state = RFCOMM_DLC_NEGOTIATED;

    if(!s->ops->accept(s->context, s, channel, d))
    {
        d->state = RFCOMM_DLC_FREE;
        return NULL;
    }

    return d;
}

static void pn_command(rfcomm_session *s, const uint8_t *v, size_t length)
{
    if(length < 8) return;

    uint8_t     dlci = v[0] & 0x3F;
    rfcomm_dlc *d    = rfcomm_find(s, dlci);
    uint16_t    n1   = (uint16_t)(v[4] | v[5] << 8);

    if(!dlci) return;

    if(!d)
    {
        d = incoming(s, dlci);

        if(!d)
        {
            send_frame(s, dlci, false, RFCOMM_DM | RFCOMM_PF, -1, NULL, 0);
            return;
        }
    }
    else if(d->state == RFCOMM_DLC_OPEN)
    {
        // Negotiated again once open: only the answer changes nothing (5.5.3).
        uint8_t values[8];

        pn_values(s, d, d->cfc ? 0x0E : 0, values);
        send_mcc(s, RFCOMM_MCC_PN, false, values, 8);
        return;
    }

    // The peer's credit-based flow control, asked with Fh, is taken with Eh; its initial credits are DOS64's to send.
    d->cfc        = (v[1] >> 4) == 0x0F;
    d->tx_credits = d->cfc ? v[7] & 7 : 0;
    d->rx_credits = RFCOMM_CREDITS;
    d->n1         = n1 && n1 < n1_max(s) ? n1 : n1_max(s);

    uint8_t values[8];

    pn_values(s, d, d->cfc ? 0x0E : 0, values);
    values[2] = v[2] & 0x3F;
    send_mcc(s, RFCOMM_MCC_PN, false, values, 8);
}

static void pn_response(rfcomm_session *s, const uint8_t *v, size_t length)
{
    rfcomm_dlc *d = length >= 8 ? rfcomm_find(s, v[0] & 0x3F) : NULL;

    if(!d || d->state != RFCOMM_DLC_PN) return;

    uint16_t n1 = (uint16_t)(v[4] | v[5] << 8);

    // A peer of RFCOMM 1.0 answers 0: flowed with MSC and FCon/FCoff instead.
    d->cfc        = (v[1] >> 4) == 0x0E;
    d->tx_credits = d->cfc ? v[7] & 7 : 0;

    // The peer may only lower N1.
    if(n1 && n1 < d->n1) d->n1 = n1;

    d->state    = RFCOMM_DLC_SABM;
    d->deadline = s->now + RFCOMM_TIMEOUT;
    send_frame(s, d->dlci, true, RFCOMM_SABM | RFCOMM_PF, -1, NULL, 0);
}

static void mcc(rfcomm_session *s, const uint8_t *data, size_t length)
{
    while(length >= 2)
    {
        uint8_t type    = data[0] >> 2;
        bool    command = data[0] & 2;
        size_t  at      = 2;
        size_t  n       = data[1] >> 1;

        if(!(data[1] & 1))
        {
            if(length < 3) return;

            n |= (size_t)data[2] << 7;
            at = 3;
        }

        if(at + n > length) return;

        const uint8_t *v = data + at;
        rfcomm_dlc    *d = n >= 1 ? rfcomm_find(s, v[0] >> 2) : NULL;

        switch(type)
        {
            case RFCOMM_MCC_PN:
                if(command)
                    pn_command(s, v, n);
                else
                    pn_response(s, v, n);
                break;
            case RFCOMM_MCC_MSC:
                if(n < 2) break;

                if(command)
                {
                    send_mcc(s, RFCOMM_MCC_MSC, false, v, n);

                    if(d)
                    {
                        bool was = d->stopped;

                        d->remote_modem = (uint8_t)(v[1] & ~1);
                        d->stopped      = !d->cfc && (v[1] & RFCOMM_MODEM_FC);
                        event(s, d->dlci, RFCOMM_EVENT_MODEM, d->remote_modem, NULL, 0);

                        if(was && !d->stopped) tell_sent(s, d);
                    }
                }
                break;
            case RFCOMM_MCC_RPN:
                if(!command || n < 1) break;

                if(n >= 8)
                {
                    // Every setting taken, as a virtual port has no line to set: the mask sent back as it came.
                    send_mcc(s, RFCOMM_MCC_RPN, false, v, 8);

                    if(d) event(s, d->dlci, RFCOMM_EVENT_PORT, 0, v + 1, 7);
                }
                else
                {
                    // The port's settings asked for: 9600 bit/s, 8 data bits, 1 stop bit, no parity, no flow control.
                    uint8_t values[8] = {v[0], 0x03, 0x03, 0x00, 0x11, 0x13, 0x7F, 0x3F};

                    send_mcc(s, RFCOMM_MCC_RPN, false, values, 8);
                }
                break;
            case RFCOMM_MCC_RLS:
                if(!command || n < 2) break;

                send_mcc(s, RFCOMM_MCC_RLS, false, v, 2);

                if(d) event(s, d->dlci, RFCOMM_EVENT_LINE, v[1], NULL, 0);

                break;
            case RFCOMM_MCC_TEST:
                if(command)
                    send_mcc(s, RFCOMM_MCC_TEST, false, v, n);
                else
                    event(s, 0, RFCOMM_EVENT_TEST, 0, v, n);
                break;
            case RFCOMM_MCC_FCON:
            case RFCOMM_MCC_FCOFF:
                if(!command) break;

                send_mcc(s, type, false, NULL, 0);
                s->fc_stopped = type == RFCOMM_MCC_FCOFF;

                for(int i = 0; i < RFCOMM_DLCS && !s->fc_stopped; i++) tell_sent(s, &s->dlcs[i]);

                break;
            case RFCOMM_MCC_NSC:
                break;
            default:
                // Not understood: Non Supported Command, with the type as it came (5.4.6.3.8).
                if(command)
                {
                    uint8_t back = data[0];

                    send_mcc(s, RFCOMM_MCC_NSC, false, &back, 1);
                }
                break;
        }

        data += at + n;
        length -= at + n;
    }
}

static void sabm(rfcomm_session *s, uint8_t dlci)
{
    if(!dlci)
    {
        // The peer starts the multiplexer; or both did at once, and DOS64 answers too.
        if(s->state == RFCOMM_SESSION_CLOSED || s->state == RFCOMM_SESSION_OPEN ||
           s->state == RFCOMM_SESSION_CONNECTING)
        {
            send_frame(s, 0, false, RFCOMM_UA | RFCOMM_PF, -1, NULL, 0);

            if(s->state != RFCOMM_SESSION_CLOSED) return;

            // DLCs DOS64 asked for on the peer's session before it started.
            s->state = RFCOMM_SESSION_OPEN;

            for(int i = 0; i < RFCOMM_DLCS; i++)
                if(s->dlcs[i].state == RFCOMM_DLC_WAIT) start_dlc(s, &s->dlcs[i]);
        }
        else
            send_frame(s, 0, false, RFCOMM_DM | RFCOMM_PF, -1, NULL, 0);

        return;
    }

    rfcomm_dlc *d = rfcomm_find(s, dlci);

    if(s->state != RFCOMM_SESSION_OPEN || (d && d->state != RFCOMM_DLC_NEGOTIATED && d->state != RFCOMM_DLC_OPEN))
    {
        send_frame(s, dlci, false, RFCOMM_DM | RFCOMM_PF, -1, NULL, 0);
        return;
    }

    if(!d)
    {
        // Without PN: N1's default, and no credits (5.5.3).
        d = incoming(s, dlci);

        if(!d)
        {
            send_frame(s, dlci, false, RFCOMM_DM | RFCOMM_PF, -1, NULL, 0);
            return;
        }

        d->n1 = RFCOMM_N1_DEFAULT < n1_max(s) ? RFCOMM_N1_DEFAULT : n1_max(s);
    }

    send_frame(s, dlci, false, RFCOMM_UA | RFCOMM_PF, -1, NULL, 0);

    if(d->state != RFCOMM_DLC_OPEN) opened(s, d);
}

static void ua(rfcomm_session *s, uint8_t dlci)
{
    if(!dlci)
    {
        if(s->state == RFCOMM_SESSION_CONNECTING)
        {
            s->state    = RFCOMM_SESSION_OPEN;
            s->deadline = 0;

            for(int i = 0; i < RFCOMM_DLCS; i++)
                if(s->dlcs[i].state == RFCOMM_DLC_WAIT) start_dlc(s, &s->dlcs[i]);

            // Its DLCs were given up while it started.
            if(s->initiator && !rfcomm_dlcs(s)) rfcomm_end(s);
        }
        else if(s->state == RFCOMM_SESSION_CLOSING)
            session_ended(s, RFCOMM_CLOSED_NORMAL);

        return;
    }

    rfcomm_dlc *d = rfcomm_find(s, dlci);

    if(d && d->state == RFCOMM_DLC_SABM)
        opened(s, d);
    else if(d && d->state == RFCOMM_DLC_DISC)
        closed(s, d, RFCOMM_CLOSED_NORMAL);
}

static void dm(rfcomm_session *s, uint8_t dlci)
{
    if(!dlci)
    {
        if(s->state == RFCOMM_SESSION_CONNECTING || s->state == RFCOMM_SESSION_CLOSING)
            session_ended(s, s->state == RFCOMM_SESSION_CLOSING ? RFCOMM_CLOSED_NORMAL : RFCOMM_CLOSED_REFUSED);

        return;
    }

    rfcomm_dlc *d = rfcomm_find(s, dlci);

    if(d) closed(s, d, d->state == RFCOMM_DLC_DISC ? RFCOMM_CLOSED_NORMAL : RFCOMM_CLOSED_REFUSED);
}

static void disc(rfcomm_session *s, uint8_t dlci)
{
    if(!dlci)
    {
        send_frame(s, 0, false, RFCOMM_UA | RFCOMM_PF, -1, NULL, 0);
        session_ended(s, RFCOMM_CLOSED_NORMAL);
        return;
    }

    rfcomm_dlc *d = rfcomm_find(s, dlci);

    send_frame(s, dlci, false, (d ? RFCOMM_UA : RFCOMM_DM) | RFCOMM_PF, -1, NULL, 0);

    if(d) closed(s, d, RFCOMM_CLOSED_NORMAL);
}

static void uih(rfcomm_session *s, const rfcomm_parsed *f)
{
    if(!f->dlci)
    {
        mcc(s, f->data, f->length);
        return;
    }

    rfcomm_dlc *d = rfcomm_find(s, f->dlci);

    if(!d || d->state != RFCOMM_DLC_OPEN) return;

    if(f->credits > 0)
    {
        d->tx_credits = (uint16_t)(d->tx_credits + f->credits);
        tell_sent(s, d);
    }

    if(!f->length || d->state != RFCOMM_DLC_OPEN) return;

    if(d->cfc && d->rx_credits) d->rx_credits--;

    event(s, f->dlci, RFCOMM_EVENT_DATA, 0, f->data, f->length);

    d = rfcomm_find(s, f->dlci);

    if(d) give_credits(s, d);
}

void rfcomm_input(rfcomm_session *s, const uint8_t *frame, size_t length)
{
    if(length < 4) return;

    rfcomm_dlc   *d = rfcomm_find(s, frame[0] >> 2);
    rfcomm_parsed f;

    if(!rfcomm_parse(frame, length, d && d->cfc && d->state == RFCOMM_DLC_OPEN, &f)) return;

    switch(f.control & ~RFCOMM_PF)
    {
        case RFCOMM_SABM:
            sabm(s, f.dlci);
            break;
        case RFCOMM_UA:
            ua(s, f.dlci);
            break;
        case RFCOMM_DM:
            dm(s, f.dlci);
            break;
        case RFCOMM_DISC:
            disc(s, f.dlci);
            break;
        case RFCOMM_UIH:
            uih(s, &f);
            break;
        default:
            break;
    }
}
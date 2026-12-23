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
 * @file rfcomm.h
 * @brief RFCOMM's multiplexer on one L2CAP channel, what touches no controller (D383): frames built and taken apart
 * with their FCS, the multiplexer started and ended, data link connections opened and closed as client and as server,
 * credit-based flow control, and the multiplexer's control commands (PN, MSC, RPN, RLS, Test, FCon and FCoff, NSC).
 *
 * Written from the Bluetooth RFCOMM specification 1.2 and the parts of ETSI TS 07.10 it keeps. A session is the
 * multiplexer on one L2CAP channel to PSM 3; its initiator is the side that sent the SABM on DLCI 0. A data link
 * connection (DLC) is known by its DLCI, its server channel shifted left once and the direction bit: the server
 * channels of the side that did not start the session are reached on even DLCIs, those of the initiator on odd ones.
 * The session hands its frames to the caller's send function, which sends them on the L2CAP channel, and tells the
 * caller of DLCs opened and closed, their data and their modem status through its event function. It never waits and
 * never allocates: the caller keeps the session, and calls it from one context at a time.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_RFCOMM_H
#define DOS64_DRIVERS_BLUETOOTH_RFCOMM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define RFCOMM_PSM 0x0003

#define RFCOMM_CHANNEL_MAX 30     ///< Server channels are 1 to 30.
#define RFCOMM_DLCS        8      ///< DLCs a session has open at once.
#define RFCOMM_OVERHEAD    6      ///< Address, control, two bytes of length, credits and FCS around a frame's data.
#define RFCOMM_N1_DEFAULT  127    ///< The longest data of a frame when PN does not say (TS 07.10, 5.7.2).
#define RFCOMM_N1_MAX      1018   ///< DOS64's longest: what an L2CAP SDU of 1024 bytes carries.
#define RFCOMM_CREDITS     7      ///< Frames the peer may send before DOS64 gives it more.
#define RFCOMM_TIMEOUT     20000  ///< Milliseconds SABM, DISC and PN wait for their answer (T1, 5.3).

/// Frame types, the control field without its P/F bit (TS 07.10, 5.2.1.3).
#define RFCOMM_SABM 0x2F
#define RFCOMM_UA   0x63
#define RFCOMM_DM   0x0F
#define RFCOMM_DISC 0x43
#define RFCOMM_UIH  0xEF
#define RFCOMM_PF   0x10

/// The multiplexer's control commands, their type field (TS 07.10, 5.4.6.3; RFCOMM, 4).
#define RFCOMM_MCC_PN    0x20
#define RFCOMM_MCC_TEST  0x08
#define RFCOMM_MCC_FCON  0x28
#define RFCOMM_MCC_FCOFF 0x18
#define RFCOMM_MCC_MSC   0x38
#define RFCOMM_MCC_NSC   0x04
#define RFCOMM_MCC_RPN   0x24
#define RFCOMM_MCC_RLS   0x14

/// The V.24 signals of MSC (5.4.6.3.7), as rfcomm_modem() takes them and RFCOMM_EVENT_MODEM tells them.
#define RFCOMM_MODEM_FC      0x02  ///< Flow control: the sender cannot take frames.
#define RFCOMM_MODEM_RTC     0x04  ///< Ready to communicate (DSR, DTR).
#define RFCOMM_MODEM_RTR     0x08  ///< Ready to receive (RTS, CTS).
#define RFCOMM_MODEM_IC      0x40  ///< Incoming call (RI).
#define RFCOMM_MODEM_DV      0x80  ///< Data valid (DCD).
#define RFCOMM_MODEM_DEFAULT (RFCOMM_MODEM_RTC | RFCOMM_MODEM_RTR | RFCOMM_MODEM_DV)

/// What rfcomm_ops.event tells.
#define RFCOMM_EVENT_OPENED  1  ///< A DLC is open; value its N1, the longest data a frame carries.
#define RFCOMM_EVENT_CLOSED  2  ///< A DLC closed or could not open: value RFCOMM_CLOSED_*.
#define RFCOMM_EVENT_DATA    3  ///< Data came on a DLC.
#define RFCOMM_EVENT_SENT    4  ///< A DLC that could not send (no credits, or flow stopped) may send again.
#define RFCOMM_EVENT_MODEM   5  ///< The peer's modem status for a DLC: value its RFCOMM_MODEM_* signals.
#define RFCOMM_EVENT_LINE    6  ///< The peer's remote line status (RLS) for a DLC: value its status byte.
#define RFCOMM_EVENT_PORT    7  ///< The peer set a DLC's port (RPN): data its 7 values after the DLCI.
#define RFCOMM_EVENT_TEST    8  ///< The answer to rfcomm_test() came, with its data; DLCI 0.
#define RFCOMM_EVENT_SESSION 9  ///< The session ended (value RFCOMM_CLOSED_*): its L2CAP channel may be closed.

/// Why a DLC or the session closed.
#define RFCOMM_CLOSED_NORMAL  0
#define RFCOMM_CLOSED_REFUSED -1  ///< The peer answered DM: nobody listens on the channel, or it refused.
#define RFCOMM_CLOSED_TIMEOUT -2  ///< No answer came.
#define RFCOMM_CLOSED_SESSION -3  ///< The session, or its L2CAP channel, went.

/// What rfcomm_send() and the others return besides 0.
#define RFCOMM_E_STATE -1  ///< No such DLC open.
#define RFCOMM_E_SIZE  -2  ///< Longer than the DLC's N1.
#define RFCOMM_E_BUSY  -3  ///< No credits, or the peer stopped the flow: RFCOMM_EVENT_SENT tells when to try again.
#define RFCOMM_E_ROOM  -4  ///< No DLC free, or the channel is taken.

/// A DLC's states.
#define RFCOMM_DLC_FREE       0
#define RFCOMM_DLC_WAIT       1  ///< To be opened once the session is open.
#define RFCOMM_DLC_PN         2  ///< Its PN sent, waiting for the answer.
#define RFCOMM_DLC_SABM       3  ///< Its SABM sent.
#define RFCOMM_DLC_NEGOTIATED 4  ///< The peer sent PN for it: its SABM is awaited.
#define RFCOMM_DLC_OPEN       5
#define RFCOMM_DLC_DISC       6  ///< Its DISC sent.

/// The session's states.
#define RFCOMM_SESSION_CLOSED     0
#define RFCOMM_SESSION_CONNECTING 1  ///< SABM on DLCI 0 sent.
#define RFCOMM_SESSION_OPEN       2
#define RFCOMM_SESSION_CLOSING    3  ///< DISC on DLCI 0 sent.

    typedef struct rfcomm_session rfcomm_session;

    /** A data link connection. */
    typedef struct
    {
        uint8_t  state;  ///< RFCOMM_DLC_*.
        uint8_t  dlci;
        bool     cfc;           ///< Credit-based flow control, as PN agreed.
        bool     stopped;       ///< The peer stopped the flow: MSC's FC, or FCoff.
        bool     want_sent;     ///< A send was refused: RFCOMM_EVENT_SENT once it may go.
        uint8_t  local_modem;   ///< DOS64's V.24 signals.
        uint8_t  remote_modem;  ///< The peer's.
        uint16_t n1;            ///< The longest data of a frame, both ways.
        uint16_t tx_credits;    ///< Frames DOS64 may send.
        uint16_t rx_credits;    ///< Frames the peer may send.
        uint64_t deadline;      ///< When its PN, SABM or DISC is given up; 0 for none.
        void    *owner;         ///< The caller's.
    } rfcomm_dlc;

    typedef struct
    {
        /** Sends a frame on the session's L2CAP channel. */
        void (*send)(void *context, rfcomm_session *session, const uint8_t *frame, size_t length);

        /** Tells of a DLC (RFCOMM_EVENT_*), or of the session (DLCI 0). @p data is valid only during the call. */
        void (*event)(void *context, rfcomm_session *session, uint8_t dlci, int event, int value, const uint8_t *data,
                      size_t length);

        /**
         * The peer opens a DLC to DOS64's server channel @p channel: true to take it, setting @p dlc->owner. NULL
         * refuses all.
         */
        bool (*accept)(void *context, rfcomm_session *session, uint8_t channel, rfcomm_dlc *dlc);
    } rfcomm_ops;

    /** RFCOMM's multiplexer on one L2CAP channel. */
    struct rfcomm_session
    {
        uint8_t           state;  ///< RFCOMM_SESSION_*.
        bool              initiator;
        uint16_t          mtu;  ///< The longest frame the peer's L2CAP channel takes.
        uint64_t          now;  ///< Milliseconds, which the caller sets before each call.
        uint64_t          deadline;
        const rfcomm_ops *ops;
        void             *context;
        bool              fc_stopped;  ///< FCoff: the peer takes no frames on any DLC.
        uint8_t           frame[RFCOMM_N1_MAX + RFCOMM_OVERHEAD];
        rfcomm_dlc        dlcs[RFCOMM_DLCS];
    };

    /**
     * Sets a session up on an L2CAP channel open, whose peer takes frames of @p mtu bytes. @p initiator: DOS64 starts
     * the multiplexer with rfcomm_start(); otherwise it waits for the peer's SABM.
     */
    void rfcomm_init(rfcomm_session *session, bool initiator, uint16_t mtu, const rfcomm_ops *ops, void *context);

    /** Starts the multiplexer, as its initiator: SABM on DLCI 0. */
    void rfcomm_start(rfcomm_session *session);

    /** Takes a frame that came on the L2CAP channel. */
    void rfcomm_input(rfcomm_session *session, const uint8_t *frame, size_t length);

    /**
     * Opens a DLC to the peer's server channel @p channel for @p owner, once the session is open: PN, then SABM. Its
     * DLCI, or RFCOMM_E_ROOM. RFCOMM_EVENT_OPENED or RFCOMM_EVENT_CLOSED tells how it went.
     */
    int rfcomm_open(rfcomm_session *session, uint8_t channel, void *owner);

    /** Sends data on an open DLC, at most its N1 bytes: 0, or RFCOMM_E_*. */
    int rfcomm_send(rfcomm_session *session, uint8_t dlci, const uint8_t *data, size_t length);

    /** Sets DOS64's modem status on a DLC (RFCOMM_MODEM_*), sending MSC: 0, or RFCOMM_E_STATE. */
    int rfcomm_modem(rfcomm_session *session, uint8_t dlci, uint8_t signals);

    /** Sends the remote line status (RLS) of a DLC, its status byte: 0, or RFCOMM_E_STATE. */
    int rfcomm_line_status(rfcomm_session *session, uint8_t dlci, uint8_t status);

    /**
     * Sends a DLC's port settings (RPN): the 7 bytes after the DLCI (rate, format, flow control, XON, XOFF, the mask)
     * or, with @p values NULL, asks for the peer's. 0, or RFCOMM_E_STATE.
     */
    int rfcomm_port(rfcomm_session *session, uint8_t dlci, const uint8_t values[7]);

    /** Sends a Test command with up to 64 bytes: RFCOMM_EVENT_TEST tells its answer. 0, or RFCOMM_E_STATE. */
    int rfcomm_test(rfcomm_session *session, const uint8_t *data, size_t length);

    /** Closes a DLC: RFCOMM_EVENT_CLOSED tells when it is. 0, or RFCOMM_E_STATE. */
    int rfcomm_close(rfcomm_session *session, uint8_t dlci);

    /** Ends the session: DISC on DLCI 0, its DLCs closed. RFCOMM_EVENT_SESSION tells when it ended. */
    void rfcomm_end(rfcomm_session *session);

    /** Gives up what waited too long, at session->now. */
    void rfcomm_timeouts(rfcomm_session *session);

    /** The L2CAP channel went: every DLC closed with RFCOMM_CLOSED_SESSION, nothing sent. */
    void rfcomm_down(rfcomm_session *session);

    /** The DLC of DLCI @p dlci, open or being opened: NULL when there is none. */
    rfcomm_dlc *rfcomm_find(rfcomm_session *session, uint8_t dlci);

    /** The DLCs open or being opened: their count. The session ends when it has none (rfcomm_close()). */
    int rfcomm_dlcs(const rfcomm_session *session);

    /** TS 07.10's FCS of @p length bytes: what the frame's last byte holds. */
    uint8_t rfcomm_fcs(const uint8_t *data, size_t length);

    /**
     * Builds a frame in @p out (room for @p length + RFCOMM_OVERHEAD bytes): its address from @p dlci and @p cr, its
     * control @p control (with RFCOMM_PF to set P/F), @p credits before the data when not negative (a UIH with P/F),
     * then the data and the FCS. Its length.
     */
    size_t rfcomm_frame(uint8_t *out, uint8_t dlci, bool cr, uint8_t control, int credits, const uint8_t *data,
                        size_t length);

    /** A frame taken apart by rfcomm_parse(). */
    typedef struct
    {
        uint8_t        dlci;
        bool           cr;
        uint8_t        control;  ///< With its P/F bit.
        int            credits;  ///< -1 when the frame has none.
        const uint8_t *data;
        size_t         length;
    } rfcomm_parsed;

    /** Takes a frame apart, checking its FCS: false when it is malformed. */
    bool rfcomm_parse(const uint8_t *frame, size_t length, bool cfc_credits, rfcomm_parsed *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_RFCOMM_H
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
 * @file usbmux.h
 * @brief usbmux: the protocol on an iPhone's management interface (FF/FE/02), and TCP-like connections over it.
 *
 * The iPhone's services, lockdown first, are reached through connections to its ports over one pair of bulk
 * endpoints. Each packet starts with a header, 8 bytes until both sides speak version 2, 16 after: the protocol, the
 * packet's length with the header, and in version 2 a magic, FEEDFACE from the host and FACEFACE from the iPhone, and
 * two sequence numbers. The host sends its
 * version, 2.0, and on the iPhone's answer of version 2 a SETUP packet; then connections are opened with a TCP header
 * of 20 bytes and SYN, answered with SYN and ACK, and carry data with ACK alone. Each packet the iPhone sends is
 * acknowledged at once, and anything but ACK on a connection ends it. The facts are from usbmuxd, GPL-2.0-only or
 * GPL-3.0-only, whose code is not used.
 *
 * This file knows no USB: its user gives it what the bulk IN endpoint brings, in transfers that may split a packet,
 * and a function that sends one packet on the bulk OUT endpoint. Nothing here waits, and nothing is allocated: the
 * user keeps a usbmux, about 82 KiB, for each iPhone.
 */

#ifndef DOS64_USBMUX_H
#define DOS64_USBMUX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define USBMUX_PROTOCOL_VERSION 0
#define USBMUX_PROTOCOL_CONTROL 1
#define USBMUX_PROTOCOL_SETUP   2
#define USBMUX_PROTOCOL_TCP     6

#define USBMUX_MAGIC        0xFEEDFACEu  ///< In the host's headers.
#define USBMUX_DEVICE_MAGIC 0xFACEFACEu  ///< In the iPhone's.

#define USBMUX_HEADER_V1 8   ///< Protocol and length.
#define USBMUX_HEADER_V2 16  ///< And the magic, the host's sequence number and the last the iPhone sent.
#define USBMUX_TCP       20  ///< A TCP header without options, as the connections' packets carry.

/// The TCP flags usbmux uses.
#define USBMUX_FIN 0x01
#define USBMUX_SYN 0x02
#define USBMUX_RST 0x04
#define USBMUX_ACK 0x10

/// The window the host offers, in bytes: sent shifted right by 8, as the iPhone reads it shifted left by 8.
#define USBMUX_WINDOW 131072u

/// The most an iPhone's packet holds, and the most the host sends in one.
#define USBMUX_MRU 65536u
#define USBMUX_MTU 16384u

/// The data a packet the host sends carries at most.
#define USBMUX_PAYLOAD (USBMUX_MTU - USBMUX_HEADER_V2 - USBMUX_TCP)

#define USBMUX_CONNECTIONS 8

    typedef struct usbmux            usbmux;
    typedef struct usbmux_connection usbmux_connection;

    /** What the user gives the multiplexer: the way to the iPhone, and what it is told. */
    typedef struct
    {
        void *context;

        /** Sends one packet on the bulk OUT endpoint, ended as USB needs: false when it could not be sent. */
        bool (*send)(void *context, const uint8_t *packet, uint32_t length);

        /** The handshake ended: the version the iPhone speaks, 1 or 2, or 0 when it answered with another. */
        void (*ready)(void *context, int version);

        /** A message on the CONTROL protocol: @p type 3 an error, 5 a warning, 7 information; the text is not ended. */
        void (*message)(void *context, int type, const char *text, uint32_t length);
    } usbmux_host;

    /** What a connection's user is told; each is called from usbmux_input(), or from the call that caused it. */
    typedef struct
    {
        void *context;

        /** The iPhone accepted the connection, or refused it (@p accepted false), and the connection is free again. */
        void (*connected)(void *context, usbmux_connection *c, bool accepted);

        /** Data from the iPhone, acknowledged already. */
        void (*received)(void *context, usbmux_connection *c, const uint8_t *data, uint32_t length);

        /** The iPhone acknowledged data, so more may be sent; may be NULL. */
        void (*writable)(void *context, usbmux_connection *c);

        /** The iPhone ended the connection, which is free again. */
        void (*closed)(void *context, usbmux_connection *c);
    } usbmux_handler;

    typedef enum
    {
        USBMUX_FREE,
        USBMUX_CONNECTING,  ///< SYN sent.
        USBMUX_CONNECTED,
    } usbmux_connection_state;

    struct usbmux_connection
    {
        usbmux                 *mux;
        usbmux_connection_state state;
        uint16_t                port;         ///< The host's: from 1, never 0.
        uint16_t                device_port;  ///< The iPhone's service, as 62078 for lockdown.
        uint32_t                tx_seq;       ///< The next byte the host sends.
        uint32_t                tx_ack;       ///< The next byte the host expects from the iPhone.
        uint32_t                rx_ack;       ///< The iPhone has every byte before it.
        uint32_t                rx_window;    ///< The bytes it takes from rx_ack on.
        usbmux_handler          handler;
    };

    typedef enum
    {
        USBMUX_IDLE,
        USBMUX_HANDSHAKE,  ///< Version sent, waiting for the iPhone's.
        USBMUX_ACTIVE,
        USBMUX_FAILED,  ///< The iPhone speaks another version, or a packet could not be sent.
    } usbmux_state;

    struct usbmux
    {
        usbmux_host       host;
        usbmux_state      state;
        int               version;  ///< 0 until the iPhone answers, then 1 or 2.
        uint16_t          tx_seq;   ///< Version 2: the host's next packet's number.
        uint16_t          rx_seq;   ///< Version 2: the number the iPhone sent last, echoed.
        uint16_t          next_port;
        uint32_t          pending;  ///< Bytes of a packet gathered in in.
        usbmux_connection connections[USBMUX_CONNECTIONS];
        uint8_t           in[USBMUX_MRU];
        uint8_t           out[USBMUX_MTU];
    };

    /** Sets @p m up for an iPhone, and sends the host's version: false when it could not be sent. */
    bool usbmux_start(usbmux *m, const usbmux_host *host);

    /**
     * Takes what one bulk IN transfer brought: the packets in it, and the start of one a later transfer ends. A
     * transfer that starts with a header no packet has is dropped.
     */
    void usbmux_input(usbmux *m, const uint8_t *data, uint32_t length);

    /** Opens a connection to the iPhone's @p port, which @p handler hears of: NULL when none is free or it fails. */
    usbmux_connection *usbmux_connect(usbmux *m, uint16_t port, const usbmux_handler *handler);

    /**
     * Sends what of @p length bytes fits the iPhone's window, in packets of USBMUX_PAYLOAD bytes at most: the bytes
     * sent, which may be fewer, the rest to send when the handler hears it is writable; -1 when a packet could not be
     * sent.
     */
    int32_t usbmux_send(usbmux_connection *c, const uint8_t *data, uint32_t length);

    /** Ends a connection with RST, and frees it. */
    void usbmux_close(usbmux_connection *c);

    /** Frees every connection, without telling the iPhone: it is gone. */
    void usbmux_stop(usbmux *m);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USBMUX_H
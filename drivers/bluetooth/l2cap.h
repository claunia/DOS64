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
 * @file l2cap.h
 * @brief Bluetooth's Logical Link Control and Adaptation Protocol on one connection, what touches no controller
 * (D358, D370): PDUs put together from ACL packets, the signalling channels of BR/EDR and LE, channels opened,
 * configured and closed, LE's credit-based channels with their credits, and LE's fixed channels.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part A. BR/EDR's channels use the basic mode only, with
 * an MTU of their own; LE's credit-based ones segment their SDUs into K-frames and count credits both ways. The link
 * hands its PDUs to the caller's send function, which cuts them into ACL packets as the controller's buffers allow, and
 * tells the caller of channels opened and closed and of their data through its event function. It never waits and
 * never allocates: the caller keeps the link, and calls it from one context at a time.
 *
 * The kernel's interface to channels, for the profiles, is in bluetooth.h.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_L2CAP_H
#define DOS64_DRIVERS_BLUETOOTH_L2CAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hci.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define L2CAP_HEADER 4  ///< A PDU's basic header: its payload's length and its channel.

/// Fixed channels (volume 3, part A, 2.1).
#define L2CAP_CID_SIGNALLING     0x0001  ///< BR/EDR's signalling.
#define L2CAP_CID_CONNECTIONLESS 0x0002
#define L2CAP_CID_ATT            0x0004  ///< LE's attribute protocol.
#define L2CAP_CID_LE_SIGNALLING  0x0005
#define L2CAP_CID_SMP            0x0006  ///< LE's security manager.
#define L2CAP_CID_BREDR_SMP      0x0007
#define L2CAP_CID_DYNAMIC        0x0040  ///< The first channel opened.
#define L2CAP_CID_LE_DYNAMIC_MAX 0x007F  ///< LE's last.

/// Protocol and service multiplexers DOS64's profiles use.
#define L2CAP_PSM_SDP           0x0001
#define L2CAP_PSM_HID_CONTROL   0x0011
#define L2CAP_PSM_HID_INTERRUPT 0x0013
#define L2CAP_PSM_AVCTP         0x0017
#define L2CAP_PSM_AVDTP         0x0019

#define L2CAP_MTU         1024  ///< What DOS64's channels take: an SDU of BR/EDR or LE.
#define L2CAP_MTU_DEFAULT 672   ///< BR/EDR's, until a configuration tells another.
#define L2CAP_MTU_MIN     48    ///< BR/EDR's least.
#define L2CAP_LE_MTU_MIN  23    ///< LE's least, MTU and MPS.
#define L2CAP_LE_MPS      247   ///< The longest K-frame payload DOS64 takes.
#define L2CAP_LE_CREDITS  8     ///< K-frames a peer may send before DOS64 gives it more.
#define L2CAP_PDU_MAX     (L2CAP_HEADER + L2CAP_MTU)
#define L2CAP_CHANNELS    8  ///< Channels a connection, besides the fixed ones.

#define L2CAP_TIMEOUT         20000  ///< Milliseconds a request waits for its response.
#define L2CAP_PENDING_TIMEOUT 60000  ///< And a connection the peer said is pending.
#define L2CAP_INFO_TIMEOUT    5000   ///< An information request's, after which channels are asked for anyway.

/// Signalling commands' codes (volume 3, part A, 4).
#define L2CAP_COMMAND_REJECT            0x01
#define L2CAP_CONNECTION_REQUEST        0x02
#define L2CAP_CONNECTION_RESPONSE       0x03
#define L2CAP_CONFIGURATION_REQUEST     0x04
#define L2CAP_CONFIGURATION_RESPONSE    0x05
#define L2CAP_DISCONNECTION_REQUEST     0x06
#define L2CAP_DISCONNECTION_RESPONSE    0x07
#define L2CAP_ECHO_REQUEST              0x08
#define L2CAP_ECHO_RESPONSE             0x09
#define L2CAP_INFORMATION_REQUEST       0x0A
#define L2CAP_INFORMATION_RESPONSE      0x0B
#define L2CAP_PARAMETER_UPDATE_REQUEST  0x12
#define L2CAP_PARAMETER_UPDATE_RESPONSE 0x13
#define L2CAP_LE_CONNECTION_REQUEST     0x14
#define L2CAP_LE_CONNECTION_RESPONSE    0x15
#define L2CAP_FLOW_CONTROL_CREDIT       0x16

/// Command Reject's reasons.
#define L2CAP_REJECT_NOT_UNDERSTOOD 0x0000
#define L2CAP_REJECT_MTU_EXCEEDED   0x0001
#define L2CAP_REJECT_INVALID_CID    0x0002

/// Connection Response's results, BR/EDR's (from 0) and LE's (from 0 too, its own numbers past 4).
#define L2CAP_RESULT_SUCCESS           0x0000
#define L2CAP_RESULT_PENDING           0x0001
#define L2CAP_RESULT_PSM_NOT_SUPPORTED 0x0002
#define L2CAP_RESULT_SECURITY_BLOCK    0x0003
#define L2CAP_RESULT_NO_RESOURCES      0x0004
#define L2CAP_RESULT_INVALID_SOURCE    0x0006
#define L2CAP_RESULT_SOURCE_TAKEN      0x0007
#define L2CAP_LE_RESULT_INVALID_SOURCE 0x0009
#define L2CAP_LE_RESULT_SOURCE_TAKEN   0x000A
#define L2CAP_LE_RESULT_UNACCEPTABLE   0x000B

/// Configuration Response's results.
#define L2CAP_CONFIG_SUCCESS      0x0000
#define L2CAP_CONFIG_UNACCEPTABLE 0x0001
#define L2CAP_CONFIG_REJECTED     0x0002
#define L2CAP_CONFIG_UNKNOWN      0x0003
#define L2CAP_CONFIG_PENDING      0x0004

/// Configuration options' types; 80h marks a hint, which may be left out when not understood.
#define L2CAP_OPTION_MTU   0x01
#define L2CAP_OPTION_FLUSH 0x02
#define L2CAP_OPTION_QOS   0x03
#define L2CAP_OPTION_RFC   0x04
#define L2CAP_OPTION_FCS   0x05
#define L2CAP_OPTION_HINT  0x80

/// Information Request's types, and the extended features DOS64 tells.
#define L2CAP_INFO_CONNECTIONLESS_MTU 0x0001
#define L2CAP_INFO_FEATURES           0x0002
#define L2CAP_INFO_FIXED_CHANNELS     0x0003
#define L2CAP_FEATURE_FIXED_CHANNELS  0x00000080

/// A channel's states.
#define L2CAP_CLOSED          0
#define L2CAP_WAIT_INFO       1  ///< To be asked for once the information requests are answered (BR/EDR).
#define L2CAP_WAIT_CONNECT    2  ///< Its Connection Request sent.
#define L2CAP_CONFIG          3  ///< Being configured, both ways (BR/EDR).
#define L2CAP_OPEN            4
#define L2CAP_WAIT_DISCONNECT 5  ///< Its Disconnection Request sent.

/// What l2cap_ops.event tells.
#define L2CAP_EVENT_OPENED 1  ///< The channel is open.
#define L2CAP_EVENT_CLOSED 2  ///< The channel is closed, or could not be opened: value tells why (L2CAP_CLOSED_*).
#define L2CAP_EVENT_DATA   3  ///< An SDU came on the channel; or, with no channel, a PDU on fixed channel cid.
#define L2CAP_EVENT_SENT   4  ///< LE: the SDU l2cap_send() could not send whole has gone; another may be sent.
#define L2CAP_EVENT_ECHO   5  ///< An Echo Response came, with its data.
#define L2CAP_EVENT_INFO   6  ///< The information requests are answered: link->features, link->fixed_channels.

/// Why a channel closed, in L2CAP_EVENT_CLOSED's value: 0, or a Connection Response's result, or one of these.
#define L2CAP_CLOSED_NORMAL   0
#define L2CAP_CLOSED_TIMEOUT  -1  ///< A request had no answer.
#define L2CAP_CLOSED_LINK     -2  ///< The connection went.
#define L2CAP_CLOSED_CONFIG   -3  ///< No configuration both sides accept.
#define L2CAP_CLOSED_PROTOCOL -4  ///< The peer broke LE's credit rules, or a size.
#define L2CAP_CLOSED_REJECTED -5  ///< The peer rejected the request.

/// What l2cap_send() returns besides 0.
#define L2CAP_E_STATE -1  ///< The channel is not open.
#define L2CAP_E_SIZE  -2  ///< The SDU is longer than the peer takes.
#define L2CAP_E_BUSY  -3  ///< LE: the SDU before is still going, waiting for credits.

    typedef struct l2cap_link l2cap_link;

    /** A channel of a connection. */
    typedef struct
    {
        uint8_t  state;   ///< L2CAP_*.
        uint8_t  config;  ///< BR/EDR: which ways are configured.
        uint8_t  ident;   ///< The identifier of the request waiting for its answer.
        uint8_t  tries;   ///< Configuration requests sent.
        bool     le;      ///< A credit-based channel of LE.
        bool     incoming;
        bool     tx_busy;   ///< LE: an SDU goes, waiting for credits.
        bool     tx_first;  ///< LE: its first K-frame is still to go.
        uint16_t psm;
        uint16_t local_cid, remote_cid;
        uint16_t local_mtu;              ///< The longest SDU DOS64 takes.
        uint16_t remote_mtu;             ///< And the peer: what may be sent.
        uint16_t local_mps, remote_mps;  ///< LE's K-frames' payloads.
        uint16_t tx_credits;             ///< K-frames DOS64 may send.
        uint16_t rx_credits;             ///< And the peer.
        uint64_t deadline;               ///< When the request waiting gives up; 0 for none.

        const void *owner;  ///< The caller's, for its own use.
        void       *owner_context;

        uint16_t rx_length, rx_have;  ///< LE: the SDU coming, and how much has come.
        uint16_t tx_length, tx_sent;  ///< LE: the SDU going.
        uint8_t  rx[L2CAP_MTU];
        uint8_t  tx[L2CAP_MTU];
    } l2cap_channel;

    /** What a link calls: the caller's functions. */
    typedef struct
    {
        /** Sends a PDU, its basic header and payload, which the caller cuts into ACL packets. */
        void (*send)(void *context, l2cap_link *link, const uint8_t *pdu, size_t length);

        /**
         * Tells of a channel (L2CAP_EVENT_*): @p channel is NULL for a fixed channel's data, an echo and the
         * information; @p value is the reason a channel closed; @p data and @p length an SDU or an echo's data.
         */
        void (*event)(void *context, l2cap_link *link, l2cap_channel *channel, uint16_t cid, int event, int value,
                      const uint8_t *data, size_t length);

        /**
         * A peer asks for a channel to @p channel->psm (an SPSM on LE): true to take it, setting the channel's owner.
         * NULL refuses all.
         */
        bool (*accept)(void *context, l2cap_link *link, l2cap_channel *channel);

        /**
         * LE: the peripheral asks for other connection parameters, already checked against the specification's
         * limits: true to take them, as the caller then asks the controller with LE Connection Update. NULL takes
         * them, without updating.
         */
        bool (*parameters)(void *context, l2cap_link *link, const hci_le_parameters *p);
    } l2cap_ops;

    /** A connection's L2CAP. */
    struct l2cap_link
    {
        bool             le;
        bool             central;  ///< DOS64's role.
        uint16_t         handle;   ///< The connection's, for the caller.
        const l2cap_ops *ops;
        void            *context;
        uint64_t         now;  ///< Milliseconds, which the caller sets before each call.

        uint8_t  next_ident;
        uint8_t  info;  ///< 0 nothing asked, 1 features asked, 2 fixed channels asked, 3 answered.
        uint8_t  info_ident, echo_ident;
        uint64_t info_deadline;
        uint32_t features;        ///< The peer's extended features, BR/EDR.
        uint64_t fixed_channels;  ///< And its fixed channels.

        // A PDU being put together.
        uint16_t rx_have, rx_need;
        bool     rx_dropping;
        uint32_t rx_dropped;  ///< PDUs dropped: too long, cut short, or continued with no start.
        uint8_t  rx[L2CAP_PDU_MAX];

        l2cap_channel channels[L2CAP_CHANNELS];
    };

    /** Sets a link up for connection @p handle; nothing is sent until l2cap_start(). */
    void l2cap_link_init(l2cap_link *link, uint16_t handle, bool le, bool central, const l2cap_ops *ops, void *context);

    /** Starts the link once its connection is made: on BR/EDR, asks for the peer's extended features. */
    void l2cap_start(l2cap_link *link);

    /** Takes an ACL packet's data and its packet boundary flag (HCI_ACL_*), handling each PDU it completes. */
    void l2cap_acl_in(l2cap_link *link, uint8_t boundary, const uint8_t *data, size_t length);

    /** Handles a whole PDU, its basic header and payload. */
    void l2cap_pdu_in(l2cap_link *link, const uint8_t *pdu, size_t length);

    /**
     * Opens a channel to @p psm (an SPSM on LE) for @p owner: on BR/EDR, once the information requests are answered;
     * NULL when the link has no room. L2CAP_EVENT_OPENED or L2CAP_EVENT_CLOSED tells how it went.
     */
    l2cap_channel *l2cap_connect(l2cap_link *link, uint16_t psm, const void *owner, void *owner_context);

    /** Sends an SDU on an open channel: 0, or L2CAP_E_*. */
    int l2cap_send(l2cap_link *link, l2cap_channel *channel, const uint8_t *data, size_t length);

    /** Sends a PDU on a fixed channel, @p length bytes of payload. */
    void l2cap_send_fixed(l2cap_link *link, uint16_t cid, const uint8_t *data, size_t length);

    /** Closes a channel: L2CAP_EVENT_CLOSED tells when it is closed. */
    void l2cap_disconnect(l2cap_link *link, l2cap_channel *channel);

    /** Sends an Echo Request with up to 40 bytes of @p data (BR/EDR). */
    void l2cap_echo(l2cap_link *link, const uint8_t *data, size_t length);

    /** Gives up the requests that waited too long, at link->now. */
    void l2cap_timeouts(l2cap_link *link);

    /** Closes every channel as the connection goes, telling L2CAP_EVENT_CLOSED with L2CAP_CLOSED_LINK. */
    void l2cap_link_down(l2cap_link *link);

    /** The channel whose local CID is @p cid, or NULL. */
    l2cap_channel *l2cap_find(l2cap_link *link, uint16_t cid);

    /**
     * Builds the ACL packet that carries a PDU's bytes from @p offset in @p out: as many as @p mtu, the controller's
     * longest ACL data, allows, its first packet flagged @p le ? HCI_ACL_START_NO_FLUSH : HCI_ACL_START and the others
     * HCI_ACL_CONTINUATION. Returns the PDU's bytes it took.
     */
    size_t l2cap_fragment(uint8_t *out, uint16_t handle, bool le, const uint8_t *pdu, size_t length, size_t offset,
                          size_t mtu);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_L2CAP_H
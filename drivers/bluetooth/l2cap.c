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
 * @file l2cap.c
 * @brief L2CAP on one connection, what touches no controller (D370): PDUs put together, signalling, channels and
 * their configuration, LE's credits.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part A. The channels' state machine follows the
 * specification's, as FreeBSD's ng_l2cap keeps it, without its modes past the basic one: a channel DOS64 opens sends
 * its Connection Request once the peer's extended features and fixed channels are known (or their request timed
 * out), then its Configuration Request, and is open when both ways are configured; LE's credit-based channels open
 * with their response.
 */

#include "l2cap.h"

#define CONFIG_IN    0x01  ///< DOS64 took the peer's configuration.
#define CONFIG_OUT   0x02  ///< The peer took DOS64's.
#define CONFIG_TRIES 3

#define SIGNAL_HEADER 4   ///< A command's code, identifier and length.
#define SIGNAL_MAX    64  ///< The longest command DOS64 sends.
#define ECHO_MAX      40

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

static void event(l2cap_link *link, l2cap_channel *channel, uint16_t cid, int what, int value, const uint8_t *data,
                  size_t length)
{
    if(link->ops->event) link->ops->event(link->context, link, channel, cid, what, value, data, length);
}

/** Sends a PDU on @p cid with @p length bytes of @p payload. */
static void send_pdu(l2cap_link *link, uint16_t cid, const uint8_t *payload, size_t length)
{
    uint8_t pdu[L2CAP_PDU_MAX];

    if(length > L2CAP_MTU) return;

    put16(pdu, (uint16_t)length);
    put16(pdu + 2, cid);
    copy(pdu + L2CAP_HEADER, payload, length);
    link->ops->send(link->context, link, pdu, L2CAP_HEADER + length);
}

static uint8_t next_ident(l2cap_link *link)
{
    if(++link->next_ident == 0) link->next_ident = 1;

    return link->next_ident;
}

/** Sends a signalling command, on BR/EDR's channel or LE's. */
static void signal(l2cap_link *link, uint8_t code, uint8_t ident, const uint8_t *data, size_t length)
{
    uint8_t command[SIGNAL_HEADER + SIGNAL_MAX];

    if(length > SIGNAL_MAX) return;

    command[0] = code;
    command[1] = ident;
    put16(command + 2, (uint16_t)length);
    copy(command + SIGNAL_HEADER, data, length);
    send_pdu(link, link->le ? L2CAP_CID_LE_SIGNALLING : L2CAP_CID_SIGNALLING, command, SIGNAL_HEADER + length);
}

static void reject(l2cap_link *link, uint8_t ident, uint16_t reason, uint16_t local_cid, uint16_t remote_cid)
{
    uint8_t data[6];

    put16(data, reason);

    if(reason == L2CAP_REJECT_INVALID_CID)
    {
        put16(data + 2, local_cid);
        put16(data + 4, remote_cid);
        signal(link, L2CAP_COMMAND_REJECT, ident, data, 6);
    }
    else if(reason == L2CAP_REJECT_MTU_EXCEEDED)
    {
        put16(data + 2, L2CAP_MTU);
        signal(link, L2CAP_COMMAND_REJECT, ident, data, 4);
    }
    else
        signal(link, L2CAP_COMMAND_REJECT, ident, data, 2);
}

// ----- Channels

l2cap_channel *l2cap_find(l2cap_link *link, uint16_t cid)
{
    for(int i = 0; i < L2CAP_CHANNELS; i++)
        if(link->channels[i].state != L2CAP_CLOSED && link->channels[i].local_cid == cid) return &link->channels[i];

    return NULL;
}

static l2cap_channel *find_remote(l2cap_link *link, uint16_t cid)
{
    for(int i = 0; i < L2CAP_CHANNELS; i++)
        if(link->channels[i].state != L2CAP_CLOSED && link->channels[i].remote_cid == cid) return &link->channels[i];

    return NULL;
}

static l2cap_channel *find_ident(l2cap_link *link, uint8_t ident)
{
    for(int i = 0; i < L2CAP_CHANNELS; i++)
        if(link->channels[i].state != L2CAP_CLOSED && link->channels[i].ident == ident) return &link->channels[i];

    return NULL;
}

/** A free channel with the lowest local CID free, or NULL. */
static l2cap_channel *allocate(l2cap_link *link)
{
    l2cap_channel *free = NULL;

    for(int i = 0; i < L2CAP_CHANNELS && !free; i++)
        if(link->channels[i].state == L2CAP_CLOSED) free = &link->channels[i];

    if(!free) return NULL;

    uint16_t cid = L2CAP_CID_DYNAMIC;

    while(l2cap_find(link, cid)) cid++;

    // Only what holds no data: the buffers are filled as they are used.
    free->config        = 0;
    free->ident         = 0;
    free->tries         = 0;
    free->le            = link->le;
    free->incoming      = false;
    free->tx_busy       = false;
    free->tx_first      = false;
    free->psm           = 0;
    free->local_cid     = cid;
    free->remote_cid    = 0;
    free->local_mtu     = L2CAP_MTU;
    free->remote_mtu    = link->le ? L2CAP_LE_MTU_MIN : L2CAP_MTU_DEFAULT;
    free->local_mps     = L2CAP_LE_MPS;
    free->remote_mps    = L2CAP_LE_MTU_MIN;
    free->tx_credits    = 0;
    free->rx_credits    = 0;
    free->deadline      = 0;
    free->owner         = NULL;
    free->owner_context = NULL;
    free->rx_length     = 0;
    free->rx_have       = 0;
    free->tx_length     = 0;
    free->tx_sent       = 0;
    return free;
}

/** Frees a channel, telling its owner why when @p tell. */
static void close_channel(l2cap_link *link, l2cap_channel *channel, int reason, bool tell)
{
    uint16_t cid = channel->local_cid;

    channel->state = L2CAP_CLOSED;

    // Its owner may open another in its place from the event: the channel is free before it is told.
    if(tell) event(link, channel, cid, L2CAP_EVENT_CLOSED, reason, NULL, 0);
}

static void send_connection_request(l2cap_link *link, l2cap_channel *channel)
{
    uint8_t data[10];

    channel->ident    = next_ident(link);
    channel->state    = L2CAP_WAIT_CONNECT;
    channel->deadline = link->now + L2CAP_TIMEOUT;
    put16(data, channel->psm);
    put16(data + 2, channel->local_cid);

    if(!channel->le)
    {
        signal(link, L2CAP_CONNECTION_REQUEST, channel->ident, data, 4);
        return;
    }

    channel->rx_credits = L2CAP_LE_CREDITS;
    put16(data + 4, channel->local_mtu);
    put16(data + 6, channel->local_mps);
    put16(data + 8, channel->rx_credits);
    signal(link, L2CAP_LE_CONNECTION_REQUEST, channel->ident, data, 10);
}

static void send_configuration_request(l2cap_link *link, l2cap_channel *channel)
{
    uint8_t data[8];

    channel->ident    = next_ident(link);
    channel->deadline = link->now + L2CAP_TIMEOUT;
    channel->tries++;
    put16(data, channel->remote_cid);
    put16(data + 2, 0);  // No continuation.
    data[4] = L2CAP_OPTION_MTU;
    data[5] = 2;
    put16(data + 6, channel->local_mtu);
    signal(link, L2CAP_CONFIGURATION_REQUEST, channel->ident, data, 8);
}

static void send_disconnection_request(l2cap_link *link, l2cap_channel *channel)
{
    uint8_t data[4];

    channel->ident    = next_ident(link);
    channel->state    = L2CAP_WAIT_DISCONNECT;
    channel->deadline = link->now + L2CAP_TIMEOUT;
    put16(data, channel->remote_cid);
    put16(data + 2, channel->local_cid);
    signal(link, L2CAP_DISCONNECTION_REQUEST, channel->ident, data, 4);
}

/** The channel's configuration is done both ways: it opens. */
static void configured(l2cap_link *link, l2cap_channel *channel)
{
    if(channel->state != L2CAP_CONFIG || (channel->config & (CONFIG_IN | CONFIG_OUT)) != (CONFIG_IN | CONFIG_OUT))
        return;

    channel->state    = L2CAP_OPEN;
    channel->deadline = 0;
    event(link, channel, channel->local_cid, L2CAP_EVENT_OPENED, 0, NULL, 0);
}

/** The information requests are answered or given up: the channels waiting for them are asked for. */
static void info_done(l2cap_link *link)
{
    link->info          = 3;
    link->info_deadline = 0;

    for(int i = 0; i < L2CAP_CHANNELS; i++)
        if(link->channels[i].state == L2CAP_WAIT_INFO) send_connection_request(link, &link->channels[i]);

    event(link, NULL, L2CAP_CID_SIGNALLING, L2CAP_EVENT_INFO, 0, NULL, 0);
}

static void ask_info(l2cap_link *link, uint16_t type)
{
    uint8_t data[2];

    link->info          = type == L2CAP_INFO_FEATURES ? 1 : 2;
    link->info_ident    = next_ident(link);
    link->info_deadline = link->now + L2CAP_INFO_TIMEOUT;
    put16(data, type);
    signal(link, L2CAP_INFORMATION_REQUEST, link->info_ident, data, 2);
}

void l2cap_link_init(l2cap_link *link, uint16_t handle, bool le, bool central, const l2cap_ops *ops, void *context)
{
    link->le             = le;
    link->central        = central;
    link->handle         = handle;
    link->ops            = ops;
    link->context        = context;
    link->next_ident     = 0;
    link->info           = 0;
    link->info_ident     = 0;
    link->echo_ident     = 0;
    link->info_deadline  = 0;
    link->features       = 0;
    link->fixed_channels = 0;
    link->rx_have        = 0;
    link->rx_need        = 0;
    link->rx_dropping    = false;
    link->rx_dropped     = 0;

    for(int i = 0; i < L2CAP_CHANNELS; i++) link->channels[i].state = L2CAP_CLOSED;
}

void l2cap_start(l2cap_link *link)
{
    if(link->le)
        link->info = 3;
    else if(!link->info)
        ask_info(link, L2CAP_INFO_FEATURES);
}

l2cap_channel *l2cap_connect(l2cap_link *link, uint16_t psm, const void *owner, void *owner_context)
{
    l2cap_channel *channel = allocate(link);

    if(!channel) return NULL;

    channel->psm           = psm;
    channel->owner         = owner;
    channel->owner_context = owner_context;

    if(link->le && channel->local_cid > L2CAP_CID_LE_DYNAMIC_MAX) return NULL;

    if(!link->le && link->info != 3)
    {
        channel->state = L2CAP_WAIT_INFO;

        if(!link->info) ask_info(link, L2CAP_INFO_FEATURES);

        return channel;
    }

    send_connection_request(link, channel);
    return channel;
}

void l2cap_disconnect(l2cap_link *link, l2cap_channel *channel)
{
    switch(channel->state)
    {
        case L2CAP_WAIT_INFO:
        case L2CAP_WAIT_CONNECT:
            // A success that comes later is answered with a Disconnection Request (connection_response()).
            close_channel(link, channel, L2CAP_CLOSED_NORMAL, true);
            break;
        case L2CAP_CONFIG:
        case L2CAP_OPEN:
            send_disconnection_request(link, channel);
            break;
        default:
            break;
    }
}

void l2cap_link_down(l2cap_link *link)
{
    for(int i = 0; i < L2CAP_CHANNELS; i++)
        if(link->channels[i].state != L2CAP_CLOSED) close_channel(link, &link->channels[i], L2CAP_CLOSED_LINK, true);
}

void l2cap_timeouts(l2cap_link *link)
{
    if(link->info && link->info < 3 && link->info_deadline && link->now >= link->info_deadline) info_done(link);

    for(int i = 0; i < L2CAP_CHANNELS; i++)
    {
        l2cap_channel *channel = &link->channels[i];

        if(channel->state == L2CAP_CLOSED || !channel->deadline || link->now < channel->deadline) continue;

        channel->deadline = 0;

        switch(channel->state)
        {
            case L2CAP_CONFIG:
                send_disconnection_request(link, channel);
                break;
            case L2CAP_WAIT_DISCONNECT:
                close_channel(link, channel, L2CAP_CLOSED_NORMAL, true);
                break;
            default:
                close_channel(link, channel, L2CAP_CLOSED_TIMEOUT, true);
                break;
        }
    }
}

// ----- Sending

/** Sends what K-frames the credits allow of the SDU going: true when it has gone whole. */
static bool le_pump(l2cap_link *link, l2cap_channel *channel)
{
    uint8_t frame[L2CAP_PDU_MAX];

    while(channel->tx_busy && channel->tx_credits)
    {
        size_t at   = 0;
        size_t room = channel->remote_mps;

        if(room > L2CAP_LE_MPS) room = L2CAP_LE_MPS;

        // The first K-frame starts with the SDU's length, which its payload counts.
        if(channel->tx_first)
        {
            put16(frame, channel->tx_length);
            at = 2;
            room -= 2;
            channel->tx_first = false;
        }

        size_t take = (size_t)(channel->tx_length - channel->tx_sent);

        if(take > room) take = room;

        copy(frame + at, channel->tx + channel->tx_sent, take);
        channel->tx_sent += (uint16_t)take;
        channel->tx_credits--;
        send_pdu(link, channel->remote_cid, frame, at + take);

        if(channel->tx_sent == channel->tx_length) channel->tx_busy = false;
    }

    return !channel->tx_busy;
}

int l2cap_send(l2cap_link *link, l2cap_channel *channel, const uint8_t *data, size_t length)
{
    if(channel->state != L2CAP_OPEN) return L2CAP_E_STATE;
    if(length > channel->remote_mtu || length > L2CAP_MTU) return L2CAP_E_SIZE;

    if(!channel->le)
    {
        send_pdu(link, channel->remote_cid, data, length);
        return 0;
    }

    if(channel->tx_busy) return L2CAP_E_BUSY;

    copy(channel->tx, data, length);
    channel->tx_length = (uint16_t)length;
    channel->tx_sent   = 0;
    channel->tx_busy   = true;
    channel->tx_first  = true;
    le_pump(link, channel);
    return 0;
}

void l2cap_send_fixed(l2cap_link *link, uint16_t cid, const uint8_t *data, size_t length)
{ send_pdu(link, cid, data, length); }

void l2cap_echo(l2cap_link *link, const uint8_t *data, size_t length)
{
    link->echo_ident = next_ident(link);
    signal(link, L2CAP_ECHO_REQUEST, link->echo_ident, data, length < ECHO_MAX ? length : ECHO_MAX);
}

size_t l2cap_fragment(uint8_t *out, uint16_t handle, bool le, const uint8_t *pdu, size_t length, size_t offset,
                      size_t mtu)
{
    size_t  take     = length - offset < mtu ? length - offset : mtu;
    uint8_t boundary = offset ? HCI_ACL_CONTINUATION : le ? HCI_ACL_START_NO_FLUSH : HCI_ACL_START;

    hci_acl(out, handle, boundary, pdu + offset, take);
    return take;
}

// ----- Signalling, BR/EDR's

static void connection_request(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 4) return;

    uint16_t       psm     = le16(data);
    uint16_t       source  = le16(data + 2);
    uint16_t       result  = L2CAP_RESULT_SUCCESS;
    l2cap_channel *channel = NULL;
    uint8_t        response[8];

    if(source < L2CAP_CID_DYNAMIC)
        result = L2CAP_RESULT_INVALID_SOURCE;
    else if(find_remote(link, source))
        result = L2CAP_RESULT_SOURCE_TAKEN;
    else if(!(channel = allocate(link)))
        result = L2CAP_RESULT_NO_RESOURCES;
    else
    {
        channel->psm        = psm;
        channel->remote_cid = source;
        channel->incoming   = true;
        channel->state      = L2CAP_CONFIG;

        if(!link->ops->accept || !link->ops->accept(link->context, link, channel))
        {
            channel->state = L2CAP_CLOSED;
            channel        = NULL;
            result         = L2CAP_RESULT_PSM_NOT_SUPPORTED;
        }
    }

    put16(response, channel ? channel->local_cid : 0);
    put16(response + 2, source);
    put16(response + 4, result);
    put16(response + 6, 0);
    signal(link, L2CAP_CONNECTION_RESPONSE, ident, response, 8);

    if(channel) send_configuration_request(link, channel);
}

static void connection_response(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 8) return;

    uint16_t       destination = le16(data);
    uint16_t       source      = le16(data + 2);
    uint16_t       result      = le16(data + 4);
    l2cap_channel *channel     = source ? l2cap_find(link, source) : find_ident(link, ident);

    if(!channel || channel->state != L2CAP_WAIT_CONNECT || channel->ident != ident)
    {
        // A channel given up while it was asked for: the peer opened it, so it is closed again.
        if(result == L2CAP_RESULT_SUCCESS && destination >= L2CAP_CID_DYNAMIC && !l2cap_find(link, source))
        {
            uint8_t request[4];

            put16(request, destination);
            put16(request + 2, source);
            signal(link, L2CAP_DISCONNECTION_REQUEST, next_ident(link), request, 4);
        }

        return;
    }

    if(result == L2CAP_RESULT_PENDING)
    {
        channel->deadline = link->now + L2CAP_PENDING_TIMEOUT;
        return;
    }

    if(result != L2CAP_RESULT_SUCCESS || destination < L2CAP_CID_DYNAMIC)
    {
        close_channel(link, channel, result != L2CAP_RESULT_SUCCESS ? result : L2CAP_CLOSED_PROTOCOL, true);
        return;
    }

    channel->remote_cid = destination;
    channel->state      = L2CAP_CONFIG;
    send_configuration_request(link, channel);
}

static void configuration_request(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 4) return;

    uint16_t       destination = le16(data);
    uint16_t       flags       = le16(data + 2);
    l2cap_channel *channel     = l2cap_find(link, destination);

    if(!channel || (channel->state != L2CAP_CONFIG && channel->state != L2CAP_OPEN))
    {
        reject(link, ident, L2CAP_REJECT_INVALID_CID, destination, 0);
        return;
    }

    uint8_t  response[SIGNAL_MAX];
    size_t   size   = 6;
    uint16_t result = L2CAP_CONFIG_SUCCESS;
    uint8_t  unknown[SIGNAL_MAX];
    size_t   unknowns = 0;

    for(size_t i = 4; i + 2 <= length;)
    {
        uint8_t        type  = data[i];
        uint8_t        n     = data[i + 1];
        const uint8_t *value = data + i + 2;

        if(i + 2 + n > length)
        {
            result = L2CAP_CONFIG_REJECTED;
            break;
        }

        switch(type & ~L2CAP_OPTION_HINT)
        {
            case L2CAP_OPTION_MTU:
                if(n < 2) break;

                if(le16(value) < L2CAP_MTU_MIN)
                {
                    if(result == L2CAP_CONFIG_SUCCESS) result = L2CAP_CONFIG_UNACCEPTABLE;

                    if(result == L2CAP_CONFIG_UNACCEPTABLE && size + 4 <= sizeof(response))
                    {
                        response[size]     = L2CAP_OPTION_MTU;
                        response[size + 1] = 2;
                        put16(response + size + 2, L2CAP_MTU_MIN);
                        size += 4;
                    }
                }
                else
                    channel->remote_mtu = le16(value);

                break;
            case L2CAP_OPTION_RFC:
                // Only the basic mode: another is answered with the basic mode's option.
                if(n < 1 || value[0] == 0) break;

                if(result == L2CAP_CONFIG_SUCCESS) result = L2CAP_CONFIG_UNACCEPTABLE;

                if(result == L2CAP_CONFIG_UNACCEPTABLE && size + 11 <= sizeof(response))
                {
                    response[size]     = L2CAP_OPTION_RFC;
                    response[size + 1] = 9;

                    for(int k = 0; k < 9; k++) response[size + 2 + k] = 0;

                    size += 11;
                }

                break;
            case L2CAP_OPTION_FLUSH:
            case L2CAP_OPTION_QOS:
            case L2CAP_OPTION_FCS:
                // Whatever the peer flushes, the service it asks and its checksum, which the basic mode has not.
                break;
            default:
                if(!(type & L2CAP_OPTION_HINT) && unknowns < sizeof(unknown)) unknown[unknowns++] = type;

                break;
        }

        i += 2 + (size_t)n;
    }

    if(unknowns)
    {
        // The options not understood, in place of any other.
        result = L2CAP_CONFIG_UNKNOWN;
        size   = 6;

        for(size_t k = 0; k < unknowns && size < sizeof(response); k++) response[size++] = unknown[k];
    }
    else if(result == L2CAP_CONFIG_REJECTED)
        size = 6;

    bool more = (flags & 1) != 0;

    put16(response, channel->remote_cid);
    put16(response + 2, more ? 1 : 0);
    put16(response + 4, result);
    signal(link, L2CAP_CONFIGURATION_RESPONSE, ident, response, size);

    if(more || result != L2CAP_CONFIG_SUCCESS) return;

    // Taken again on an open channel: it stays open.
    channel->config |= CONFIG_IN;
    configured(link, channel);
}

static void configuration_response(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 6) return;

    l2cap_channel *channel = l2cap_find(link, le16(data));
    uint16_t       flags   = le16(data + 2);
    uint16_t       result  = le16(data + 4);

    if(!channel || channel->state != L2CAP_CONFIG || channel->ident != ident) return;

    switch(result)
    {
        case L2CAP_CONFIG_SUCCESS:
            if(flags & 1) return;

            channel->config |= CONFIG_OUT;
            channel->deadline = 0;
            configured(link, channel);
            return;
        case L2CAP_CONFIG_PENDING:
            channel->deadline = link->now + L2CAP_PENDING_TIMEOUT;
            return;
        case L2CAP_CONFIG_UNACCEPTABLE:
            // The MTU the peer would take instead, when it tells one DOS64 can.
            for(size_t i = 6; i + 2 <= length && i + 2 + data[i + 1] <= length; i += 2 + (size_t)data[i + 1])
                if((data[i] & ~L2CAP_OPTION_HINT) == L2CAP_OPTION_MTU && data[i + 1] >= 2)
                {
                    uint16_t mtu = le16(data + i + 2);

                    if(mtu >= L2CAP_MTU_MIN && mtu <= L2CAP_MTU) channel->local_mtu = mtu;
                }

            if(channel->tries < CONFIG_TRIES)
            {
                send_configuration_request(link, channel);
                return;
            }

            break;
        default:
            break;
    }

    send_disconnection_request(link, channel);
}

static void disconnection_request(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 4) return;

    uint16_t       destination = le16(data);
    uint16_t       source      = le16(data + 2);
    l2cap_channel *channel     = l2cap_find(link, destination);

    if(!channel || channel->remote_cid != source)
    {
        reject(link, ident, L2CAP_REJECT_INVALID_CID, destination, source);
        return;
    }

    signal(link, L2CAP_DISCONNECTION_RESPONSE, ident, data, 4);
    close_channel(link, channel, L2CAP_CLOSED_NORMAL, true);
}

static void disconnection_response(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 4) return;

    l2cap_channel *channel = l2cap_find(link, le16(data + 2));

    if(channel && channel->state == L2CAP_WAIT_DISCONNECT && channel->ident == ident)
        close_channel(link, channel, L2CAP_CLOSED_NORMAL, true);
}

static void information_request(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 2) return;

    uint16_t type = le16(data);
    uint8_t  response[12];

    put16(response, type);
    put16(response + 2, 0);

    if(type == L2CAP_INFO_FEATURES)
    {
        response[4] = (uint8_t)L2CAP_FEATURE_FIXED_CHANNELS;
        response[5] = response[6] = response[7] = 0;
        signal(link, L2CAP_INFORMATION_RESPONSE, ident, response, 8);
    }
    else if(type == L2CAP_INFO_FIXED_CHANNELS)
    {
        // The signalling channel only.
        for(int i = 4; i < 12; i++) response[i] = 0;

        response[4] = 1 << L2CAP_CID_SIGNALLING;
        signal(link, L2CAP_INFORMATION_RESPONSE, ident, response, 12);
    }
    else
    {
        put16(response + 2, 1);  // Not supported.
        signal(link, L2CAP_INFORMATION_RESPONSE, ident, response, 4);
    }
}

static void information_response(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 4 || ident != link->info_ident || link->info == 0 || link->info == 3) return;

    uint16_t type   = le16(data);
    uint16_t result = le16(data + 2);

    if(type == L2CAP_INFO_FEATURES && link->info == 1 && result == 0 && length >= 8)
    {
        link->features = (uint32_t)(data[4] | data[5] << 8 | data[6] << 16 | (uint32_t)data[7] << 24);

        if(link->features & L2CAP_FEATURE_FIXED_CHANNELS)
        {
            ask_info(link, L2CAP_INFO_FIXED_CHANNELS);
            return;
        }
    }
    else if(type == L2CAP_INFO_FIXED_CHANNELS && link->info == 2 && result == 0 && length >= 12)
    {
        link->fixed_channels = 0;

        for(int i = 7; i >= 0; i--) link->fixed_channels = link->fixed_channels << 8 | data[4 + i];
    }

    info_done(link);
}

static void command_reject(l2cap_link *link, uint8_t ident)
{
    if(link->info && link->info < 3 && ident == link->info_ident)
    {
        info_done(link);
        return;
    }

    if(ident == link->echo_ident)
    {
        link->echo_ident = 0;
        event(link, NULL, L2CAP_CID_SIGNALLING, L2CAP_EVENT_ECHO, -1, NULL, 0);
        return;
    }

    l2cap_channel *channel = find_ident(link, ident);

    if(!channel) return;

    switch(channel->state)
    {
        case L2CAP_WAIT_CONNECT:
        case L2CAP_WAIT_DISCONNECT:
            close_channel(link, channel,
                          channel->state == L2CAP_WAIT_CONNECT ? L2CAP_CLOSED_REJECTED : L2CAP_CLOSED_NORMAL, true);
            break;
        case L2CAP_CONFIG:
            send_disconnection_request(link, channel);
            break;
        default:
            break;
    }
}

// ----- Signalling, LE's

static void parameter_update_request(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    // Only a peripheral asks it, of the central.
    if(!link->central)
    {
        reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
        return;
    }

    if(length < 8) return;

    hci_le_parameters p = {le16(data), le16(data + 2), le16(data + 4), le16(data + 6)};
    bool              accept =
        hci_le_parameters_valid(&p) && (!link->ops->parameters || link->ops->parameters(link->context, link, &p));
    uint8_t response[2];

    put16(response, accept ? 0 : 1);
    signal(link, L2CAP_PARAMETER_UPDATE_RESPONSE, ident, response, 2);
}

static void le_connection_request(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 10) return;

    uint16_t       psm     = le16(data);
    uint16_t       source  = le16(data + 2);
    uint16_t       mtu     = le16(data + 4);
    uint16_t       mps     = le16(data + 6);
    uint16_t       credits = le16(data + 8);
    uint16_t       result  = L2CAP_RESULT_SUCCESS;
    l2cap_channel *channel = NULL;
    uint8_t        response[10];

    if(mtu < L2CAP_LE_MTU_MIN || mps < L2CAP_LE_MTU_MIN || mps > 65533)
        result = L2CAP_LE_RESULT_UNACCEPTABLE;
    else if(source < L2CAP_CID_DYNAMIC || source > L2CAP_CID_LE_DYNAMIC_MAX)
        result = L2CAP_LE_RESULT_INVALID_SOURCE;
    else if(find_remote(link, source))
        result = L2CAP_LE_RESULT_SOURCE_TAKEN;
    else if(!(channel = allocate(link)) || channel->local_cid > L2CAP_CID_LE_DYNAMIC_MAX)
    {
        channel = NULL;
        result  = L2CAP_RESULT_NO_RESOURCES;
    }
    else
    {
        channel->psm        = psm;
        channel->remote_cid = source;
        channel->remote_mtu = mtu;
        channel->remote_mps = mps;
        channel->tx_credits = credits;
        channel->rx_credits = L2CAP_LE_CREDITS;
        channel->incoming   = true;
        channel->state      = L2CAP_OPEN;

        if(!link->ops->accept || !link->ops->accept(link->context, link, channel))
        {
            channel->state = L2CAP_CLOSED;
            channel        = NULL;
            result         = L2CAP_RESULT_PSM_NOT_SUPPORTED;
        }
    }

    put16(response, channel ? channel->local_cid : 0);
    put16(response + 2, channel ? channel->local_mtu : 0);
    put16(response + 4, channel ? channel->local_mps : 0);
    put16(response + 6, channel ? channel->rx_credits : 0);
    put16(response + 8, result);
    signal(link, L2CAP_LE_CONNECTION_RESPONSE, ident, response, 10);

    if(channel) event(link, channel, channel->local_cid, L2CAP_EVENT_OPENED, 0, NULL, 0);
}

static void le_connection_response(l2cap_link *link, uint8_t ident, const uint8_t *data, size_t length)
{
    if(length < 10) return;

    l2cap_channel *channel = find_ident(link, ident);

    if(!channel || channel->state != L2CAP_WAIT_CONNECT || !channel->le) return;

    uint16_t destination = le16(data);
    uint16_t mtu         = le16(data + 2);
    uint16_t mps         = le16(data + 4);
    uint16_t result      = le16(data + 8);

    if(result != L2CAP_RESULT_SUCCESS)
    {
        close_channel(link, channel, result, true);
        return;
    }

    if(destination < L2CAP_CID_DYNAMIC || destination > L2CAP_CID_LE_DYNAMIC_MAX || mtu < L2CAP_LE_MTU_MIN ||
       mps < L2CAP_LE_MTU_MIN)
    {
        // A success DOS64 cannot use: the channel is closed again.
        channel->remote_cid = destination;
        send_disconnection_request(link, channel);
        return;
    }

    channel->remote_cid = destination;
    channel->remote_mtu = mtu;
    channel->remote_mps = mps;
    channel->tx_credits = le16(data + 6);
    channel->state      = L2CAP_OPEN;
    channel->deadline   = 0;
    event(link, channel, channel->local_cid, L2CAP_EVENT_OPENED, 0, NULL, 0);
}

static void flow_control_credit(l2cap_link *link, const uint8_t *data, size_t length)
{
    if(length < 4) return;

    // The CID is the sender's own, the channel's remote one.
    l2cap_channel *channel = find_remote(link, le16(data));
    uint32_t       credits = le16(data + 2);

    if(!channel || channel->state != L2CAP_OPEN || !channel->le) return;

    if(channel->tx_credits + credits > 65535)
    {
        send_disconnection_request(link, channel);
        return;
    }

    channel->tx_credits = (uint16_t)(channel->tx_credits + credits);

    if(channel->tx_busy && le_pump(link, channel))
        event(link, channel, channel->local_cid, L2CAP_EVENT_SENT, 0, NULL, 0);
}

// ----- Receiving

static void signalling(l2cap_link *link, const uint8_t *payload, size_t length)
{
    // BR/EDR's signalling PDU may hold several commands, LE's one.
    for(size_t at = 0; at + SIGNAL_HEADER <= length;)
    {
        uint8_t        code  = payload[at];
        uint8_t        ident = payload[at + 1];
        size_t         n     = le16(payload + at + 2);
        const uint8_t *data  = payload + at + SIGNAL_HEADER;

        // A command longer than the PDU is dropped, but for an echo's answer, whose data is anything: a DualSense
        // answers 5 bytes with a length of 13, and the bytes there are taken.
        if(at + SIGNAL_HEADER + n > length)
        {
            if(code != L2CAP_ECHO_RESPONSE) break;

            n = length - at - SIGNAL_HEADER;
        }

        at += SIGNAL_HEADER + n;

        // An identifier of 0 is never used.
        if(!ident) continue;

        bool bredr = !link->le;

        switch(code)
        {
            case L2CAP_COMMAND_REJECT:
                command_reject(link, ident);
                break;
            case L2CAP_DISCONNECTION_REQUEST:
                disconnection_request(link, ident, data, n);
                break;
            case L2CAP_DISCONNECTION_RESPONSE:
                disconnection_response(link, ident, data, n);
                break;
            case L2CAP_CONNECTION_REQUEST:
                if(bredr)
                    connection_request(link, ident, data, n);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            case L2CAP_CONNECTION_RESPONSE:
                if(bredr) connection_response(link, ident, data, n);
                break;
            case L2CAP_CONFIGURATION_REQUEST:
                if(bredr)
                    configuration_request(link, ident, data, n);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            case L2CAP_CONFIGURATION_RESPONSE:
                if(bredr) configuration_response(link, ident, data, n);
                break;
            case L2CAP_ECHO_REQUEST:
                if(bredr)
                    signal(link, L2CAP_ECHO_RESPONSE, ident, data, n < ECHO_MAX ? n : ECHO_MAX);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            case L2CAP_ECHO_RESPONSE:
                if(bredr && ident == link->echo_ident)
                {
                    link->echo_ident = 0;
                    event(link, NULL, L2CAP_CID_SIGNALLING, L2CAP_EVENT_ECHO, 0, data, n);
                }
                break;
            case L2CAP_INFORMATION_REQUEST:
                if(bredr)
                    information_request(link, ident, data, n);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            case L2CAP_INFORMATION_RESPONSE:
                if(bredr) information_response(link, ident, data, n);
                break;
            case L2CAP_PARAMETER_UPDATE_REQUEST:
                if(!bredr)
                    parameter_update_request(link, ident, data, n);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            case L2CAP_PARAMETER_UPDATE_RESPONSE:
                break;
            case L2CAP_LE_CONNECTION_REQUEST:
                if(!bredr)
                    le_connection_request(link, ident, data, n);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            case L2CAP_LE_CONNECTION_RESPONSE:
                if(!bredr) le_connection_response(link, ident, data, n);
                break;
            case L2CAP_FLOW_CONTROL_CREDIT:
                if(!bredr)
                    flow_control_credit(link, data, n);
                else
                    reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
            default:
                reject(link, ident, L2CAP_REJECT_NOT_UNDERSTOOD, 0, 0);
                break;
        }

        if(link->le) break;
    }
}

/** A K-frame of an LE channel: its credit taken, its piece of the SDU kept, the SDU handed on when whole. */
static void k_frame(l2cap_link *link, l2cap_channel *channel, const uint8_t *payload, size_t length)
{
    if(!channel->rx_credits || length > channel->local_mps)
    {
        send_disconnection_request(link, channel);
        return;
    }

    channel->rx_credits--;

    if(!channel->rx_length && !channel->rx_have)
    {
        // A new SDU, its length first.
        if(length < 2 || le16(payload) > channel->local_mtu)
        {
            send_disconnection_request(link, channel);
            return;
        }

        channel->rx_length = le16(payload);
        payload += 2;
        length -= 2;
    }

    if(channel->rx_have + length > channel->rx_length)
    {
        send_disconnection_request(link, channel);
        return;
    }

    copy(channel->rx + channel->rx_have, payload, length);
    channel->rx_have += (uint16_t)length;

    // Credits given back by half the initial count at a time.
    if(channel->rx_credits <= L2CAP_LE_CREDITS / 2)
    {
        uint8_t data[4];

        put16(data, channel->local_cid);
        put16(data + 2, (uint16_t)(L2CAP_LE_CREDITS - channel->rx_credits));
        channel->rx_credits = L2CAP_LE_CREDITS;
        signal(link, L2CAP_FLOW_CONTROL_CREDIT, next_ident(link), data, 4);
    }

    if(channel->rx_have == channel->rx_length)
    {
        uint16_t size      = channel->rx_length;
        channel->rx_length = 0;
        channel->rx_have   = 0;
        event(link, channel, channel->local_cid, L2CAP_EVENT_DATA, 0, channel->rx, size);
    }
}

void l2cap_pdu_in(l2cap_link *link, const uint8_t *pdu, size_t length)
{
    if(length < L2CAP_HEADER || length < (size_t)L2CAP_HEADER + le16(pdu)) return;

    size_t         size    = le16(pdu);
    uint16_t       cid     = le16(pdu + 2);
    const uint8_t *payload = pdu + L2CAP_HEADER;

    if((cid == L2CAP_CID_SIGNALLING && !link->le) || (cid == L2CAP_CID_LE_SIGNALLING && link->le))
    {
        signalling(link, payload, size);
        return;
    }

    if(cid < L2CAP_CID_DYNAMIC)
    {
        // LE's ATT and SMP, to whoever takes them; the others DOS64 does not use.
        if(link->le && (cid == L2CAP_CID_ATT || cid == L2CAP_CID_SMP))
            event(link, NULL, cid, L2CAP_EVENT_DATA, 0, payload, size);

        return;
    }

    l2cap_channel *channel = l2cap_find(link, cid);

    if(!channel || channel->state != L2CAP_OPEN) return;

    if(channel->le)
        k_frame(link, channel, payload, size);
    else if(size <= channel->local_mtu)
        event(link, channel, cid, L2CAP_EVENT_DATA, 0, payload, size);
}

void l2cap_acl_in(l2cap_link *link, uint8_t boundary, const uint8_t *data, size_t length)
{
    if(boundary == HCI_ACL_START || boundary == HCI_ACL_START_NO_FLUSH)
    {
        // A PDU cut short by the next one's start is lost.
        if(link->rx_have) link->rx_dropped++;

        link->rx_have     = 0;
        link->rx_need     = 0;
        link->rx_dropping = false;
    }
    else if(boundary != HCI_ACL_CONTINUATION || link->rx_dropping)
        return;
    else if(!link->rx_have)
    {
        link->rx_dropped++;
        return;
    }

    if(link->rx_have + length > sizeof(link->rx) || (link->rx_need && link->rx_have + length > link->rx_need))
    {
        link->rx_dropping = true;
        link->rx_have     = 0;
        link->rx_need     = 0;
        link->rx_dropped++;
        return;
    }

    copy(link->rx + link->rx_have, data, length);
    link->rx_have += (uint16_t)length;

    if(!link->rx_need && link->rx_have >= L2CAP_HEADER)
    {
        size_t need = L2CAP_HEADER + (size_t)le16(link->rx);

        if(need > sizeof(link->rx) || link->rx_have > need)
        {
            link->rx_dropping = true;
            link->rx_have     = 0;
            link->rx_dropped++;
            return;
        }

        link->rx_need = (uint16_t)need;
    }

    if(link->rx_need && link->rx_have == link->rx_need)
    {
        size_t size   = link->rx_need;
        link->rx_have = 0;
        link->rx_need = 0;
        l2cap_pdu_in(link, link->rx, size);
    }
}
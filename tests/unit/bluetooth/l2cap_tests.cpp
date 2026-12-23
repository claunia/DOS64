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
 * @file l2cap_tests.cpp
 * @brief Unit tests for L2CAP (drivers/bluetooth/l2cap.c): PDUs put together from ACL packets and cut into them,
 * BR/EDR's signalling (information, connections, configuration, disconnection, echo), and LE's (credit-based
 * channels and their credits, connection parameter updates), and the fixed channels.
 */

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "l2cap.h"

namespace
{
using Bytes = std::vector<uint8_t>;

struct Event
{
    int      what;
    int      value;
    uint16_t cid;
    Bytes    data;
};

/** A link and what it sent and told. */
struct Peer
{
    l2cap_link         link;
    std::vector<Bytes> sent;
    std::vector<Event> events;
    bool               accept     = true;
    bool               parameters = true;
    hci_le_parameters  asked{};
    l2cap_ops          ops{};

    explicit Peer(bool le, bool central = true)
    {
        ops.send       = send;
        ops.event      = event;
        ops.accept     = accept_channel;
        ops.parameters = update;
        l2cap_link_init(&link, 0x0040, le, central, &ops, this);
        link.now = 1000;
    }

    static void send(void *context, l2cap_link *, const uint8_t *pdu, size_t length)
    { static_cast<Peer *>(context)->sent.emplace_back(pdu, pdu + length); }

    static void event(void *context, l2cap_link *, l2cap_channel *, uint16_t cid, int what, int value,
                      const uint8_t *data, size_t length)
    { static_cast<Peer *>(context)->events.push_back({what, value, cid, Bytes(data, data + length)}); }

    static bool accept_channel(void *context, l2cap_link *, l2cap_channel *)
    { return static_cast<Peer *>(context)->accept; }

    static bool update(void *context, l2cap_link *, const hci_le_parameters *p)
    {
        auto *peer  = static_cast<Peer *>(context);
        peer->asked = *p;
        return peer->parameters;
    }

    /** Hands the link a PDU on @p cid. */
    void pdu(uint16_t cid, const Bytes &payload)
    {
        Bytes p = {(uint8_t)payload.size(), (uint8_t)(payload.size() >> 8), (uint8_t)cid, (uint8_t)(cid >> 8)};

        p.insert(p.end(), payload.begin(), payload.end());
        l2cap_pdu_in(&link, p.data(), p.size());
    }

    /** Hands the link a signalling command. */
    void command(uint8_t code, uint8_t ident, const Bytes &data)
    {
        Bytes c = {code, ident, (uint8_t)data.size(), (uint8_t)(data.size() >> 8)};

        c.insert(c.end(), data.begin(), data.end());
        pdu(link.le ? L2CAP_CID_LE_SIGNALLING : L2CAP_CID_SIGNALLING, c);
    }

    /** The last PDU sent, as a signalling command: its code. */
    uint8_t last_code() const { return sent.back()[4]; }

    uint8_t last_ident() const { return sent.back()[5]; }

    uint16_t last16(size_t at) const { return (uint16_t)(sent.back()[8 + at] | sent.back()[9 + at] << 8); }
};

/** The information requests answered: no extended features. */
void answer_info(Peer &p)
{
    ASSERT_EQ(p.last_code(), L2CAP_INFORMATION_REQUEST);
    p.command(L2CAP_INFORMATION_RESPONSE, p.last_ident(), {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
}

/** Opens a BR/EDR channel to the SDP, the peer giving it CID 0x0071: the channel. */
l2cap_channel *open_bredr(Peer &p)
{
    l2cap_start(&p.link);
    answer_info(p);

    l2cap_channel *c = l2cap_connect(&p.link, L2CAP_PSM_SDP, nullptr, nullptr);

    EXPECT_EQ(p.last_code(), L2CAP_CONNECTION_REQUEST);
    p.command(L2CAP_CONNECTION_RESPONSE, p.last_ident(), {0x71, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00});
    EXPECT_EQ(p.last_code(), L2CAP_CONFIGURATION_REQUEST);
    p.command(L2CAP_CONFIGURATION_RESPONSE, p.last_ident(), {0x40, 0x00, 0x00, 0x00, 0x00, 0x00});
    p.command(L2CAP_CONFIGURATION_REQUEST, 9, {0x40, 0x00, 0x00, 0x00, 0x01, 0x02, 0x00, 0x02});
    return c;
}
}  // namespace

TEST(L2cap, PutsPdusTogether)
{
    Peer p(false);

    // An echo request in three ACL packets: 4 bytes of header, then the command, cut anywhere.
    const Bytes pdu = {0x06, 0x00, 0x01, 0x00, 0x08, 0x07, 0x02, 0x00, 0xAA, 0xBB};

    l2cap_acl_in(&p.link, HCI_ACL_START, pdu.data(), 3);
    l2cap_acl_in(&p.link, HCI_ACL_CONTINUATION, pdu.data() + 3, 5);
    EXPECT_TRUE(p.sent.empty());
    l2cap_acl_in(&p.link, HCI_ACL_CONTINUATION, pdu.data() + 8, 2);
    ASSERT_EQ(p.sent.size(), 1u);
    EXPECT_EQ(p.last_code(), L2CAP_ECHO_RESPONSE);
    EXPECT_EQ(p.last_ident(), 7);
    EXPECT_EQ(p.sent.back()[8], 0xAA);

    // A continuation with no start, and a start cutting a PDU short, are dropped.
    l2cap_acl_in(&p.link, HCI_ACL_CONTINUATION, pdu.data(), 4);
    EXPECT_EQ(p.link.rx_dropped, 1u);
    l2cap_acl_in(&p.link, HCI_ACL_START, pdu.data(), 6);
    l2cap_acl_in(&p.link, HCI_ACL_START_NO_FLUSH, pdu.data(), pdu.size());
    EXPECT_EQ(p.link.rx_dropped, 2u);
    EXPECT_EQ(p.sent.size(), 2u);

    // Longer than a PDU can be: dropped to the next start.
    const Bytes big = {0xFF, 0xFF, 0x40, 0x00};

    l2cap_acl_in(&p.link, HCI_ACL_START, big.data(), big.size());
    l2cap_acl_in(&p.link, HCI_ACL_CONTINUATION, pdu.data(), 4);
    EXPECT_EQ(p.link.rx_dropped, 3u);
    l2cap_acl_in(&p.link, HCI_ACL_START, pdu.data(), pdu.size());
    EXPECT_EQ(p.sent.size(), 3u);
}

TEST(L2cap, CutsPdusIntoAclPackets)
{
    Bytes pdu(100);

    for(size_t i = 0; i < pdu.size(); i++) pdu[i] = (uint8_t)i;

    uint8_t out[64];
    size_t  offset = 0;
    int     n      = 0;

    while(offset < pdu.size())
    {
        size_t         take = l2cap_fragment(out, 0x0041, true, pdu.data(), pdu.size(), offset, 27);
        uint16_t       handle;
        uint8_t        boundary;
        const uint8_t *data;
        size_t         length;

        ASSERT_TRUE(hci_acl_parse(out, HCI_ACL_HEADER + take, &handle, &boundary, &data, &length));
        EXPECT_EQ(handle, 0x0041);
        EXPECT_EQ(boundary, n ? HCI_ACL_CONTINUATION : HCI_ACL_START_NO_FLUSH);
        EXPECT_EQ(length, take);
        EXPECT_EQ(data[0], (uint8_t)offset);
        offset += take;
        n++;
    }

    EXPECT_EQ(n, 4);  // 27, 27, 27 and 19.

    l2cap_fragment(out, 0x0001, false, pdu.data(), pdu.size(), 0, 27);
    EXPECT_EQ(out[1] >> 4, HCI_ACL_START);
}

TEST(L2cap, AsksForInformationFirst)
{
    Peer p(false);

    l2cap_start(&p.link);
    ASSERT_EQ(p.sent.size(), 1u);
    EXPECT_EQ(p.last_code(), L2CAP_INFORMATION_REQUEST);
    EXPECT_EQ(p.last16(0), L2CAP_INFO_FEATURES);

    // A channel asked for meanwhile waits.
    l2cap_channel *c = l2cap_connect(&p.link, L2CAP_PSM_SDP, nullptr, nullptr);

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->state, L2CAP_WAIT_INFO);
    EXPECT_EQ(p.sent.size(), 1u);

    // Fixed channels supported: they are asked for next.
    p.command(L2CAP_INFORMATION_RESPONSE, p.last_ident(), {0x02, 0x00, 0x00, 0x00, 0xB8, 0x02, 0x00, 0x00});
    EXPECT_EQ(p.link.features, 0x2B8u);
    EXPECT_EQ(p.last_code(), L2CAP_INFORMATION_REQUEST);
    EXPECT_EQ(p.last16(0), L2CAP_INFO_FIXED_CHANNELS);
    p.command(L2CAP_INFORMATION_RESPONSE, p.last_ident(), {0x03, 0x00, 0x00, 0x00, 0x86, 0, 0, 0, 0, 0, 0, 0});
    EXPECT_EQ(p.link.fixed_channels, 0x86u);
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_INFO);

    // Then the channel is asked for.
    EXPECT_EQ(c->state, L2CAP_WAIT_CONNECT);
    EXPECT_EQ(p.last_code(), L2CAP_CONNECTION_REQUEST);
    EXPECT_EQ(p.last16(0), L2CAP_PSM_SDP);
    EXPECT_EQ(p.last16(2), c->local_cid);
}

TEST(L2cap, InformationTimesOut)
{
    Peer p(false);

    l2cap_start(&p.link);

    l2cap_channel *c = l2cap_connect(&p.link, L2CAP_PSM_HID_CONTROL, nullptr, nullptr);

    p.link.now += L2CAP_INFO_TIMEOUT - 1;
    l2cap_timeouts(&p.link);
    EXPECT_EQ(c->state, L2CAP_WAIT_INFO);
    p.link.now += 1;
    l2cap_timeouts(&p.link);
    EXPECT_EQ(c->state, L2CAP_WAIT_CONNECT);
}

TEST(L2cap, AnswersInformationRequests)
{
    Peer p(false);

    p.command(L2CAP_INFORMATION_REQUEST, 3, {0x02, 0x00});
    EXPECT_EQ(p.last_code(), L2CAP_INFORMATION_RESPONSE);
    EXPECT_EQ(p.last16(2), 0);
    EXPECT_EQ(p.sent.back()[12], 0x80);

    p.command(L2CAP_INFORMATION_REQUEST, 4, {0x03, 0x00});
    EXPECT_EQ(p.last16(2), 0);
    EXPECT_EQ(p.sent.back()[12], 0x02);

    p.command(L2CAP_INFORMATION_REQUEST, 5, {0x01, 0x00});
    EXPECT_EQ(p.last16(2), 1);
}

TEST(L2cap, OpensAndConfiguresAChannel)
{
    Peer           p(false);
    l2cap_channel *c = open_bredr(p);

    ASSERT_NE(c, nullptr);
    // DOS64's request told its MTU.
    EXPECT_EQ(c->state, L2CAP_OPEN);
    EXPECT_EQ(c->remote_cid, 0x71);
    EXPECT_EQ(c->remote_mtu, 512);
    EXPECT_EQ(p.last_code(), L2CAP_CONFIGURATION_RESPONSE);
    EXPECT_EQ(p.last16(0), 0x71);
    EXPECT_EQ(p.last16(4), L2CAP_CONFIG_SUCCESS);
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_OPENED);

    // Data both ways.
    const uint8_t sdu[] = {1, 2, 3};

    ASSERT_EQ(l2cap_send(&p.link, c, sdu, 3), 0);
    EXPECT_EQ(p.sent.back(), (Bytes{3, 0, 0x71, 0, 1, 2, 3}));
    p.pdu(c->local_cid, {9, 8});
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_DATA);
    EXPECT_EQ(p.events.back().data, (Bytes{9, 8}));

    Bytes big(513);

    EXPECT_EQ(l2cap_send(&p.link, c, big.data(), big.size()), L2CAP_E_SIZE);

    // Closed by DOS64.
    l2cap_disconnect(&p.link, c);
    EXPECT_EQ(p.last_code(), L2CAP_DISCONNECTION_REQUEST);
    EXPECT_EQ(p.last16(0), 0x71);
    EXPECT_EQ(p.last16(2), c->local_cid);
    p.command(L2CAP_DISCONNECTION_RESPONSE, p.last_ident(), {0x71, 0x00, 0x40, 0x00});
    EXPECT_EQ(c->state, L2CAP_CLOSED);
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_CLOSED);
    EXPECT_EQ(p.events.back().value, L2CAP_CLOSED_NORMAL);
}

TEST(L2cap, WaitsForAPendingConnection)
{
    Peer p(false);

    l2cap_start(&p.link);
    answer_info(p);

    l2cap_channel *c     = l2cap_connect(&p.link, L2CAP_PSM_SDP, nullptr, nullptr);
    uint8_t        ident = p.last_ident();

    // Pending, authentication: the timeout grows.
    p.command(L2CAP_CONNECTION_RESPONSE, ident, {0x00, 0x00, 0x40, 0x00, 0x01, 0x00, 0x01, 0x00});
    EXPECT_EQ(c->state, L2CAP_WAIT_CONNECT);
    p.link.now += L2CAP_TIMEOUT;
    l2cap_timeouts(&p.link);
    EXPECT_EQ(c->state, L2CAP_WAIT_CONNECT);

    // Refused at last.
    p.command(L2CAP_CONNECTION_RESPONSE, ident, {0x00, 0x00, 0x40, 0x00, 0x03, 0x00, 0x00, 0x00});
    EXPECT_EQ(c->state, L2CAP_CLOSED);
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_CLOSED);
    EXPECT_EQ(p.events.back().value, L2CAP_RESULT_SECURITY_BLOCK);
}

TEST(L2cap, ConnectionTimesOut)
{
    Peer p(false);

    l2cap_start(&p.link);
    answer_info(p);

    l2cap_channel *c = l2cap_connect(&p.link, L2CAP_PSM_SDP, nullptr, nullptr);

    p.link.now += L2CAP_TIMEOUT;
    l2cap_timeouts(&p.link);
    EXPECT_EQ(c->state, L2CAP_CLOSED);
    EXPECT_EQ(p.events.back().value, L2CAP_CLOSED_TIMEOUT);
}

TEST(L2cap, ClosesALateSuccess)
{
    Peer p(false);

    l2cap_start(&p.link);
    answer_info(p);

    l2cap_channel *c     = l2cap_connect(&p.link, L2CAP_PSM_SDP, nullptr, nullptr);
    uint8_t        ident = p.last_ident();

    l2cap_disconnect(&p.link, c);
    EXPECT_EQ(c->state, L2CAP_CLOSED);
    p.command(L2CAP_CONNECTION_RESPONSE, ident, {0x55, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00});
    EXPECT_EQ(p.last_code(), L2CAP_DISCONNECTION_REQUEST);
    EXPECT_EQ(p.last16(0), 0x55);
    EXPECT_EQ(p.last16(2), 0x40);
}

TEST(L2cap, AcceptsAChannel)
{
    Peer p(false);

    // The peer opens the HID control channel with its CID 0x0050.
    p.command(L2CAP_CONNECTION_REQUEST, 1, {0x11, 0x00, 0x50, 0x00});
    ASSERT_EQ(p.sent.size(), 2u);
    EXPECT_EQ(p.sent[0][4], L2CAP_CONNECTION_RESPONSE);
    EXPECT_EQ(p.sent[0][8], 0x40);
    EXPECT_EQ(p.sent[0][10], 0x50);
    EXPECT_EQ(p.sent[0][12], 0);
    EXPECT_EQ(p.last_code(), L2CAP_CONFIGURATION_REQUEST);
    EXPECT_EQ(p.last16(0), 0x50);

    l2cap_channel *c = l2cap_find(&p.link, 0x40);

    ASSERT_NE(c, nullptr);
    EXPECT_TRUE(c->incoming);
    EXPECT_EQ(c->psm, L2CAP_PSM_HID_CONTROL);

    // The peer's request first, with no MTU: the default.
    p.command(L2CAP_CONFIGURATION_REQUEST, 2, {0x40, 0x00, 0x00, 0x00});
    EXPECT_EQ(c->state, L2CAP_CONFIG);
    EXPECT_EQ(c->remote_mtu, L2CAP_MTU_DEFAULT);
    p.command(L2CAP_CONFIGURATION_RESPONSE, p.sent[1][5], {0x40, 0x00, 0x00, 0x00, 0x00, 0x00});
    EXPECT_EQ(c->state, L2CAP_OPEN);

    // Its own CID again: refused.
    p.command(L2CAP_CONNECTION_REQUEST, 3, {0x13, 0x00, 0x50, 0x00});
    EXPECT_EQ(p.last_code(), L2CAP_CONNECTION_RESPONSE);
    EXPECT_EQ(p.last16(4), L2CAP_RESULT_SOURCE_TAKEN);

    // A PSM nobody takes.
    p.accept = false;
    p.command(L2CAP_CONNECTION_REQUEST, 4, {0x13, 0x00, 0x51, 0x00});
    EXPECT_EQ(p.last16(4), L2CAP_RESULT_PSM_NOT_SUPPORTED);
    EXPECT_EQ(p.last16(0), 0);

    // Closed by the peer.
    p.command(L2CAP_DISCONNECTION_REQUEST, 5, {0x40, 0x00, 0x50, 0x00});
    EXPECT_EQ(p.last_code(), L2CAP_DISCONNECTION_RESPONSE);
    EXPECT_EQ(c->state, L2CAP_CLOSED);

    // Again: no such channel.
    p.command(L2CAP_DISCONNECTION_REQUEST, 6, {0x40, 0x00, 0x50, 0x00});
    EXPECT_EQ(p.last_code(), L2CAP_COMMAND_REJECT);
    EXPECT_EQ(p.last16(0), L2CAP_REJECT_INVALID_CID);
}

TEST(L2cap, NegotiatesTheConfiguration)
{
    Peer p(false);

    p.command(L2CAP_CONNECTION_REQUEST, 1, {0x01, 0x00, 0x50, 0x00});

    l2cap_channel *c     = l2cap_find(&p.link, 0x40);
    uint8_t        ident = p.last_ident();

    // An MTU below 48 is unacceptable, and 48 is offered instead.
    p.command(L2CAP_CONFIGURATION_REQUEST, 2, {0x40, 0x00, 0x00, 0x00, 0x01, 0x02, 0x20, 0x00});
    EXPECT_EQ(p.last16(4), L2CAP_CONFIG_UNACCEPTABLE);
    EXPECT_EQ(p.sent.back(), (Bytes{0x0E, 0x00, 0x01, 0x00, 0x05, 0x02, 0x0A, 0x00, 0x50, 0x00, 0x00, 0x00, 0x01, 0x00,
                                    0x01, 0x02, 0x30, 0x00}));

    // Enhanced retransmission: the basic mode is offered.
    p.command(L2CAP_CONFIGURATION_REQUEST, 3,
              {0x40, 0x00, 0x00, 0x00, 0x04, 0x09, 0x03, 0x0A, 0x03, 0xD0, 0x07, 0xE0, 0x2E, 0xF0, 0x03});
    EXPECT_EQ(p.last16(4), L2CAP_CONFIG_UNACCEPTABLE);
    EXPECT_EQ(p.sent.back()[14], L2CAP_OPTION_RFC);
    EXPECT_EQ(p.sent.back()[16], 0);

    // An option not understood, not a hint: named; a hint not understood is left out.
    p.command(L2CAP_CONFIGURATION_REQUEST, 4, {0x40, 0x00, 0x00, 0x00, 0x09, 0x01, 0x00, 0x8A, 0x01, 0x00});
    EXPECT_EQ(p.last16(4), L2CAP_CONFIG_UNKNOWN);
    EXPECT_EQ(p.sent.back().size(), 15u);
    EXPECT_EQ(p.sent.back()[14], 0x09);

    // Continued: answered, and taken once whole.
    p.command(L2CAP_CONFIGURATION_REQUEST, 5, {0x40, 0x00, 0x01, 0x00, 0x01, 0x02, 0x00, 0x01});
    EXPECT_EQ(p.last16(2), 1);
    EXPECT_EQ(p.last16(4), L2CAP_CONFIG_SUCCESS);
    p.command(L2CAP_CONFIGURATION_REQUEST, 6, {0x40, 0x00, 0x00, 0x00, 0x02, 0x02, 0xFF, 0xFF});
    EXPECT_EQ(p.last16(4), L2CAP_CONFIG_SUCCESS);
    EXPECT_EQ(c->remote_mtu, 256);
    EXPECT_EQ(c->state, L2CAP_CONFIG);

    // DOS64's MTU unacceptable, 672 suggested: asked again with it.
    p.command(L2CAP_CONFIGURATION_RESPONSE, ident, {0x40, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x02, 0xA0, 0x02});
    EXPECT_EQ(p.last_code(), L2CAP_CONFIGURATION_REQUEST);
    EXPECT_EQ(c->local_mtu, 672);
    EXPECT_EQ(p.last16(6), 672);
    ident = p.last_ident();
    p.command(L2CAP_CONFIGURATION_RESPONSE, ident, {0x40, 0x00, 0x00, 0x00, 0x00, 0x00});
    EXPECT_EQ(c->state, L2CAP_OPEN);
}

TEST(L2cap, GivesUpAConfiguration)
{
    Peer p(false);

    p.command(L2CAP_CONNECTION_REQUEST, 1, {0x01, 0x00, 0x50, 0x00});

    l2cap_channel *c = l2cap_find(&p.link, 0x40);

    for(int i = 0; i < 3; i++)
    {
        ASSERT_EQ(p.last_code(), L2CAP_CONFIGURATION_REQUEST);
        p.command(L2CAP_CONFIGURATION_RESPONSE, p.last_ident(), {0x40, 0x00, 0x00, 0x00, 0x01, 0x00});
    }

    EXPECT_EQ(p.last_code(), L2CAP_DISCONNECTION_REQUEST);
    EXPECT_EQ(c->state, L2CAP_WAIT_DISCONNECT);
    p.link.now += L2CAP_TIMEOUT;
    l2cap_timeouts(&p.link);
    EXPECT_EQ(c->state, L2CAP_CLOSED);
}

TEST(L2cap, Echoes)
{
    Peer          p(false);
    const uint8_t data[] = {'D', 'O', 'S'};

    l2cap_echo(&p.link, data, 3);
    EXPECT_EQ(p.last_code(), L2CAP_ECHO_REQUEST);
    EXPECT_EQ(p.sent.back().size(), 11u);
    p.command(L2CAP_ECHO_RESPONSE, p.last_ident(), {'D', 'O', 'S'});
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_ECHO);
    EXPECT_EQ(p.events.back().value, 0);
    EXPECT_EQ(p.events.back().data, (Bytes{'D', 'O', 'S'}));

    // A DualSense's answer: its 5 bytes, with a length of 13 in the command's header.
    const uint8_t five[] = {'D', 'O', 'S', '6', '4'};

    l2cap_echo(&p.link, five, 5);
    p.pdu(L2CAP_CID_SIGNALLING, {L2CAP_ECHO_RESPONSE, p.last_ident(), 13, 0, 'D', 'O', 'S', '6', '4'});
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_ECHO);
    EXPECT_EQ(p.events.back().data, (Bytes{'D', 'O', 'S', '6', '4'}));

    // Any other command longer than its PDU is still dropped.
    p.sent.clear();
    p.pdu(L2CAP_CID_SIGNALLING, {L2CAP_ECHO_REQUEST, 3, 13, 0, 'D', 'O', 'S'});
    EXPECT_TRUE(p.sent.empty());
}

TEST(L2cap, RejectsWhatItDoesNotKnow)
{
    Peer p(false);

    p.command(0x7F, 9, {});
    EXPECT_EQ(p.last_code(), L2CAP_COMMAND_REJECT);
    EXPECT_EQ(p.last_ident(), 9);
    EXPECT_EQ(p.last16(0), L2CAP_REJECT_NOT_UNDERSTOOD);

    // LE's commands on BR/EDR.
    p.command(L2CAP_PARAMETER_UPDATE_REQUEST, 10, {6, 0, 6, 0, 0, 0, 100, 0});
    EXPECT_EQ(p.last_code(), L2CAP_COMMAND_REJECT);

    // Two commands in one PDU, both answered.
    p.sent.clear();
    p.pdu(L2CAP_CID_SIGNALLING, {L2CAP_ECHO_REQUEST, 1, 0, 0, L2CAP_ECHO_REQUEST, 2, 0, 0});
    EXPECT_EQ(p.sent.size(), 2u);

    // Identifier 0 is never used.
    p.command(L2CAP_ECHO_REQUEST, 0, {});
    EXPECT_EQ(p.sent.size(), 2u);
}

TEST(L2cap, ClosesEverythingWhenTheLinkGoes)
{
    Peer p(false);

    open_bredr(p);
    l2cap_connect(&p.link, L2CAP_PSM_AVDTP, nullptr, nullptr);
    p.events.clear();
    l2cap_link_down(&p.link);
    ASSERT_EQ(p.events.size(), 2u);
    EXPECT_EQ(p.events[0].value, L2CAP_CLOSED_LINK);
    EXPECT_EQ(p.events[1].value, L2CAP_CLOSED_LINK);
}

TEST(L2cap, FixedChannels)
{
    Peer p(true);

    l2cap_start(&p.link);
    EXPECT_TRUE(p.sent.empty());

    // ATT and SMP go to their handlers; BR/EDR's signalling channel is nothing on LE.
    p.pdu(L2CAP_CID_ATT, {0x02, 0x17, 0x00});
    ASSERT_EQ(p.events.size(), 1u);
    EXPECT_EQ(p.events[0].cid, L2CAP_CID_ATT);
    EXPECT_EQ(p.events[0].data, (Bytes{0x02, 0x17, 0x00}));
    p.pdu(L2CAP_CID_SMP, {0x01});
    EXPECT_EQ(p.events.back().cid, L2CAP_CID_SMP);
    p.pdu(L2CAP_CID_SIGNALLING, {L2CAP_ECHO_REQUEST, 1, 0, 0});
    EXPECT_TRUE(p.sent.empty());

    const uint8_t mtu[] = {0x03, 0xF7, 0x00};

    l2cap_send_fixed(&p.link, L2CAP_CID_ATT, mtu, 3);
    EXPECT_EQ(p.sent.back(), (Bytes{3, 0, 4, 0, 0x03, 0xF7, 0x00}));
}

TEST(L2cap, UpdatesLeParameters)
{
    Peer p(true);

    // 20 to 40 ms, latency 4, 6 s.
    p.command(L2CAP_PARAMETER_UPDATE_REQUEST, 1, {16, 0, 32, 0, 4, 0, 0x58, 0x02});
    EXPECT_EQ(p.last_code(), L2CAP_PARAMETER_UPDATE_RESPONSE);
    EXPECT_EQ(p.last16(0), 0);
    EXPECT_EQ(p.asked.interval_min, 16);
    EXPECT_EQ(p.asked.timeout, 600);

    // Outside the limits: refused, the caller not asked.
    p.asked = {};
    p.command(L2CAP_PARAMETER_UPDATE_REQUEST, 2, {2, 0, 32, 0, 4, 0, 0x58, 0x02});
    EXPECT_EQ(p.last16(0), 1);
    EXPECT_EQ(p.asked.interval_min, 0);

    // Refused by the caller.
    p.parameters = false;
    p.command(L2CAP_PARAMETER_UPDATE_REQUEST, 3, {16, 0, 32, 0, 4, 0, 0x58, 0x02});
    EXPECT_EQ(p.last16(0), 1);

    // A peripheral is never asked.
    Peer q(true, false);

    q.command(L2CAP_PARAMETER_UPDATE_REQUEST, 4, {16, 0, 32, 0, 4, 0, 0x58, 0x02});
    EXPECT_EQ(q.last_code(), L2CAP_COMMAND_REJECT);
}

TEST(L2cap, OpensACreditBasedChannel)
{
    Peer           p(true);
    l2cap_channel *c = l2cap_connect(&p.link, 0x0080, nullptr, nullptr);

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(p.last_code(), L2CAP_LE_CONNECTION_REQUEST);
    EXPECT_EQ(p.last16(0), 0x0080);
    EXPECT_EQ(p.last16(2), 0x40);
    EXPECT_EQ(p.last16(4), L2CAP_MTU);
    EXPECT_EQ(p.last16(6), L2CAP_LE_MPS);
    EXPECT_EQ(p.last16(8), L2CAP_LE_CREDITS);

    // The peer: CID 0x0045, an MTU of 100, an MPS of 23, 2 credits.
    p.command(L2CAP_LE_CONNECTION_RESPONSE, p.last_ident(), {0x45, 0x00, 100, 0, 23, 0, 2, 0, 0, 0});
    EXPECT_EQ(c->state, L2CAP_OPEN);
    EXPECT_EQ(c->tx_credits, 2);
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_OPENED);

    // 60 bytes in K-frames of 23: 21 + 2 of length, 23, 16; 2 credits send the first two.
    Bytes sdu(60);

    for(size_t i = 0; i < sdu.size(); i++) sdu[i] = (uint8_t)i;

    p.sent.clear();
    ASSERT_EQ(l2cap_send(&p.link, c, sdu.data(), sdu.size()), 0);
    ASSERT_EQ(p.sent.size(), 2u);
    EXPECT_EQ(p.sent[0].size(), 4u + 23);
    EXPECT_EQ(p.sent[0][2], 0x45);
    EXPECT_EQ(p.sent[0][4], 60);
    EXPECT_EQ(p.sent[0][6], 0);
    EXPECT_EQ(p.sent[1][4], 21);
    EXPECT_EQ(c->tx_credits, 0);
    EXPECT_EQ(l2cap_send(&p.link, c, sdu.data(), 1), L2CAP_E_BUSY);

    // More credits: the rest goes, and the caller is told.
    p.command(L2CAP_FLOW_CONTROL_CREDIT, 7, {0x45, 0x00, 5, 0});
    ASSERT_EQ(p.sent.size(), 3u);
    EXPECT_EQ(p.sent[2].size(), 4u + 16);
    EXPECT_EQ(p.sent[2][4], 44);
    EXPECT_EQ(c->tx_credits, 4);
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_SENT);

    Bytes big(101);

    EXPECT_EQ(l2cap_send(&p.link, c, big.data(), big.size()), L2CAP_E_SIZE);

    // Too many credits: the channel is closed.
    p.command(L2CAP_FLOW_CONTROL_CREDIT, 8, {0x45, 0x00, 0xFF, 0xFF});
    EXPECT_EQ(p.last_code(), L2CAP_DISCONNECTION_REQUEST);
    EXPECT_EQ(c->state, L2CAP_WAIT_DISCONNECT);
}

TEST(L2cap, ReceivesOnACreditBasedChannel)
{
    Peer p(true);

    // The peer opens one: CID 0x0050, MTU 512, MPS 100, 3 credits.
    p.command(L2CAP_LE_CONNECTION_REQUEST, 1, {0x80, 0x00, 0x50, 0x00, 0x00, 0x02, 100, 0, 3, 0});
    EXPECT_EQ(p.last_code(), L2CAP_LE_CONNECTION_RESPONSE);
    EXPECT_EQ(p.last16(0), 0x40);
    EXPECT_EQ(p.last16(8), L2CAP_RESULT_SUCCESS);

    l2cap_channel *c = l2cap_find(&p.link, 0x40);

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->state, L2CAP_OPEN);
    EXPECT_EQ(c->tx_credits, 3);
    EXPECT_EQ(c->remote_mps, 100);

    // An SDU of 5 bytes in two K-frames.
    p.sent.clear();
    p.pdu(0x40, {5, 0, 'a', 'b'});
    p.pdu(0x40, {'c', 'd', 'e'});
    EXPECT_EQ(p.events.back().what, L2CAP_EVENT_DATA);
    EXPECT_EQ(p.events.back().data, (Bytes{'a', 'b', 'c', 'd', 'e'}));
    EXPECT_EQ(c->rx_credits, L2CAP_LE_CREDITS - 2);
    EXPECT_TRUE(p.sent.empty());

    // Two more: down to half, the credits are given back.
    p.pdu(0x40, {0, 0});
    p.pdu(0x40, {1, 0, 'x'});
    ASSERT_EQ(p.sent.size(), 1u);
    EXPECT_EQ(p.last_code(), L2CAP_FLOW_CONTROL_CREDIT);
    EXPECT_EQ(p.last16(0), 0x40);
    EXPECT_EQ(p.last16(2), 4);
    EXPECT_EQ(c->rx_credits, L2CAP_LE_CREDITS);

    // An SDU longer than DOS64's MTU closes the channel.
    p.pdu(0x40, {0x01, 0x10});
    EXPECT_EQ(p.last_code(), L2CAP_DISCONNECTION_REQUEST);

    // A CID outside LE's range, and a PSM nobody takes.
    p.command(L2CAP_LE_CONNECTION_REQUEST, 2, {0x80, 0x00, 0x90, 0x00, 0x00, 0x02, 100, 0, 3, 0});
    EXPECT_EQ(p.last16(8), L2CAP_LE_RESULT_INVALID_SOURCE);
    p.accept = false;
    p.command(L2CAP_LE_CONNECTION_REQUEST, 3, {0x81, 0x00, 0x51, 0x00, 0x00, 0x02, 100, 0, 3, 0});
    EXPECT_EQ(p.last16(8), L2CAP_RESULT_PSM_NOT_SUPPORTED);
    p.command(L2CAP_LE_CONNECTION_REQUEST, 4, {0x81, 0x00, 0x52, 0x00, 0x10, 0x00, 100, 0, 3, 0});
    EXPECT_EQ(p.last16(8), L2CAP_LE_RESULT_UNACCEPTABLE);
}

TEST(L2cap, ClosesAChannelSentPastItsCredits)
{
    Peer p(true);

    p.command(L2CAP_LE_CONNECTION_REQUEST, 1, {0x80, 0x00, 0x50, 0x00, 0x00, 0x02, 100, 0, 3, 0});

    l2cap_channel *c = l2cap_find(&p.link, 0x40);

    // DOS64 gives credits back before they run out; a peer that sends with none left breaks the rules.
    p.pdu(0x40, {1, 0, 'a'});
    EXPECT_EQ(c->state, L2CAP_OPEN);
    c->rx_credits = 0;
    p.pdu(0x40, {1, 0, 'b'});
    EXPECT_EQ(c->state, L2CAP_WAIT_DISCONNECT);
}

TEST(L2cap, RefusedCreditBasedChannel)
{
    Peer           p(true);
    l2cap_channel *c = l2cap_connect(&p.link, 0x0080, nullptr, nullptr);

    p.command(L2CAP_LE_CONNECTION_RESPONSE, p.last_ident(), {0, 0, 0, 0, 0, 0, 0, 0, 0x02, 0x00});
    EXPECT_EQ(c->state, L2CAP_CLOSED);
    EXPECT_EQ(p.events.back().value, L2CAP_RESULT_PSM_NOT_SUPPORTED);

    // Rejected outright, as a peer without credit-based channels does.
    c = l2cap_connect(&p.link, 0x0080, nullptr, nullptr);
    p.command(L2CAP_COMMAND_REJECT, p.last_ident(), {0, 0});
    EXPECT_EQ(c->state, L2CAP_CLOSED);
    EXPECT_EQ(p.events.back().value, L2CAP_CLOSED_REJECTED);
}

TEST(L2cap, RunsOutOfChannels)
{
    Peer p(true);

    for(int i = 0; i < L2CAP_CHANNELS; i++) ASSERT_NE(l2cap_connect(&p.link, 0x0080, nullptr, nullptr), nullptr);

    EXPECT_EQ(l2cap_connect(&p.link, 0x0080, nullptr, nullptr), nullptr);
}
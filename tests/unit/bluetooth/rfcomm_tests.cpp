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
 * @file rfcomm_tests.cpp
 * @brief Unit tests for RFCOMM (drivers/bluetooth/rfcomm.c): frames and their FCS against TS 07.10's, the multiplexer
 * between two sessions, as client and server, credit-based flow control, a peer without it, the control commands and
 * the timeouts.
 */

#include <gtest/gtest.h>

#include <deque>
#include <vector>

#include "rfcomm.h"

namespace
{
using Bytes = std::vector<uint8_t>;

struct Event
{
    uint8_t dlci;
    int     what;
    int     value;
    Bytes   data;
};

/** A session, what it sent and what it told. */
struct Side
{
    rfcomm_session     session;
    std::deque<Bytes>  sent;
    std::vector<Event> events;
    rfcomm_ops         ops{};
    int                listen = 0;  ///< The server channel it takes, 0 for none.
    int                owner  = 0;

    explicit Side(bool initiator, uint16_t mtu = 1024)
    {
        ops.send   = send;
        ops.event  = event;
        ops.accept = accept;
        rfcomm_init(&session, initiator, mtu, &ops, this);
        session.now = 1000;
    }

    static void send(void *context, rfcomm_session *, const uint8_t *frame, size_t length)
    { static_cast<Side *>(context)->sent.emplace_back(frame, frame + length); }

    static void event(void *context, rfcomm_session *, uint8_t dlci, int what, int value, const uint8_t *data,
                      size_t length)
    { static_cast<Side *>(context)->events.push_back({dlci, what, value, Bytes(data, data + length)}); }

    static bool accept(void *context, rfcomm_session *, uint8_t channel, rfcomm_dlc *dlc)
    {
        auto *side = static_cast<Side *>(context);

        if(channel != side->listen) return false;

        dlc->owner = &side->owner;
        return true;
    }

    int count(int what) const
    {
        int n = 0;

        for(const Event &e : events) n += e.what == what;

        return n;
    }

    const Event *last(int what) const
    {
        for(auto it = events.rbegin(); it != events.rend(); ++it)
            if(it->what == what) return &*it;

        return nullptr;
    }
};

/** Hands each side's frames to the other until neither sends. */
void pump(Side &a, Side &b)
{
    while(!a.sent.empty() || !b.sent.empty())
    {
        while(!a.sent.empty())
        {
            Bytes f = a.sent.front();
            a.sent.pop_front();
            rfcomm_input(&b.session, f.data(), f.size());
        }

        while(!b.sent.empty())
        {
            Bytes f = b.sent.front();
            b.sent.pop_front();
            rfcomm_input(&a.session, f.data(), f.size());
        }
    }
}

Bytes frame(uint8_t dlci, bool cr, uint8_t control, int credits, const Bytes &data)
{
    Bytes out(data.size() + RFCOMM_OVERHEAD);

    out.resize(rfcomm_frame(out.data(), dlci, cr, control, credits, data.data(), data.size()));
    return out;
}

/** An open session and a DLC from @p client to @p server's channel 3. */
int open_dlc(Side &client, Side &server)
{
    server.listen = 3;
    rfcomm_start(&client.session);

    int dlci = rfcomm_open(&client.session, 3, &client.owner);

    pump(client, server);
    return dlci;
}
}  // namespace

TEST(Rfcomm, FcsOfKnownFrames)
{
    // SABM and UA on DLCI 0, DISC, and the UIH's FCS over its address and control only.
    EXPECT_EQ(frame(0, true, RFCOMM_SABM | RFCOMM_PF, -1, {}), (Bytes{0x03, 0x3F, 0x01, 0x1C}));
    EXPECT_EQ(frame(0, true, RFCOMM_UA | RFCOMM_PF, -1, {}), (Bytes{0x03, 0x73, 0x01, 0xD7}));
    EXPECT_EQ(frame(0, true, RFCOMM_DISC | RFCOMM_PF, -1, {}), (Bytes{0x03, 0x53, 0x01, 0xFD}));

    Bytes uih = frame(0, true, RFCOMM_UIH, -1, {0x83, 0x11, 0x02, 0xF0, 0x07, 0x00, 0x7F, 0x00, 0x00, 0x07});

    EXPECT_EQ(uih.front(), 0x03);
    EXPECT_EQ(uih[2], 0x15);
    EXPECT_EQ(uih.back(), 0x70);

    // TS 07.10's check: the FCS taken over the bytes and their FCS leaves CFh.
    uint8_t check[] = {0x03, 0x3F, 0x01, 0x1C};
    uint8_t crc     = 0xFF;

    for(uint8_t b : check)
    {
        crc ^= b;

        for(int i = 0; i < 8; i++) crc = (uint8_t)(crc & 1 ? (crc >> 1) ^ 0xE0 : crc >> 1);
    }

    EXPECT_EQ(crc, 0xCF);
}

TEST(Rfcomm, FramesTakenApart)
{
    Bytes         data(200, 0x5A);
    Bytes         f = frame(4, false, RFCOMM_UIH | RFCOMM_PF, 5, data);
    rfcomm_parsed p;

    // Two bytes of length past 127, and the credits before the data.
    ASSERT_EQ(f.size(), data.size() + 6);
    EXPECT_EQ(f[2], (uint8_t)(200 << 1));
    EXPECT_EQ(f[3], 200 >> 7);
    ASSERT_TRUE(rfcomm_parse(f.data(), f.size(), true, &p));
    EXPECT_EQ(p.dlci, 4);
    EXPECT_FALSE(p.cr);
    EXPECT_EQ(p.credits, 5);
    EXPECT_EQ(Bytes(p.data, p.data + p.length), data);

    // A bad FCS, a length past the frame, an address without EA.
    f.back() ^= 1;
    EXPECT_FALSE(rfcomm_parse(f.data(), f.size(), true, &p));
    f.back() ^= 1;
    EXPECT_FALSE(rfcomm_parse(f.data(), f.size() - 1, true, &p));
    f[0] &= 0xFE;
    EXPECT_FALSE(rfcomm_parse(f.data(), f.size(), true, &p));
}

TEST(Rfcomm, ClientOpensServersChannel)
{
    Side client(true), server(false);
    int  dlci = open_dlc(client, server);

    // The peer's channel 3 on an even DLCI, as DOS64 started the session.
    ASSERT_EQ(dlci, 6);
    EXPECT_EQ(client.session.state, RFCOMM_SESSION_OPEN);
    EXPECT_EQ(server.session.state, RFCOMM_SESSION_OPEN);
    ASSERT_EQ(client.count(RFCOMM_EVENT_OPENED), 1);
    ASSERT_EQ(server.count(RFCOMM_EVENT_OPENED), 1);
    EXPECT_EQ(client.last(RFCOMM_EVENT_OPENED)->value, RFCOMM_N1_MAX);

    // Credit-based flow control agreed both ways, each with the other's 7 credits; MSC both ways.
    rfcomm_dlc *c = rfcomm_find(&client.session, 6), *s = rfcomm_find(&server.session, 6);

    ASSERT_TRUE(c && s);
    EXPECT_TRUE(c->cfc);
    EXPECT_TRUE(s->cfc);
    EXPECT_EQ(c->tx_credits, RFCOMM_CREDITS);
    EXPECT_EQ(s->tx_credits, RFCOMM_CREDITS);
    EXPECT_EQ(s->owner, &server.owner);
    EXPECT_EQ(client.last(RFCOMM_EVENT_MODEM)->value, RFCOMM_MODEM_DEFAULT);
    EXPECT_EQ(server.last(RFCOMM_EVENT_MODEM)->value, RFCOMM_MODEM_DEFAULT);

    // Data both ways.
    const uint8_t at[] = "AT+CKPD=200\r";

    ASSERT_EQ(rfcomm_send(&server.session, 6, at, sizeof(at) - 1), 0);
    pump(client, server);
    EXPECT_EQ(client.last(RFCOMM_EVENT_DATA)->data, Bytes(at, at + sizeof(at) - 1));
    ASSERT_EQ(rfcomm_send(&client.session, 6, (const uint8_t *)"\r\nOK\r\n", 6), 0);
    pump(client, server);
    EXPECT_EQ(server.last(RFCOMM_EVENT_DATA)->data.size(), 6u);

    // Closed by the client, which ends the session with its last DLC.
    rfcomm_close(&client.session, 6);
    pump(client, server);
    EXPECT_EQ(client.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_NORMAL);
    EXPECT_EQ(server.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_NORMAL);
    EXPECT_EQ(client.session.state, RFCOMM_SESSION_CLOSED);
    EXPECT_EQ(server.session.state, RFCOMM_SESSION_CLOSED);
    EXPECT_EQ(client.count(RFCOMM_EVENT_SESSION), 1);
    EXPECT_EQ(server.count(RFCOMM_EVENT_SESSION), 1);
}

TEST(Rfcomm, ResponderOpensInitiatorsChannel)
{
    Side client(true), server(false);

    open_dlc(client, server);

    // The side that did not start the session reaches the initiator's channels on odd DLCIs.
    client.listen = 9;

    int dlci = rfcomm_open(&server.session, 9, &server.owner);

    ASSERT_EQ(dlci, 19);
    pump(client, server);
    ASSERT_NE(rfcomm_find(&client.session, 19), nullptr);
    EXPECT_EQ(rfcomm_find(&client.session, 19)->state, RFCOMM_DLC_OPEN);
    EXPECT_EQ(rfcomm_find(&server.session, 19)->state, RFCOMM_DLC_OPEN);
}

TEST(Rfcomm, ResponderAsksBeforeTheSessionStarts)
{
    Side client(true), server(false);

    // DOS64 took the device's session and asks for a DLC before the device's SABM: it waits, then opens.
    client.listen = 2;

    int dlci = rfcomm_open(&server.session, 2, &server.owner);

    ASSERT_EQ(dlci, 5);
    EXPECT_TRUE(server.sent.empty());
    rfcomm_start(&client.session);
    rfcomm_open(&client.session, 7, nullptr);
    server.listen = 7;
    pump(client, server);
    EXPECT_EQ(rfcomm_find(&server.session, 5)->state, RFCOMM_DLC_OPEN);
    EXPECT_EQ(rfcomm_find(&client.session, 14)->state, RFCOMM_DLC_OPEN);
}

TEST(Rfcomm, NobodyListening)
{
    Side client(true), server(false);

    server.listen = 4;
    rfcomm_start(&client.session);

    int dlci = rfcomm_open(&client.session, 3, nullptr);

    pump(client, server);

    // PN answered DM: refused, and the session ended with its only DLC.
    EXPECT_EQ(client.last(RFCOMM_EVENT_CLOSED)->dlci, dlci);
    EXPECT_EQ(client.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_REFUSED);
    EXPECT_EQ(client.session.state, RFCOMM_SESSION_CLOSED);
    EXPECT_EQ(server.count(RFCOMM_EVENT_OPENED), 0);
}

TEST(Rfcomm, CreditsRunOutAndComeBack)
{
    Side client(true), server(false);

    open_dlc(client, server);

    // The client sends its 7 credits' worth without the server's frames reaching it: the 8th waits.
    for(int i = 0; i < RFCOMM_CREDITS; i++) ASSERT_EQ(rfcomm_send(&client.session, 6, (const uint8_t *)"x", 1), 0);

    EXPECT_EQ(rfcomm_send(&client.session, 6, (const uint8_t *)"x", 1), RFCOMM_E_BUSY);

    // The server takes them, giving credits back as it uses them; the client hears it may send again.
    pump(client, server);
    EXPECT_EQ(server.count(RFCOMM_EVENT_DATA), RFCOMM_CREDITS);
    EXPECT_EQ(client.count(RFCOMM_EVENT_SENT), 1);
    EXPECT_GT(rfcomm_find(&client.session, 6)->tx_credits, 0);
    EXPECT_EQ(rfcomm_send(&client.session, 6, (const uint8_t *)"x", 1), 0);

    // A frame longer than N1 is refused.
    Bytes big(RFCOMM_N1_MAX + 1);

    EXPECT_EQ(rfcomm_send(&client.session, 6, big.data(), big.size()), RFCOMM_E_SIZE);
}

TEST(Rfcomm, SmallL2capMtuLowersN1)
{
    Side client(true, 672), server(false, 1024);

    open_dlc(client, server);

    // The client's channel takes 672 bytes: N1 is 666 both ways.
    EXPECT_EQ(rfcomm_find(&client.session, 6)->n1, 666);
    EXPECT_EQ(rfcomm_find(&server.session, 6)->n1, 666);
}

TEST(Rfcomm, PeerWithoutCredits)
{
    Side client(true);

    rfcomm_start(&client.session);

    int dlci = rfcomm_open(&client.session, 1, nullptr);

    client.sent.clear();
    rfcomm_input(&client.session, frame(0, true, RFCOMM_UA | RFCOMM_PF, -1, {}).data(), 4);
    ASSERT_EQ(dlci, 2);
    ASSERT_EQ(client.sent.size(), 1u);

    // An RFCOMM 1.0 peer answers PN with CL 0 and no credits, takes the SABM, and stops the flow with MSC's FC.
    Bytes pn = {0x81, 0x11, 0x02, 0x00, 0x07, 0x00, 0x7F, 0x00, 0x00, 0x00};

    rfcomm_input(&client.session, frame(0, true, RFCOMM_UIH, -1, pn).data(), frame(0, true, RFCOMM_UIH, -1, pn).size());
    rfcomm_input(&client.session, frame(2, true, RFCOMM_UA | RFCOMM_PF, -1, {}).data(), 4);
    ASSERT_EQ(client.count(RFCOMM_EVENT_OPENED), 1);
    EXPECT_EQ(client.last(RFCOMM_EVENT_OPENED)->value, 127);
    EXPECT_FALSE(rfcomm_find(&client.session, 2)->cfc);
    EXPECT_EQ(rfcomm_send(&client.session, 2, (const uint8_t *)"x", 1), 0);

    Bytes msc = {0xE3, 0x05, 0x0B, 0x8F};
    Bytes f   = frame(0, true, RFCOMM_UIH, -1, msc);

    rfcomm_input(&client.session, f.data(), f.size());
    EXPECT_EQ(rfcomm_send(&client.session, 2, (const uint8_t *)"x", 1), RFCOMM_E_BUSY);

    // The MSC answered as it came, then flow on again.
    rfcomm_parsed p;

    ASSERT_TRUE(rfcomm_parse(client.sent.back().data(), client.sent.back().size(), false, &p));
    EXPECT_EQ(p.data[0], 0xE1);
    msc[3] = 0x8D;
    f      = frame(0, true, RFCOMM_UIH, -1, msc);
    rfcomm_input(&client.session, f.data(), f.size());
    EXPECT_EQ(client.count(RFCOMM_EVENT_SENT), 1);
    EXPECT_EQ(rfcomm_send(&client.session, 2, (const uint8_t *)"x", 1), 0);

    // FCoff stops every DLC; FCon lets them go.
    Bytes fcoff = frame(0, true, RFCOMM_UIH, -1, {0x63, 0x01});
    Bytes fcon  = frame(0, true, RFCOMM_UIH, -1, {0xA3, 0x01});

    rfcomm_input(&client.session, fcoff.data(), fcoff.size());
    EXPECT_EQ(rfcomm_send(&client.session, 2, (const uint8_t *)"x", 1), RFCOMM_E_BUSY);
    rfcomm_input(&client.session, fcon.data(), fcon.size());
    EXPECT_EQ(rfcomm_send(&client.session, 2, (const uint8_t *)"x", 1), 0);
}

TEST(Rfcomm, ControlCommands)
{
    Side client(true), server(false);

    open_dlc(client, server);

    // Test echoed; RPN asked for and set; RLS told; an unknown command answered NSC.
    ASSERT_EQ(rfcomm_test(&client.session, (const uint8_t *)"ping", 4), 0);
    pump(client, server);
    EXPECT_EQ(client.last(RFCOMM_EVENT_TEST)->data, (Bytes{'p', 'i', 'n', 'g'}));

    const uint8_t port[7] = {0x07, 0x03, 0x00, 0x11, 0x13, 0x7F, 0x3F};

    ASSERT_EQ(rfcomm_port(&client.session, 6, port), 0);
    pump(client, server);
    EXPECT_EQ(server.last(RFCOMM_EVENT_PORT)->data, Bytes(port, port + 7));
    ASSERT_EQ(rfcomm_port(&client.session, 6, nullptr), 0);
    ASSERT_EQ(rfcomm_line_status(&server.session, 6, 0x03), 0);
    pump(client, server);
    EXPECT_EQ(client.last(RFCOMM_EVENT_LINE)->value, 0x03);

    ASSERT_EQ(rfcomm_modem(&client.session, 6, RFCOMM_MODEM_RTC | RFCOMM_MODEM_IC), 0);
    pump(client, server);
    EXPECT_EQ(server.last(RFCOMM_EVENT_MODEM)->value, RFCOMM_MODEM_RTC | RFCOMM_MODEM_IC);

    Bytes unknown = frame(0, true, RFCOMM_UIH, -1, {0xFF, 0x01});

    client.sent.clear();
    rfcomm_input(&client.session, unknown.data(), unknown.size());

    rfcomm_parsed p;

    ASSERT_EQ(client.sent.size(), 1u);
    ASSERT_TRUE(rfcomm_parse(client.sent.back().data(), client.sent.back().size(), false, &p));
    EXPECT_EQ(p.data[0], (uint8_t)(RFCOMM_MCC_NSC << 2 | 1));
    EXPECT_EQ(p.data[2], 0xFF);
}

TEST(Rfcomm, ServerEndsTheDlcAndClientTheSession)
{
    Side client(true), server(false);

    open_dlc(client, server);
    rfcomm_close(&server.session, 6);
    pump(client, server);

    EXPECT_EQ(server.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_NORMAL);
    EXPECT_EQ(client.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_NORMAL);
    EXPECT_EQ(client.count(RFCOMM_EVENT_SESSION), 1);
    EXPECT_EQ(server.count(RFCOMM_EVENT_SESSION), 1);
}

TEST(Rfcomm, Timeouts)
{
    Side client(true);

    // SABM unanswered: the session and the DLC waiting for it end.
    rfcomm_start(&client.session);
    rfcomm_open(&client.session, 2, nullptr);
    client.session.now += RFCOMM_TIMEOUT;
    rfcomm_timeouts(&client.session);
    EXPECT_EQ(client.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_SESSION);
    EXPECT_EQ(client.last(RFCOMM_EVENT_SESSION)->value, RFCOMM_CLOSED_TIMEOUT);

    // A PN unanswered on an open session.
    Side other(true);

    rfcomm_start(&other.session);

    int dlci = rfcomm_open(&other.session, 5, nullptr);

    rfcomm_input(&other.session, frame(0, true, RFCOMM_UA | RFCOMM_PF, -1, {}).data(), 4);

    other.session.now += RFCOMM_TIMEOUT - 1;
    rfcomm_timeouts(&other.session);
    EXPECT_EQ(other.count(RFCOMM_EVENT_CLOSED), 0);
    other.session.now += 1;
    rfcomm_timeouts(&other.session);
    EXPECT_EQ(other.last(RFCOMM_EVENT_CLOSED)->dlci, dlci);
    EXPECT_EQ(other.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_TIMEOUT);
}

TEST(Rfcomm, LinkDown)
{
    Side client(true), server(false);

    open_dlc(client, server);
    rfcomm_down(&client.session);
    EXPECT_EQ(client.last(RFCOMM_EVENT_CLOSED)->value, RFCOMM_CLOSED_SESSION);
    EXPECT_EQ(client.last(RFCOMM_EVENT_SESSION)->value, RFCOMM_CLOSED_SESSION);
    EXPECT_TRUE(client.sent.empty());
}
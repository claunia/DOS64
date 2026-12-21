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
 * @file usbmux_tests.cpp
 * @brief Tests of IPHETH.SYS's usbmux against an iPhone played by the test: the handshake, connections and data.
 */

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "usbmux.h"

namespace
{

using Bytes = std::vector<uint8_t>;

void put16(Bytes &b, uint16_t v)
{
    b.push_back(uint8_t(v >> 8));
    b.push_back(uint8_t(v));
}

void put32(Bytes &b, uint32_t v)
{
    for(int s = 24; s >= 0; s -= 8) b.push_back(uint8_t(v >> s));
}

uint16_t get16(const Bytes &b, size_t at) { return uint16_t(b.at(at) << 8 | b.at(at + 1)); }

uint32_t get32(const Bytes &b, size_t at)
{ return uint32_t(b.at(at)) << 24 | uint32_t(b.at(at + 1)) << 16 | uint32_t(b.at(at + 2)) << 8 | b.at(at + 3); }

/** A TCP packet the host sent, taken apart. */
struct Tcp
{
    uint16_t port, device_port;
    uint32_t seq, ack;
    uint8_t  flags;
    uint16_t window;
    Bytes    data;
};

/** The iPhone: what the host sends it, and the packets it sends the host. */
struct Phone
{
    std::vector<Bytes> sent;  // The host's packets.
    int                ready   = -1;
    int                version = 0;  // The header the host's packets have: 1 until SETUP.
    uint16_t           seq     = 100;
    std::string        messages;
    bool               fail = false;

    std::unique_ptr<usbmux> mux = std::make_unique<usbmux>();

    usbmux_host host()
    {
        usbmux_host h{};

        h.context = this;
        h.send    = [](void *c, const uint8_t *p, uint32_t n)
        {
            auto *phone = static_cast<Phone *>(c);

            if(phone->fail) return false;

            phone->sent.emplace_back(p, p + n);
            return true;
        };
        h.ready   = [](void *c, int v) { static_cast<Phone *>(c)->ready = v; };
        h.message = [](void *c, int type, const char *text, uint32_t n)
        { static_cast<Phone *>(c)->messages += std::to_string(type) + ":" + std::string(text, n) + ";"; };
        return h;
    }

    /** A packet from the iPhone, with the header the host expects now. */
    Bytes packet(uint32_t protocol, const Bytes &payload, uint16_t rx = 0)
    {
        Bytes b;
        bool  v2 = mux->version >= 2;

        put32(b, protocol);
        put32(b, uint32_t((v2 ? 16 : 8) + payload.size()));

        if(v2)
        {
            put32(b, USBMUX_DEVICE_MAGIC);
            put16(b, seq++);
            put16(b, rx);
        }

        b.insert(b.end(), payload.begin(), payload.end());
        return b;
    }

    Bytes tcp(uint16_t device_port, uint16_t port, uint32_t s, uint32_t a, uint8_t flags, uint16_t window,
              const Bytes &data = {})
    {
        Bytes t;

        put16(t, device_port);
        put16(t, port);
        put32(t, s);
        put32(t, a);
        t.push_back(5 << 4);
        t.push_back(flags);
        put16(t, window);
        put32(t, 0);
        t.insert(t.end(), data.begin(), data.end());
        return packet(USBMUX_PROTOCOL_TCP, t);
    }

    void give(const Bytes &b) { usbmux_input(mux.get(), b.data(), uint32_t(b.size())); }

    /** The handshake, the iPhone answering version @p major. */
    void start(uint32_t major = 2)
    {
        usbmux_host h = host();

        ASSERT_TRUE(usbmux_start(mux.get(), &h));

        Bytes v;

        put32(v, major);
        put32(v, 0);
        put32(v, 0);
        give(packet(USBMUX_PROTOCOL_VERSION, v));
    }

    /** The host's last packet, as TCP. */
    Tcp last_tcp()
    {
        const Bytes &p = sent.back();
        size_t header  = get32(p, 0) == USBMUX_PROTOCOL_TCP && p.size() >= 16 && get32(p, 8) == USBMUX_MAGIC ? 16 : 8;

        EXPECT_EQ(get32(p, 0), uint32_t(USBMUX_PROTOCOL_TCP));
        EXPECT_EQ(get32(p, 4), p.size());

        Tcp t{get16(p, header),
              get16(p, header + 2),
              get32(p, header + 4),
              get32(p, header + 8),
              p.at(header + 13),
              get16(p, header + 14),
              Bytes(p.begin() + long(header) + 20, p.end())};

        EXPECT_EQ(p.at(header + 12), 5 << 4);
        return t;
    }
};

/** A connection's user, recording what it hears. */
struct User
{
    int         connected = -1, closed = 0, writable = 0;
    std::string data;

    usbmux_handler handler()
    {
        usbmux_handler h{};

        h.context   = this;
        h.connected = [](void *c, usbmux_connection *, bool ok) { static_cast<User *>(c)->connected = ok; };
        h.received  = [](void *c, usbmux_connection *, const uint8_t *d, uint32_t n)
        { static_cast<User *>(c)->data.append(reinterpret_cast<const char *>(d), n); };
        h.writable = [](void *c, usbmux_connection *) { static_cast<User *>(c)->writable++; };
        h.closed   = [](void *c, usbmux_connection *) { static_cast<User *>(c)->closed++; };
        return h;
    }
};

/** A connection to lockdown, accepted. */
usbmux_connection *open(Phone &phone, User &user, uint16_t window = 512)
{
    usbmux_handler h = user.handler();

    usbmux_connection *c = usbmux_connect(phone.mux.get(), 62078, &h);

    EXPECT_NE(c, nullptr);

    if(!c) return nullptr;

    phone.give(phone.tcp(62078, c->port, 0, 1, USBMUX_SYN | USBMUX_ACK, window));
    EXPECT_EQ(user.connected, 1);
    return c;
}

}  // namespace

TEST(Usbmux, HandshakeVersion2)
{
    Phone       phone;
    usbmux_host h = phone.host();

    ASSERT_TRUE(usbmux_start(phone.mux.get(), &h));

    // VERSION under the 8-byte header: 2.0 and padding.
    ASSERT_EQ(phone.sent.size(), 1u);
    EXPECT_EQ(phone.sent[0], (Bytes{0, 0, 0, 0, 0, 0, 0, 20, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0}));
    EXPECT_EQ(phone.ready, -1);

    Bytes v;

    put32(v, 2);
    put32(v, 0);
    put32(v, 0);
    phone.give(phone.packet(USBMUX_PROTOCOL_VERSION, v));

    // SETUP, 07, under the 16-byte header: the host's packet 0, and FFFF for the iPhone's.
    ASSERT_EQ(phone.sent.size(), 2u);
    EXPECT_EQ(phone.sent[1], (Bytes{0, 0, 0, 2, 0, 0, 0, 17, 0xFE, 0xED, 0xFA, 0xCE, 0, 0, 0xFF, 0xFF, 7}));
    EXPECT_EQ(phone.ready, 2);
    EXPECT_EQ(phone.mux->state, USBMUX_ACTIVE);
}

TEST(Usbmux, HandshakeVersion1)
{
    Phone phone;

    phone.start(1);

    // No SETUP, and the connections keep the 8-byte header.
    EXPECT_EQ(phone.sent.size(), 1u);
    EXPECT_EQ(phone.ready, 1);

    User               user;
    usbmux_handler     h = user.handler();
    usbmux_connection *c = usbmux_connect(phone.mux.get(), 62078, &h);

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(phone.sent.back().size(), 8u + 20u);
    EXPECT_EQ(get32(phone.sent.back(), 4), 28u);
}

TEST(Usbmux, HandshakeOtherVersion)
{
    Phone phone;

    phone.start(3);
    EXPECT_EQ(phone.ready, 0);
    EXPECT_EQ(phone.mux->state, USBMUX_FAILED);

    User           user;
    usbmux_handler h = user.handler();

    EXPECT_EQ(usbmux_connect(phone.mux.get(), 62078, &h), nullptr);
}

TEST(Usbmux, ControlMessages)
{
    Phone phone;

    phone.start();
    phone.give(phone.packet(USBMUX_PROTOCOL_CONTROL, Bytes{7, 'h', 'i'}));
    phone.give(phone.packet(USBMUX_PROTOCOL_CONTROL, Bytes{3, 'b', 'a', 'd'}));
    EXPECT_EQ(phone.messages, "7:hi;3:bad;");
}

TEST(Usbmux, Connect)
{
    Phone phone;

    phone.start();

    User           user;
    usbmux_handler h = user.handler();

    usbmux_connection *c = usbmux_connect(phone.mux.get(), 62078, &h);

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->state, USBMUX_CONNECTING);

    // SYN from the host's port 1, sequence 0, the window of 128 KiB shifted by 8, the host's packet 1.
    Tcp syn = phone.last_tcp();

    EXPECT_EQ(syn.port, 1);
    EXPECT_EQ(syn.device_port, 62078);
    EXPECT_EQ(syn.seq, 0u);
    EXPECT_EQ(syn.ack, 0u);
    EXPECT_EQ(syn.flags, USBMUX_SYN);
    EXPECT_EQ(syn.window, 512);
    EXPECT_EQ(get16(phone.sent.back(), 12), 1);

    // SYN and ACK: the host acknowledges, and the iPhone's last number is echoed.
    Bytes t = phone.tcp(62078, 1, 0, 1, USBMUX_SYN | USBMUX_ACK, 512);

    t[14] = 0x12;
    t[15] = 0x34;
    phone.give(t);
    EXPECT_EQ(user.connected, 1);
    EXPECT_EQ(c->state, USBMUX_CONNECTED);

    Tcp ack = phone.last_tcp();

    EXPECT_EQ(ack.flags, USBMUX_ACK);
    EXPECT_EQ(ack.seq, 1u);
    EXPECT_EQ(ack.ack, 1u);
    EXPECT_EQ(get16(phone.sent.back(), 14), 0x1234);

    // A second connection has the next port.
    User               other;
    usbmux_handler     h2 = other.handler();
    usbmux_connection *d  = usbmux_connect(phone.mux.get(), 62078, &h2);

    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->port, 2);
}

TEST(Usbmux, Refused)
{
    Phone phone;

    phone.start();

    User           user;
    usbmux_handler h = user.handler();

    usbmux_connection *c = usbmux_connect(phone.mux.get(), 1234, &h);

    ASSERT_NE(c, nullptr);

    size_t before = phone.sent.size();

    phone.give(phone.tcp(1234, 1, 0, 0, USBMUX_RST, 0));
    EXPECT_EQ(user.connected, 0);
    EXPECT_EQ(c->state, USBMUX_FREE);
    EXPECT_EQ(phone.sent.size(), before);  // RST is not answered.
}

TEST(Usbmux, Receive)
{
    Phone phone;

    phone.start();

    User               user;
    usbmux_connection *c = open(phone, user);

    ASSERT_NE(c, nullptr);

    phone.give(phone.tcp(62078, c->port, 1, 1, USBMUX_ACK, 512, Bytes{'h', 'e', 'l', 'l', 'o'}));
    EXPECT_EQ(user.data, "hello");

    // Acknowledged at once.
    Tcp ack = phone.last_tcp();

    EXPECT_EQ(ack.flags, USBMUX_ACK);
    EXPECT_EQ(ack.ack, 6u);
    EXPECT_TRUE(ack.data.empty());
}

TEST(Usbmux, PacketAcrossTransfers)
{
    Phone phone;

    phone.start();

    User               user;
    usbmux_connection *c = open(phone, user);

    ASSERT_NE(c, nullptr);

    // 20000 bytes: one transfer of 16384, and the rest in the next, with the next packet after it.
    Bytes big(20000);

    for(size_t i = 0; i < big.size(); i++) big[i] = uint8_t('a' + i % 26);

    Bytes p = phone.tcp(62078, c->port, 1, 1, USBMUX_ACK, 512, big);
    Bytes q = phone.tcp(62078, c->port, 20001, 1, USBMUX_ACK, 512, Bytes{'!'});

    Bytes second(p.begin() + 16384, p.end());

    second.insert(second.end(), q.begin(), q.end());
    phone.give(Bytes(p.begin(), p.begin() + 16384));
    EXPECT_TRUE(user.data.empty());
    phone.give(second);
    ASSERT_EQ(user.data.size(), 20001u);
    EXPECT_EQ(user.data.substr(0, 3), "abc");
    EXPECT_EQ(user.data.back(), '!');
    EXPECT_EQ(phone.last_tcp().ack, 20002u);
}

TEST(Usbmux, BadTransferDropped)
{
    Phone phone;

    phone.start();

    User               user;
    usbmux_connection *c = open(phone, user);

    ASSERT_NE(c, nullptr);

    phone.give(Bytes{0, 0, 0, 6, 0, 0, 0, 3, 1, 2, 3});
    phone.give(phone.tcp(62078, c->port, 1, 1, USBMUX_ACK, 512, Bytes{'o', 'k'}));
    EXPECT_EQ(user.data, "ok");
}

TEST(Usbmux, SendWithinTheWindow)
{
    Phone phone;

    phone.start();

    User user;

    // A window of 256 bytes.
    usbmux_connection *c = open(phone, user, 1);

    ASSERT_NE(c, nullptr);

    Bytes data(1000, 'x');

    EXPECT_EQ(usbmux_send(c, data.data(), uint32_t(data.size())), 256);

    Tcp sent = phone.last_tcp();

    EXPECT_EQ(sent.flags, USBMUX_ACK);
    EXPECT_EQ(sent.seq, 1u);
    EXPECT_EQ(sent.data.size(), 256u);
    EXPECT_EQ(usbmux_send(c, data.data(), 10), 0);

    // The iPhone takes it, and opens a window of 128 KiB: writable.
    phone.give(phone.tcp(62078, c->port, 1, 257, USBMUX_ACK, 512));
    EXPECT_EQ(user.writable, 1);

    // 40000 bytes go in packets of at most USBMUX_PAYLOAD.
    Bytes  more(40000, 'y');
    size_t before = phone.sent.size();

    EXPECT_EQ(usbmux_send(c, more.data(), uint32_t(more.size())), 40000);
    EXPECT_EQ(phone.sent.size() - before, (40000 + USBMUX_PAYLOAD - 1) / USBMUX_PAYLOAD);
    EXPECT_EQ(phone.sent[before].size(), size_t(USBMUX_MTU));
    EXPECT_EQ(c->tx_seq, 1u + 256u + 40000u);
}

TEST(Usbmux, Close)
{
    Phone phone;

    phone.start();

    User               user;
    usbmux_connection *c = open(phone, user);

    ASSERT_NE(c, nullptr);

    uint16_t port = c->port;

    usbmux_close(c);
    EXPECT_EQ(phone.last_tcp().flags, USBMUX_RST);
    EXPECT_EQ(c->state, USBMUX_FREE);

    // A packet for it now gets RST, acknowledging its number.
    phone.give(phone.tcp(62078, port, 77, 1, USBMUX_ACK, 512, Bytes{1}));

    Tcp rst = phone.last_tcp();

    EXPECT_EQ(rst.flags, USBMUX_RST);
    EXPECT_EQ(rst.ack, 77u);
    EXPECT_EQ(user.data, "");
}

TEST(Usbmux, EndedByTheIPhone)
{
    Phone phone;

    phone.start();

    User               user;
    usbmux_connection *c = open(phone, user);

    ASSERT_NE(c, nullptr);

    phone.give(phone.tcp(62078, c->port, 1, 1, USBMUX_FIN | USBMUX_ACK, 512));
    EXPECT_EQ(user.closed, 1);
    EXPECT_EQ(c->state, USBMUX_FREE);
    EXPECT_EQ(phone.last_tcp().flags, USBMUX_RST);
}

TEST(Usbmux, SendFails)
{
    Phone phone;

    phone.start();

    User               user;
    usbmux_connection *c = open(phone, user);

    ASSERT_NE(c, nullptr);

    phone.fail = true;
    EXPECT_EQ(usbmux_send(c, reinterpret_cast<const uint8_t *>("x"), 1), -1);
    EXPECT_EQ(phone.mux->state, USBMUX_FAILED);
}
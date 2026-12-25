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
 * @file dsi_tests.cpp
 * @brief Tests of DSI's session: its messages as they go out, and what the server sends of its own while a reply is
 * awaited.
 */

#include <gtest/gtest.h>

#include "fake_transport.h"

namespace
{
struct Dsi : ::testing::Test
{
    FakeTransport fake;
    uint8_t       buffer[256];
    dsi_session   session;

    void SetUp() override { dsi_init(&session, &fake.transport, buffer, sizeof(buffer), 0x1234); }

    static std::vector<uint8_t> Header(uint8_t flags, uint8_t command, uint16_t id, uint32_t code, uint32_t length)
    {
        uint8_t header[DSI_HEADER_SIZE];

        dsi_put_header(header, flags, command, id, code, length);
        return std::vector<uint8_t>(header, header + sizeof(header));
    }
};
}  // namespace

// DSIOpenSession offers the attention quantum and reads the server's request quantum and replay cache.
TEST_F(Dsi, OpenSessionReadsTheServersOptions)
{
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_OPEN_SESSION, 0x1234, 0,
                     {0x00, 4, 0x00, 0x10, 0x00, 0x00, 0x02, 4, 0x00, 0x00, 0x00, 0x80});

    ASSERT_EQ(DSI_OK, dsi_open_session(&session, 1024));

    std::vector<uint8_t> expected = Header(DSI_FLAG_REQUEST, DSI_OPEN_SESSION, 0x1234, 0, 6);

    expected.insert(expected.end(), {0x01, 4, 0x00, 0x00, 0x04, 0x00});
    EXPECT_EQ(expected, fake.sent);
    EXPECT_EQ(0x100000u, session.server_quantum);
    EXPECT_EQ(128u, session.replay_cache);
    EXPECT_EQ(0x1235, session.id);
}

// Tickles pass, an attention is acknowledged and kept, a reply to another request is dropped.
TEST_F(Dsi, CommandTakesTheServersOwnMessages)
{
    fake.GiveMessage(DSI_FLAG_REQUEST, DSI_TICKLE, 7, 0, {});
    fake.GiveMessage(DSI_FLAG_REQUEST, DSI_ATTENTION, 8, 0, {0x20, 0x00});
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0x1000, 0, {1, 2, 3});
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0x1234, (uint32_t)-5019, {9, 8});

    const uint8_t request[2] = {20, 0};

    ASSERT_EQ(DSI_OK, dsi_command(&session, request, sizeof(request)));
    EXPECT_EQ(-5019, session.error);
    ASSERT_EQ(2u, session.length);
    EXPECT_EQ(9, buffer[0]);
    EXPECT_EQ(1u, session.attentions);
    EXPECT_EQ(0x2000, session.attention);

    std::vector<uint8_t> expected = Header(DSI_FLAG_REQUEST, DSI_COMMAND, 0x1234, 0, 2);

    expected.insert(expected.end(), {20, 0});

    std::vector<uint8_t> ack = Header(DSI_FLAG_REPLY, DSI_ATTENTION, 8, 0, 0);

    expected.insert(expected.end(), ack.begin(), ack.end());
    EXPECT_EQ(expected, fake.sent);
    EXPECT_EQ(fake.incoming.size(), fake.read);
}

// The server's DSICloseSession ends the session.
TEST_F(Dsi, ServerClosesTheSession)
{
    fake.GiveMessage(DSI_FLAG_REQUEST, DSI_CLOSE_SESSION, 3, 0, {});

    const uint8_t request[2] = {20, 0};

    EXPECT_EQ(DSI_E_CLOSED, dsi_command(&session, request, sizeof(request)));
    EXPECT_TRUE(session.closed);
    EXPECT_EQ(DSI_E_TRANSPORT, dsi_command(&session, request, sizeof(request)));
}

// A reply larger than the buffer is read through and refused; the session goes on.
TEST_F(Dsi, ReplyTooLargeIsDrained)
{
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0x1234, 0, std::vector<uint8_t>(600, 0xAA));
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0x1235, 0, {});

    const uint8_t request[2] = {20, 0};

    EXPECT_EQ(DSI_E_TOO_LARGE, dsi_command(&session, request, sizeof(request)));
    EXPECT_FALSE(session.closed);
    EXPECT_EQ(DSI_OK, dsi_command(&session, request, sizeof(request)));
    EXPECT_EQ(fake.incoming.size(), fake.read);
}

// DSIWrite's offset is the request's length; a write past the quantum is not sent.
TEST_F(Dsi, WriteCarriesTheRequestsLength)
{
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_WRITE, 0x1234, 0, {0, 0, 0, 4});

    const uint8_t request[4] = {33, 0, 0, 1}, data[4] = {'d', 'a', 't', 'a'};

    ASSERT_EQ(DSI_OK, dsi_write(&session, request, sizeof(request), data, sizeof(data)));

    std::vector<uint8_t> expected = Header(DSI_FLAG_REQUEST, DSI_WRITE, 0x1234, 4, 8);

    expected.insert(expected.end(), {33, 0, 0, 1, 'd', 'a', 't', 'a'});
    EXPECT_EQ(expected, fake.sent);
    // The header and the request in one send, as Mac OS 9's File Sharing needs them; the data after them.
    EXPECT_EQ((std::vector<size_t>{DSI_HEADER_SIZE + 4, 4}), fake.sends);

    std::vector<uint8_t> big(DSI_DEFAULT_QUANTUM);

    fake.sent.clear();
    EXPECT_EQ(DSI_E_TOO_LARGE, dsi_write(&session, request, sizeof(request), big.data(), big.size()));
    EXPECT_TRUE(fake.sent.empty());
}

// DSITickle and DSICloseSession wait for nothing.
TEST_F(Dsi, TickleAndCloseSendHeadersOnly)
{
    EXPECT_EQ(DSI_OK, dsi_tickle(&session));
    EXPECT_EQ(DSI_OK, dsi_close_session(&session));

    std::vector<uint8_t> expected = Header(DSI_FLAG_REQUEST, DSI_TICKLE, 0x1234, 0, 0);
    std::vector<uint8_t> close    = Header(DSI_FLAG_REQUEST, DSI_CLOSE_SESSION, 0x1235, 0, 0);

    expected.insert(expected.end(), close.begin(), close.end());
    EXPECT_EQ(expected, fake.sent);
    EXPECT_TRUE(session.closed);
}
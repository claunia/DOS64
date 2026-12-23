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
 * @file port_tests.cpp
 * @brief Unit tests for BTCOM.SYS's ports, from its own port.c: buffering, XON/XOFF, RTS and DTR handshakes as MSC
 * signals, CTS and DSR from the device's, credits, settings and status, and when connections are made and let go.
 */

#include <gtest/gtest.h>
#include <cstring>
#include <memory>
#include <vector>

#include "port.h"
#include "spp.h"

namespace
{

/** A port, too big for the stack of a test. */
std::unique_ptr<btcom_port> make_port()
{
    auto port = std::make_unique<btcom_port>();

    btcom_port_init(port.get());

    return port;
}

/** Settings @p port has, changed by @p change, set; whether RPN's values changed. */
template <typename F>
bool set(btcom_port *port, F change, int *result = nullptr)
{
    dos64_port_settings s;
    bool                changed = false;

    btcom_port_get(port, &s);
    change(s);

    int r = btcom_port_set(port, &s, &changed);

    if(result) *result = r;

    return changed;
}

const uint8_t all_on = SPP_V24_EA | SPP_V24_RTC | SPP_V24_RTR | SPP_V24_DV;

TEST(BtcomPort, StartsAsA16550Does)
{
    auto                port = make_port();
    dos64_port_settings s;

    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.present, 1);
    EXPECT_EQ(s.baud, 9600u);
    EXPECT_EQ(s.data_bits, 8);
    EXPECT_EQ(s.stop_halves, 2);
    EXPECT_EQ(s.parity, DOS64_PARITY_NONE);
    EXPECT_EQ(s.status, BTCOM_LSR_THRE | BTCOM_LSR_TEMT);
    EXPECT_EQ(s.modem_status, 0);

    uint8_t v24;

    ASSERT_TRUE(btcom_port_signals(port.get(), &v24));
    EXPECT_EQ(v24, all_on);
    EXPECT_FALSE(btcom_port_signals(port.get(), &v24));
}

TEST(BtcomPort, BytesBothWays)
{
    auto    port = make_port();
    uint8_t buffer[16];

    EXPECT_EQ(btcom_port_received(port.get(), (const uint8_t *)"hello", 5), 5u);

    dos64_port_settings s;

    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.unread, 5);
    EXPECT_TRUE(s.status & BTCOM_LSR_DATA);
    EXPECT_EQ(btcom_port_read(port.get(), buffer, 3), 3u);
    EXPECT_EQ(btcom_port_read(port.get(), buffer + 3, sizeof(buffer)), 2u);
    EXPECT_EQ(0, memcmp(buffer, "hello", 5));

    EXPECT_EQ(btcom_port_write(port.get(), (const uint8_t *)"abcdef", 6), 6u);
    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.unsent, 6);
    EXPECT_FALSE(s.status & BTCOM_LSR_THRE);
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 4), 4u);
    EXPECT_EQ(btcom_port_next(port.get(), buffer + 4, 4), 2u);
    EXPECT_EQ(0, memcmp(buffer, "abcdef", 6));
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 4), 0u);
}

TEST(BtcomPort, FullRings)
{
    auto                 port = make_port();
    std::vector<uint8_t> big(BTCOM_RECEIVE_SIZE + 10, 'x');

    EXPECT_EQ(btcom_port_received(port.get(), big.data(), big.size()), (size_t)BTCOM_RECEIVE_SIZE);
    EXPECT_EQ(btcom_port_write(port.get(), big.data(), big.size()), (size_t)BTCOM_SEND_SIZE);

    dos64_port_settings s;

    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.errors[DOS64_PORT_ERROR_LOST], 10u);
}

TEST(BtcomPort, XonXoff)
{
    auto    port = make_port();
    uint8_t buffer[8];

    set(port.get(), [](dos64_port_settings &s) { s.flow = DOS64_FLOW_XON; });
    btcom_port_write(port.get(), (const uint8_t *)"ab", 2);

    // The device's XOFF stops output and is not data; its XON lets it go on.
    const uint8_t xoff = 0x13, xon = 0x11;

    EXPECT_EQ(btcom_port_received(port.get(), &xoff, 1), 0u);
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 8), 0u);
    EXPECT_EQ(btcom_port_received(port.get(), &xon, 1), 0u);
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 8), 2u);

    // Nearly full, the port sends XOFF ahead of anything, then XON once it is read down.
    std::vector<uint8_t> data(BTCOM_RECEIVE_SIZE / 4 * 3 + 1, 'y');
    std::vector<uint8_t> sink(BTCOM_RECEIVE_SIZE);

    btcom_port_received(port.get(), data.data(), data.size());
    btcom_port_write(port.get(), (const uint8_t *)"c", 1);
    ASSERT_EQ(btcom_port_next(port.get(), buffer, 8), 2u);
    EXPECT_EQ(buffer[0], xoff);
    EXPECT_EQ(buffer[1], 'c');
    btcom_port_read(port.get(), sink.data(), data.size() - BTCOM_RECEIVE_SIZE / 4);
    ASSERT_EQ(btcom_port_next(port.get(), buffer, 8), 1u);
    EXPECT_EQ(buffer[0], xon);
}

TEST(BtcomPort, RtsHandshakeIsRtr)
{
    auto    port = make_port();
    uint8_t v24;

    set(port.get(), [](dos64_port_settings &s) { s.rts = DOS64_SIGNAL_HANDSHAKE; });
    ASSERT_TRUE(btcom_port_signals(port.get(), &v24));
    EXPECT_EQ(v24, all_on);

    std::vector<uint8_t> data(BTCOM_RECEIVE_SIZE / 4 * 3 + 1, 'y');
    std::vector<uint8_t> sink(BTCOM_RECEIVE_SIZE);

    btcom_port_received(port.get(), data.data(), data.size());
    ASSERT_TRUE(btcom_port_signals(port.get(), &v24));
    EXPECT_EQ(v24, SPP_V24_EA | SPP_V24_RTC | SPP_V24_DV);
    btcom_port_read(port.get(), sink.data(), data.size() - BTCOM_RECEIVE_SIZE / 4);
    ASSERT_TRUE(btcom_port_signals(port.get(), &v24));
    EXPECT_EQ(v24, all_on);

    // DTR off: RTC and DV go.
    set(port.get(), [](dos64_port_settings &s) { s.dtr = DOS64_SIGNAL_OFF; });
    ASSERT_TRUE(btcom_port_signals(port.get(), &v24));
    EXPECT_EQ(v24, SPP_V24_EA | SPP_V24_RTR);
}

TEST(BtcomPort, CtsAndDsrFromTheDevice)
{
    auto    port = make_port();
    uint8_t buffer[8];

    set(port.get(), [](dos64_port_settings &s) { s.flow = DOS64_FLOW_OCTS | DOS64_FLOW_ODSR | DOS64_FLOW_IDSR; });
    btcom_port_write(port.get(), (const uint8_t *)"z", 1);
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 8), 0u);

    // IDSR: nothing is taken while DSR is off.
    EXPECT_EQ(btcom_port_received(port.get(), (const uint8_t *)"q", 1), 0u);

    btcom_port_remote(port.get(), SPP_V24_EA | SPP_V24_RTR, 0);
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 8), 0u);  // DSR still off.
    btcom_port_remote(port.get(), SPP_V24_EA | SPP_V24_RTR | SPP_V24_RTC, 0);
    EXPECT_EQ(btcom_port_next(port.get(), buffer, 8), 1u);
    EXPECT_EQ(btcom_port_received(port.get(), (const uint8_t *)"q", 1), 1u);

    dos64_port_settings s;

    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.modem_status, SPP_MSR_CTS | SPP_MSR_DSR | SPP_MSR_DCTS | SPP_MSR_DDSR);
    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.modem_status, SPP_MSR_CTS | SPP_MSR_DSR);  // The marks are read once.
}

TEST(BtcomPort, Credits)
{
    auto port = make_port();

    EXPECT_EQ(btcom_port_credits(port.get(), 127, 0), (unsigned)(BTCOM_RECEIVE_SIZE / 127));
    EXPECT_EQ(btcom_port_credits(port.get(), 127, 30), 2u);
    EXPECT_EQ(btcom_port_credits(port.get(), 127, 40), 0u);
    EXPECT_EQ(btcom_port_credits(port.get(), 0, 0), 0u);

    std::vector<uint8_t> data(BTCOM_RECEIVE_SIZE - 100, 'y');

    btcom_port_received(port.get(), data.data(), data.size());
    EXPECT_EQ(btcom_port_credits(port.get(), 127, 0), 0u);
    EXPECT_EQ(btcom_port_credits(port.get(), 50, 0), 2u);
}

TEST(BtcomPort, SettingsAndTheirRpn)
{
    auto port = make_port();
    int  result;

    EXPECT_TRUE(set(port.get(), [](dos64_port_settings &s) { s.baud = 230400; }, &result));
    EXPECT_EQ(result, 0);
    EXPECT_FALSE(set(port.get(), [](dos64_port_settings &s) { s.timeout = 30; }, &result));
    EXPECT_FALSE(set(port.get(), [](dos64_port_settings &s) { s.flow = DOS64_FLOW_IDSR; }, &result));
    EXPECT_TRUE(set(port.get(), [](dos64_port_settings &s) { s.flow |= DOS64_FLOW_XON; }, &result));

    // A speed that rounds to the same code changes nothing the device is told.
    EXPECT_TRUE(set(port.get(), [](dos64_port_settings &s) { s.baud = 2400; }, &result));
    EXPECT_FALSE(set(port.get(), [](dos64_port_settings &s) { s.baud = 1200; }, &result));

    dos64_port_settings s;

    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.baud, 1200u);
    EXPECT_EQ(s.timeout, 30);

    for(auto bad :
        std::vector<void (*)(dos64_port_settings &)>{
            [](dos64_port_settings &s) { s.baud = 300000; }, [](dos64_port_settings &s) { s.baud = 49; },
            [](dos64_port_settings &s) { s.stop_halves = 3; }, [](dos64_port_settings &s) { s.data_bits = 9; },
            [](dos64_port_settings &s) { s.rts = 3; }, [](dos64_port_settings &s) { s.flow = 0x10; },
            [](dos64_port_settings &s) { s.timeout = 3601; }, [](dos64_port_settings &s) { s.retry = 5; }})
    {
        set(port.get(), bad, &result);
        EXPECT_EQ(result, -DOS64_E_INVALID_PARAMETER);
    }

    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.baud, 1200u);
}

TEST(BtcomPort, BreaksAndLoss)
{
    auto                port = make_port();
    dos64_port_settings s;
    uint8_t             v24;

    btcom_port_remote(port.get(), all_on, 400);
    btcom_port_get(port.get(), &s);
    EXPECT_TRUE(s.status & BTCOM_LSR_BREAK);
    EXPECT_EQ(s.errors[DOS64_PORT_ERROR_BREAK], 1u);
    btcom_port_get(port.get(), &s);
    EXPECT_FALSE(s.status & BTCOM_LSR_BREAK);

    btcom_port_signals(port.get(), &v24);
    btcom_port_write(port.get(), (const uint8_t *)"lost", 4);
    btcom_port_received(port.get(), (const uint8_t *)"kept", 4);
    btcom_port_lost(port.get());
    btcom_port_get(port.get(), &s);
    EXPECT_EQ(s.unsent, 0);
    EXPECT_EQ(s.unread, 4);
    EXPECT_EQ(s.modem_status, SPP_MSR_DCTS | SPP_MSR_DDSR | SPP_MSR_DDCD);
    EXPECT_TRUE(btcom_port_signals(port.get(), &v24));  // Sent again on the next connection.
}

TEST(BtcomLink, ConnectedByUseUntilOpensAreTold)
{
    btcom_link link;
    btcom_use  use;

    btcom_link_init(&link, false, 10000);
    EXPECT_EQ(btcom_link_use(&link, 100, &use), BTCOM_DO_CONNECT);
    EXPECT_EQ(use, BTCOM_USE_WAIT);
    EXPECT_EQ(btcom_link_use(&link, 200, &use), BTCOM_DO_NOTHING);
    EXPECT_EQ(use, BTCOM_USE_WAIT);
    EXPECT_EQ(btcom_link_connected(&link, true, 1000), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_use(&link, 1000, &use), BTCOM_DO_NOTHING);
    EXPECT_EQ(use, BTCOM_USE_GO);

    // Polled for input, it stays; unused for its idle time, it goes once what was written has gone.
    btcom_link_poll(&link, 5000);
    EXPECT_EQ(btcom_link_tick(&link, 14000, 0), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_tick(&link, 15000, 10), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_tick(&link, 15000, 0), BTCOM_DO_DISCONNECT);
    EXPECT_EQ(link.state, BTCOM_LEAVING);

    // Used while it goes: called again once it has gone.
    EXPECT_EQ(btcom_link_use(&link, 15100, &use), BTCOM_DO_NOTHING);
    EXPECT_EQ(use, BTCOM_USE_WAIT);
    EXPECT_EQ(btcom_link_lost(&link, 15200), BTCOM_DO_CONNECT);
    EXPECT_EQ(link.state, BTCOM_CONNECTING);
}

TEST(BtcomLink, WhatWasWrittenGoesFirst)
{
    btcom_link link;
    btcom_use  use;

    btcom_link_init(&link, false, 1000);
    btcom_link_use(&link, 0, &use);
    btcom_link_connected(&link, true, 0);
    EXPECT_EQ(btcom_link_tick(&link, 1000 + BTCOM_DRAIN_MS - 1, 5), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_tick(&link, 1000 + BTCOM_DRAIN_MS, 5), BTCOM_DO_DISCONNECT);
}

TEST(BtcomLink, FailedConnectionsFailForAMoment)
{
    btcom_link link;
    btcom_use  use;

    btcom_link_init(&link, false, 10000);
    btcom_link_use(&link, 0, &use);
    btcom_link_connected(&link, false, 500);
    EXPECT_EQ(btcom_link_use(&link, 500 + BTCOM_RETRY_MS - 1, &use), BTCOM_DO_NOTHING);
    EXPECT_EQ(use, BTCOM_USE_FAIL);
    EXPECT_EQ(btcom_link_use(&link, 500 + BTCOM_RETRY_MS, &use), BTCOM_DO_CONNECT);
    EXPECT_EQ(use, BTCOM_USE_WAIT);

    // Lost while in use: the next use calls again.
    btcom_link_connected(&link, true, 3000);
    EXPECT_EQ(btcom_link_lost(&link, 4000), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_use(&link, 4100, &use), BTCOM_DO_CONNECT);
}

TEST(BtcomLink, OpenAndClose)
{
    btcom_link link;
    btcom_use  use;

    btcom_link_init(&link, false, 2000);
    EXPECT_EQ(btcom_link_open(&link, 0), BTCOM_DO_CONNECT);
    EXPECT_EQ(btcom_link_open(&link, 10), BTCOM_DO_NOTHING);
    btcom_link_connected(&link, true, 100);
    EXPECT_EQ(link.state, BTCOM_OPEN);
    btcom_link_close(&link, 200);
    EXPECT_EQ(link.state, BTCOM_OPEN);  // A handle is left.

    // Once told of opens, an open port is never let go for being unused.
    EXPECT_EQ(btcom_link_tick(&link, 100000, 0), BTCOM_DO_NOTHING);
    btcom_link_close(&link, 100000);
    EXPECT_EQ(link.state, BTCOM_CLOSING);
    EXPECT_EQ(btcom_link_tick(&link, 101999, 0), BTCOM_DO_NOTHING);

    // Opened again in its idle time: it stays.
    EXPECT_EQ(btcom_link_open(&link, 101000), BTCOM_DO_NOTHING);
    EXPECT_EQ(link.state, BTCOM_OPEN);
    btcom_link_close(&link, 102000);
    EXPECT_EQ(btcom_link_tick(&link, 104000, 0), BTCOM_DO_DISCONNECT);
    EXPECT_EQ(btcom_link_lost(&link, 104100), BTCOM_DO_NOTHING);
    EXPECT_EQ(link.state, BTCOM_IDLE);

    // Closed while it was being made: let go after its idle time.
    EXPECT_EQ(btcom_link_open(&link, 200000), BTCOM_DO_CONNECT);
    btcom_link_close(&link, 200100);
    btcom_link_connected(&link, true, 201000);
    EXPECT_EQ(link.state, BTCOM_CLOSING);
    EXPECT_EQ(btcom_link_tick(&link, 203000, 0), BTCOM_DO_DISCONNECT);

    // Opened while it goes: called again once it has gone.
    EXPECT_EQ(btcom_link_open(&link, 203100), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_lost(&link, 203200), BTCOM_DO_CONNECT);
    (void)use;
}

TEST(BtcomLink, Server)
{
    btcom_link link;
    btcom_use  use;

    btcom_link_init(&link, true, 2000);
    EXPECT_EQ(btcom_link_open(&link, 0), BTCOM_DO_NOTHING);
    EXPECT_EQ(btcom_link_use(&link, 0, &use), BTCOM_DO_NOTHING);
    EXPECT_EQ(use, BTCOM_USE_WAIT);
    EXPECT_TRUE(btcom_link_incoming(&link));
    EXPECT_FALSE(btcom_link_incoming(&link));  // One device at a time.
    btcom_link_use(&link, 10, &use);
    EXPECT_EQ(use, BTCOM_USE_GO);
    btcom_link_close(&link, 20);
    EXPECT_EQ(btcom_link_tick(&link, 1000000, 0), BTCOM_DO_NOTHING);  // The device lets go, not DOS64.
    EXPECT_EQ(btcom_link_lost(&link, 1000001), BTCOM_DO_NOTHING);
    EXPECT_TRUE(btcom_link_incoming(&link));

    btcom_link client;

    btcom_link_init(&client, false, 2000);
    EXPECT_FALSE(btcom_link_incoming(&client));
}

}  // namespace
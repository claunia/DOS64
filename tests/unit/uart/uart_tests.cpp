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
 * @file uart_tests.cpp
 * @brief Unit tests for the serial port driver's ring buffers, line settings and flow control.
 */

#include <gtest/gtest.h>

#include "uart/uart.h"

TEST(UartRing, KeepsOrderAndWrapsAround)
{
    uint8_t   storage[8];
    uart_ring ring;

    uart_ring_init(&ring, storage, sizeof(storage));
    EXPECT_EQ(uart_ring_get(&ring), -1);

    for(int round = 0; round < 5; round++)
    {
        for(int i = 0; i < 5; i++) EXPECT_TRUE(uart_ring_put(&ring, (uint8_t)(round * 10 + i)));

        EXPECT_EQ(uart_ring_count(&ring), 5u);
        EXPECT_EQ(uart_ring_room(&ring), 3u);

        for(int i = 0; i < 5; i++) EXPECT_EQ(uart_ring_get(&ring), round * 10 + i);
    }

    EXPECT_EQ(uart_ring_get(&ring), -1);
}

TEST(UartRing, RefusesBytesWhenFull)
{
    uint8_t   storage[4];
    uart_ring ring;

    uart_ring_init(&ring, storage, sizeof(storage));

    for(int i = 0; i < 4; i++) EXPECT_TRUE(uart_ring_put(&ring, (uint8_t)i));

    EXPECT_FALSE(uart_ring_put(&ring, 9));
    EXPECT_EQ(uart_ring_get(&ring), 0);
    EXPECT_TRUE(uart_ring_put(&ring, 9));
    uart_ring_clear(&ring);
    EXPECT_EQ(uart_ring_count(&ring), 0u);
    EXPECT_EQ(uart_ring_get(&ring), -1);
}

TEST(UartRing, CountsAcrossTheCounterWrap)
{
    uint8_t   storage[4];
    uart_ring ring;

    uart_ring_init(&ring, storage, sizeof(storage));
    ring.head = ring.tail = 0xFFFFFFFEu;

    for(int i = 0; i < 4; i++) EXPECT_TRUE(uart_ring_put(&ring, (uint8_t)(0xA0 + i)));

    EXPECT_EQ(uart_ring_count(&ring), 4u);

    for(int i = 0; i < 4; i++) EXPECT_EQ(uart_ring_get(&ring), 0xA0 + i);
}

TEST(UartLine, EncodesSpeedAndFraming)
{
    uart_line line = {9600, 8, 2, UART_PARITY_NONE};
    uint16_t  divisor;
    uint8_t   lcr;

    ASSERT_TRUE(uart_line_encode(&line, &divisor, &lcr));
    EXPECT_EQ(divisor, 12);
    EXPECT_EQ(lcr, 0x03);

    line = {115200, 7, 4, UART_PARITY_EVEN};
    ASSERT_TRUE(uart_line_encode(&line, &divisor, &lcr));
    EXPECT_EQ(divisor, 1);
    EXPECT_EQ(lcr, 0x02 | 0x04 | 0x18);

    line = {50, 5, 3, UART_PARITY_SPACE};
    ASSERT_TRUE(uart_line_encode(&line, &divisor, &lcr));
    EXPECT_EQ(divisor, 2304);
    EXPECT_EQ(lcr, 0x00 | 0x04 | 0x38);

    line = {110, 8, 2, UART_PARITY_ODD};
    ASSERT_TRUE(uart_line_encode(&line, &divisor, &lcr));
    EXPECT_EQ(divisor, 1047);
    EXPECT_EQ(lcr, 0x03 | 0x08);
}

TEST(UartLine, RefusesWhatTheUartCannotDo)
{
    uart_line bad[] = {
        {    49, 8, 2, UART_PARITY_NONE},
        {230400, 8, 2, UART_PARITY_NONE},
        {  9600, 4, 2, UART_PARITY_NONE},
        {  9600, 9, 2, UART_PARITY_NONE},
        {  9600, 8, 3, UART_PARITY_NONE},
        {  9600, 5, 4, UART_PARITY_NONE},
        {  9600, 8, 2,                5},
    };
    uint16_t divisor = 77;
    uint8_t  lcr     = 0x55;

    for(const uart_line &line : bad)
    {
        EXPECT_FALSE(uart_line_encode(&line, &divisor, &lcr));
        EXPECT_EQ(divisor, 77);
        EXPECT_EQ(lcr, 0x55);
    }
}

TEST(UartLine, DecodesWhatItEncodes)
{
    for(uint8_t data = 5; data <= 8; data++)
        for(uint8_t stop = 2; stop <= 4; stop++)
            for(uint8_t parity = 0; parity <= UART_PARITY_SPACE; parity++)
            {
                uart_line line = {2400, data, stop, parity};
                uint16_t  divisor;
                uint8_t   lcr;

                if(!uart_line_encode(&line, &divisor, &lcr)) continue;

                uart_line back = {0, 0, 0, 0};

                uart_line_decode(lcr, &back);
                EXPECT_EQ(back.data_bits, data);
                EXPECT_EQ(back.stop_halves, stop);
                EXPECT_EQ(back.parity, parity);
                EXPECT_EQ(back.baud, 0u);
            }
}

static uart_flow flow_of(uint8_t flags, uint8_t rts, uint8_t dtr)
{
    uart_flow flow = {};

    uart_flow_configure(&flow, flags, rts, dtr);

    return flow;
}

TEST(UartFlow, WithoutFlowControlEverythingIsData)
{
    uart_flow flow = flow_of(0, UART_SIGNAL_ON, UART_SIGNAL_ON);

    EXPECT_TRUE(uart_flow_receive(&flow, UART_XOFF, 0));
    EXPECT_TRUE(uart_flow_may_send(&flow, 0));
    EXPECT_TRUE(uart_flow_receive(&flow, UART_XON, 0));
    uart_flow_input_level(&flow, 1000, 1024);
    EXPECT_FALSE(flow.input_throttled);
    EXPECT_EQ(uart_flow_next_control(&flow), -1);
    EXPECT_EQ(uart_flow_modem_control(&flow), UART_MCR_DTR | UART_MCR_RTS);
}

TEST(UartFlow, XoffStopsOutputUntilXon)
{
    uart_flow flow = flow_of(UART_FLOW_XON, UART_SIGNAL_ON, UART_SIGNAL_ON);

    EXPECT_TRUE(uart_flow_receive(&flow, 'A', 0));
    EXPECT_FALSE(uart_flow_receive(&flow, UART_XOFF, 0));
    EXPECT_FALSE(uart_flow_may_send(&flow, 0));
    EXPECT_TRUE(uart_flow_receive(&flow, 'B', 0));
    EXPECT_FALSE(uart_flow_receive(&flow, UART_XON, 0));
    EXPECT_TRUE(uart_flow_may_send(&flow, 0));
}

TEST(UartFlow, SendsXoffWhenNearlyFullAndXonWhenDrained)
{
    uart_flow flow = flow_of(UART_FLOW_XON, UART_SIGNAL_ON, UART_SIGNAL_ON);

    uart_flow_input_level(&flow, 768, 1024);
    EXPECT_EQ(uart_flow_next_control(&flow), -1);
    uart_flow_input_level(&flow, 769, 1024);
    EXPECT_EQ(uart_flow_next_control(&flow), UART_XOFF);
    EXPECT_EQ(uart_flow_next_control(&flow), -1);

    // Only once, however full it gets.
    uart_flow_input_level(&flow, 1024, 1024);
    EXPECT_EQ(uart_flow_next_control(&flow), -1);
    uart_flow_input_level(&flow, 257, 1024);
    EXPECT_EQ(uart_flow_next_control(&flow), -1);
    uart_flow_input_level(&flow, 256, 1024);
    EXPECT_EQ(uart_flow_next_control(&flow), UART_XON);

    // XON/XOFF leaves the modem signals alone.
    EXPECT_EQ(uart_flow_modem_control(&flow), UART_MCR_DTR | UART_MCR_RTS);
}

TEST(UartFlow, RtsHandshakeDropsRtsWhenNearlyFull)
{
    uart_flow flow = flow_of(UART_FLOW_OCTS, UART_SIGNAL_HANDSHAKE, UART_SIGNAL_ON);

    EXPECT_EQ(uart_flow_modem_control(&flow), UART_MCR_DTR | UART_MCR_RTS);
    uart_flow_input_level(&flow, 900, 1024);
    EXPECT_EQ(uart_flow_modem_control(&flow), UART_MCR_DTR);
    EXPECT_EQ(uart_flow_next_control(&flow), -1);
    uart_flow_input_level(&flow, 100, 1024);
    EXPECT_EQ(uart_flow_modem_control(&flow), UART_MCR_DTR | UART_MCR_RTS);
}

TEST(UartFlow, DtrHandshakeAndFixedSignals)
{
    uart_flow flow = flow_of(0, UART_SIGNAL_OFF, UART_SIGNAL_HANDSHAKE);

    EXPECT_EQ(uart_flow_modem_control(&flow), UART_MCR_DTR);
    uart_flow_input_level(&flow, 1000, 1024);
    EXPECT_EQ(uart_flow_modem_control(&flow), 0);
}

TEST(UartFlow, OutputWaitsForCtsAndDsr)
{
    uart_flow cts = flow_of(UART_FLOW_OCTS, UART_SIGNAL_ON, UART_SIGNAL_ON);
    uart_flow dsr = flow_of(UART_FLOW_ODSR, UART_SIGNAL_ON, UART_SIGNAL_ON);

    EXPECT_FALSE(uart_flow_may_send(&cts, UART_MSR_DSR));
    EXPECT_TRUE(uart_flow_may_send(&cts, UART_MSR_CTS));
    EXPECT_FALSE(uart_flow_may_send(&dsr, UART_MSR_CTS));
    EXPECT_TRUE(uart_flow_may_send(&dsr, UART_MSR_DSR));
}

TEST(UartFlow, InputNeedsDsrWhenAsked)
{
    uart_flow flow = flow_of(UART_FLOW_IDSR, UART_SIGNAL_ON, UART_SIGNAL_ON);

    EXPECT_FALSE(uart_flow_receive(&flow, 'A', 0));
    EXPECT_TRUE(uart_flow_receive(&flow, 'A', UART_MSR_DSR));
}

TEST(UartFlow, ReconfiguringReleasesTheOtherEnd)
{
    uart_flow flow = flow_of(UART_FLOW_XON, UART_SIGNAL_ON, UART_SIGNAL_ON);

    uart_flow_input_level(&flow, 1000, 1024);
    EXPECT_EQ(uart_flow_next_control(&flow), UART_XOFF);
    EXPECT_FALSE(uart_flow_receive(&flow, UART_XOFF, 0));
    uart_flow_configure(&flow, 0, UART_SIGNAL_ON, UART_SIGNAL_ON);
    EXPECT_EQ(uart_flow_next_control(&flow), UART_XON);
    EXPECT_FALSE(flow.input_throttled);
    EXPECT_TRUE(uart_flow_may_send(&flow, 0));
}
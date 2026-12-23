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
 * @file spp_tests.cpp
 * @brief Unit tests for BTCOM.SYS's Serial Port Profile, from its own spp.c: line settings as RPN both ways, modem
 * lines as MSC, breaks, and the Serial Port record built and found.
 */

#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <vector>

#include "spp.h"

namespace
{

dos64_port_settings line(uint32_t baud, uint8_t data, uint8_t parity, uint8_t stop_halves)
{
    dos64_port_settings s{};

    s.present     = 1;
    s.baud        = baud;
    s.data_bits   = data;
    s.parity      = parity;
    s.stop_halves = stop_halves;
    s.rts         = DOS64_SIGNAL_ON;
    s.dtr         = DOS64_SIGNAL_ON;

    return s;
}

TEST(SppRpn, BaudCodes)
{
    EXPECT_EQ(spp_rpn_baud_code(9600), SPP_RPN_9600);
    EXPECT_EQ(spp_rpn_baud_code(115200), SPP_RPN_115200);
    EXPECT_EQ(spp_rpn_baud_code(230400), SPP_RPN_230400);
    EXPECT_EQ(spp_rpn_baud_code(300), SPP_RPN_2400);
    EXPECT_EQ(spp_rpn_baud_code(3000), SPP_RPN_2400);
    EXPECT_EQ(spp_rpn_baud_code(3600), SPP_RPN_4800);  // Halfway: the faster.
    EXPECT_EQ(spp_rpn_baud_code(14400), SPP_RPN_19200);
    EXPECT_EQ(spp_rpn_baud_code(1000000), SPP_RPN_230400);
    EXPECT_EQ(spp_rpn_baud(SPP_RPN_7200), 7200u);
    EXPECT_EQ(spp_rpn_baud(9), 0u);
}

TEST(SppRpn, FromSettingsEncoded)
{
    dos64_port_settings s = line(9600, 7, DOS64_PARITY_EVEN, 2);
    spp_rpn             rpn;
    uint8_t             values[SPP_RPN_VALUES];

    s.flow = DOS64_FLOW_XON | DOS64_FLOW_OCTS;
    s.rts  = DOS64_SIGNAL_HANDSHAKE;
    spp_rpn_from_settings(&s, &rpn);
    spp_rpn_encode(&rpn, values);

    const uint8_t expected[] = {0x03, 0x1A, 0x0F, 0x11, 0x13, 0x7F, 0x3F};

    EXPECT_EQ(0, memcmp(values, expected, sizeof(expected)));

    s      = line(115200, 8, DOS64_PARITY_NONE, 4);
    s.dtr  = DOS64_SIGNAL_HANDSHAKE;
    s.flow = DOS64_FLOW_ODSR | DOS64_FLOW_IDSR;
    spp_rpn_from_settings(&s, &rpn);
    spp_rpn_encode(&rpn, values);

    const uint8_t second[] = {0x07, 0x07, 0x30, 0x11, 0x13, 0x7F, 0x3F};

    EXPECT_EQ(0, memcmp(values, second, sizeof(second)));
}

TEST(SppRpn, DecodeRoundTrip)
{
    const uint8_t values[] = {0x08, 0x2C, 0x05, 0x11, 0x13, 0x03, 0x01};
    spp_rpn       rpn;
    uint8_t       again[SPP_RPN_VALUES];

    EXPECT_FALSE(spp_rpn_decode(values, 6, &rpn));
    ASSERT_TRUE(spp_rpn_decode(values, sizeof(values), &rpn));
    EXPECT_EQ(rpn.baud, SPP_RPN_230400);
    EXPECT_EQ(rpn.data_bits, 5);
    EXPECT_TRUE(rpn.stop_15);
    EXPECT_TRUE(rpn.parity);
    EXPECT_EQ(rpn.parity_type, SPP_RPN_PARITY_MARK);
    EXPECT_EQ(rpn.flow, SPP_RPN_FLOW_XON_INPUT | SPP_RPN_FLOW_RTR_INPUT);
    EXPECT_EQ(rpn.mask, SPP_RPN_MASK_BAUD | SPP_RPN_MASK_DATA_BITS | 0x0100);
    spp_rpn_encode(&rpn, again);
    EXPECT_EQ(0, memcmp(values, again, sizeof(values)));
}

TEST(SppRpn, ToSettingsOnlyWhatTheMaskHas)
{
    dos64_port_settings s = line(9600, 8, DOS64_PARITY_NONE, 2);
    spp_rpn             rpn{};

    s.rts       = DOS64_SIGNAL_HANDSHAKE;
    s.timeout   = 5;
    rpn.baud    = SPP_RPN_230400;
    rpn.stop_15 = true;
    rpn.mask    = SPP_RPN_MASK_BAUD;
    spp_rpn_to_settings(&rpn, &s);
    EXPECT_EQ(s.baud, 230400u);
    EXPECT_EQ(s.stop_halves, 2);
    EXPECT_EQ(s.rts, DOS64_SIGNAL_HANDSHAKE);
    EXPECT_EQ(s.timeout, 5);

    // One and a half stop bits: with five data bits, two with more.
    rpn.mask      = SPP_RPN_MASK_STOP_BITS | SPP_RPN_MASK_DATA_BITS;
    rpn.data_bits = 5;
    spp_rpn_to_settings(&rpn, &s);
    EXPECT_EQ(s.data_bits, 5);
    EXPECT_EQ(s.stop_halves, 3);
    rpn.data_bits = 8;
    spp_rpn_to_settings(&rpn, &s);
    EXPECT_EQ(s.stop_halves, 4);

    // The parity's type alone changes a parity already on; RTR's input off turns RTS's handshake into on.
    s.parity        = DOS64_PARITY_ODD;
    rpn.parity_type = SPP_RPN_PARITY_SPACE;
    rpn.flow        = SPP_RPN_FLOW_XON_OUTPUT;
    rpn.mask        = SPP_RPN_MASK_PARITY_TYPE | (uint16_t)(SPP_RPN_FLOW_RTR_INPUT | SPP_RPN_FLOW_XON_OUTPUT) << 8;
    spp_rpn_to_settings(&rpn, &s);
    EXPECT_EQ(s.parity, DOS64_PARITY_SPACE);
    EXPECT_EQ(s.rts, DOS64_SIGNAL_ON);
    EXPECT_EQ(s.flow, DOS64_FLOW_XON);

    rpn.parity = false;
    rpn.mask   = SPP_RPN_MASK_PARITY | (uint16_t)(SPP_RPN_FLOW_XON_INPUT | SPP_RPN_FLOW_XON_OUTPUT) << 8;
    rpn.flow   = 0;
    spp_rpn_to_settings(&rpn, &s);
    EXPECT_EQ(s.parity, DOS64_PARITY_NONE);
    EXPECT_EQ(s.flow, 0);
}

TEST(SppRpn, AnswerRefusesWhatHasNoMeaning)
{
    spp_rpn current{}, request{}, answer;

    current.baud      = SPP_RPN_9600;
    current.data_bits = 8;
    current.xon       = 0x11;
    current.xoff      = 0x13;
    request.baud      = 9;
    request.data_bits = 7;
    request.flow      = SPP_RPN_FLOW_RTC_INPUT | SPP_RPN_FLOW_XON_OUTPUT;
    request.xon       = 0x21;
    request.mask =
        SPP_RPN_MASK_BAUD | SPP_RPN_MASK_DATA_BITS | SPP_RPN_MASK_XON_CHAR | (uint16_t)SPP_RPN_FLOW_RTC_INPUT << 8;

    spp_rpn_answer(&request, &current, &answer);
    EXPECT_EQ(answer.mask, SPP_RPN_MASK_DATA_BITS | SPP_RPN_MASK_XON_CHAR | (uint16_t)SPP_RPN_FLOW_RTC_INPUT << 8);
    EXPECT_EQ(answer.baud, SPP_RPN_9600);
    EXPECT_EQ(answer.data_bits, 7);
    EXPECT_EQ(answer.xon, 0x21);
    EXPECT_EQ(answer.xoff, 0x13);
    EXPECT_EQ(answer.flow, SPP_RPN_FLOW_RTC_INPUT);  // XON's output was not in the mask.
}

TEST(SppV24, Signals)
{
    EXPECT_EQ(spp_v24_from_lines(0x03), SPP_V24_EA | SPP_V24_RTC | SPP_V24_DV | SPP_V24_RTR);
    EXPECT_EQ(spp_v24_from_lines(0x02), SPP_V24_EA | SPP_V24_RTR);
    EXPECT_EQ(spp_v24_from_lines(0x00), SPP_V24_EA);

    uint8_t msr = spp_v24_to_msr(SPP_V24_EA | SPP_V24_RTC | SPP_V24_RTR | SPP_V24_DV, 0);

    EXPECT_EQ(msr, SPP_MSR_CTS | SPP_MSR_DSR | SPP_MSR_DCD | SPP_MSR_DCTS | SPP_MSR_DDSR | SPP_MSR_DDCD);

    msr &= 0xF0;
    msr = spp_v24_to_msr(SPP_V24_EA | SPP_V24_RTC | SPP_V24_RTR | SPP_V24_DV | SPP_V24_IC, msr);
    EXPECT_EQ(msr, SPP_MSR_CTS | SPP_MSR_DSR | SPP_MSR_DCD | SPP_MSR_RI);  // RI coming on is not marked.

    msr = spp_v24_to_msr(SPP_V24_EA | SPP_V24_RTC | SPP_V24_DV, msr);
    EXPECT_EQ(msr, SPP_MSR_DSR | SPP_MSR_DCD | SPP_MSR_TERI | SPP_MSR_DCTS);
}

TEST(SppV24, Breaks)
{
    EXPECT_EQ(spp_break_encode(500), 0x33);
    EXPECT_EQ(spp_break_encode(0), 0x13);
    EXPECT_EQ(spp_break_encode(10000), 0xF3);
    EXPECT_EQ(spp_break_decode(0x33), 600u);
    EXPECT_EQ(spp_break_decode(0x31), 0u);
    EXPECT_EQ(spp_break_decode(0x03), 0u);
}

/** @p records, each a record's bytes, as one sequence: what a query's answer is. */
std::vector<uint8_t> lists(const std::vector<std::vector<uint8_t>> &records)
{
    std::vector<uint8_t> all;

    for(const auto &r : records) all.insert(all.end(), r.begin(), r.end());

    all.insert(all.begin(), {0x36, (uint8_t)(all.size() >> 8), (uint8_t)all.size()});

    return all;
}

TEST(SppRecord, BuiltAndFound)
{
    uint8_t record[SPP_RECORD_MAX];
    size_t  n = spp_record_build(record, sizeof(record), 0x00010003, 3, "DOS64 COM5");

    ASSERT_GT(n, 0u);
    EXPECT_TRUE(sdp_validate(record, n));

    std::vector<uint8_t> all = lists({std::vector<uint8_t>(record, record + n)});
    sdp_element          top;
    spp_service          service;

    ASSERT_TRUE(sdp_element_parse(all.data(), all.size(), &top));
    ASSERT_TRUE(spp_service_find(&top, 0, &service));
    EXPECT_EQ(service.channel, 3);
    EXPECT_EQ(service.version, SPP_VERSION);
    ASSERT_EQ(service.name_length, 10u);
    EXPECT_EQ(0, memcmp(service.name, "DOS64 COM5", 10));
    EXPECT_FALSE(spp_service_find(&top, 1, &service));

    // DOS64's SDP server finds it by its class.
    const uint8_t request[] = {0x06, 0x00, 0x01, 0x00, 0x0F, 0x35, 0x03, 0x19, 0x11, 0x01,
                               0x01, 0x00, 0x35, 0x05, 0x0A, 0x00, 0x00, 0xFF, 0xFF, 0x00};
    sdp_record    records[] = {
        {record, n}
    };
    uint8_t answer[SDP_PDU_HEADER + SDP_SERVER_ANSWER_MAX + 3];
    size_t  length = sdp_server_answer(records, 1, request, sizeof(request), answer, sizeof(answer));

    ASSERT_GT(length, 7u);
    EXPECT_EQ(answer[0], SDP_SERVICE_SEARCH_ATTRIBUTE_RESPONSE);
    EXPECT_NE(std::search(answer, answer + length, record + 2, record + n), answer + length);  // Its attributes.
}

TEST(SppRecord, Limits)
{
    uint8_t record[SPP_RECORD_MAX];

    EXPECT_EQ(spp_record_build(record, sizeof(record), 1, 0, "x"), 0u);
    EXPECT_EQ(spp_record_build(record, sizeof(record), 1, 31, "x"), 0u);
    EXPECT_EQ(spp_record_build(record, sizeof(record), 1, 1, "123456789012345678901234567890123"), 0u);
    EXPECT_EQ(spp_record_build(record, sizeof(record), 1, 30, "12345678901234567890123456789012"), sizeof(record));
    EXPECT_EQ(spp_record_build(record, 50, 1, 1, "x"), 0u);
    EXPECT_GT(spp_record_build(record, sizeof(record), 1, 1, nullptr), 0u);
}

TEST(SppRecord, DevicesRecords)
{
    // A device's two serial ports, the first without L2CAP before RFCOMM, the second with a name, and a record of
    // another class.
    const std::vector<uint8_t> broken = {0x35, 0x14, 0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x01, 0x09,
                                         0x00, 0x04, 0x35, 0x07, 0x35, 0x05, 0x19, 0x00, 0x03, 0x08, 0x02};
    const std::vector<uint8_t> other  = {0x35, 0x08, 0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0B};
    const std::vector<uint8_t> good   = {0x35, 0x21, 0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x01, 0x09, 0x00,
                                         0x04, 0x35, 0x0C, 0x35, 0x03, 0x19, 0x01, 0x00, 0x35, 0x05, 0x19, 0x00,
                                         0x03, 0x08, 0x07, 0x09, 0x01, 0x00, 0x25, 0x03, 'G',  'P',  'S'};
    std::vector<uint8_t>       all    = lists({broken, other, good});
    sdp_element                top;
    spp_service                service;

    ASSERT_TRUE(sdp_validate(all.data(), all.size()));
    ASSERT_TRUE(sdp_element_parse(all.data(), all.size(), &top));
    ASSERT_TRUE(spp_service_find(&top, 0, &service));
    EXPECT_EQ(service.channel, 7);
    EXPECT_EQ(service.version, 0);
    ASSERT_EQ(service.name_length, 3u);
    EXPECT_EQ(0, memcmp(service.name, "GPS", 3));
    EXPECT_FALSE(spp_service_find(&top, 1, &service));
}

}  // namespace
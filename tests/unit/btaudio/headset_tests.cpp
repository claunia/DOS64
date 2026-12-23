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
 * @file headset_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's headset profile (drivers/audio/btaudio): AT command lines put together and taken
 * apart, and the Headset profile's audio gateway against a headset's commands.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "at.h"
#include "hsp.h"

namespace
{
std::vector<std::string> lines_of(at_reader &r, const std::string &bytes)
{
    std::vector<std::string> lines;

    at_feed(
        &r, (const uint8_t *)bytes.data(), bytes.size(), [](void *context, const char *line)
        { static_cast<std::vector<std::string> *>(context)->push_back(line); }, &lines);
    return lines;
}

struct Gateway
{
    hsp_ag                           ag;
    hsp_ops                          ops{};
    std::string                      sent;
    std::vector<std::pair<int, int>> events;

    Gateway()
    {
        ops.send  = [](void *c, const char *d, size_t n) { static_cast<Gateway *>(c)->sent.append(d, n); };
        ops.event = [](void *c, int e, int v) { static_cast<Gateway *>(c)->events.emplace_back(e, v); };
        hsp_init(&ag, &ops, this);
    }

    void in(const std::string &s) { hsp_input(&ag, (const uint8_t *)s.data(), s.size()); }
};

}  // namespace

TEST(BtaudioAt, LinesPutTogether)
{
    at_reader r;

    at_reader_init(&r);

    // In pieces, with a line feed after the carriage return, and two in one piece.
    EXPECT_TRUE(lines_of(r, "AT+CK").empty());
    EXPECT_EQ(lines_of(r, "PD=200\r\nAT+VGS=7\rAT+VGM=12\r"),
              (std::vector<std::string>{"AT+CKPD=200", "AT+VGS=7", "AT+VGM=12"}));

    // A line too long is dropped whole, and the next taken.
    std::string big(AT_LINE_MAX + 10, 'A');

    EXPECT_TRUE(lines_of(r, big + "\r").empty());
    EXPECT_EQ(lines_of(r, "ATA\r"), (std::vector<std::string>{"ATA"}));
}

TEST(BtaudioAt, CommandsTakenApart)
{
    at_command c;
    long       v;

    ASSERT_TRUE(at_parse("AT+CKPD=200", &c));
    EXPECT_STREQ(c.name, "+CKPD");
    EXPECT_EQ(c.kind, AT_SET);
    ASSERT_TRUE(at_number(c.arguments, 0, &v));
    EXPECT_EQ(v, 200);

    ASSERT_TRUE(at_parse("at+brsf?", &c));
    EXPECT_STREQ(c.name, "+BRSF");
    EXPECT_EQ(c.kind, AT_READ);
    ASSERT_TRUE(at_parse("AT+CIND=?", &c));
    EXPECT_EQ(c.kind, AT_TEST);
    ASSERT_TRUE(at_parse("AT+CHUP", &c));
    EXPECT_EQ(c.kind, AT_ACTION);
    ASSERT_TRUE(at_parse("ATD1234;", &c));
    EXPECT_STREQ(c.name, "D");
    EXPECT_STREQ(c.arguments, "1234;");

    ASSERT_TRUE(at_parse("AT+BIA=1,0, 1", &c));
    EXPECT_TRUE(at_number(c.arguments, 2, &v));
    EXPECT_EQ(v, 1);
    EXPECT_FALSE(at_number(c.arguments, 3, &v));
    EXPECT_FALSE(at_number("x", 0, &v));
    EXPECT_FALSE(at_parse("+VGS=3", &c));
    EXPECT_FALSE(at_parse("AT+", &c));

    char out[32];

    EXPECT_EQ(std::string(out, at_answer(out, sizeof(out), "OK")), "\r\nOK\r\n");
    EXPECT_EQ(std::string(out, at_answer_number(out, sizeof(out), "+VGS", 15)), "\r\n+VGS=15\r\n");
    EXPECT_EQ(at_answer(out, 5, "OK"), 0u);
}

TEST(BtaudioHsp, HeadsetCommandsAnswered)
{
    Gateway g;

    // The button, then the headset's own gains, each answered OK; anything else ERROR.
    g.in("AT+CKPD=200\r");
    g.in("AT+VGS=9\rAT+VGM=4\r");
    g.in("AT+BRSF=20\r");
    g.in("AT+VGS=16\r");
    EXPECT_EQ(g.sent, "\r\nOK\r\n\r\nOK\r\n\r\nOK\r\n\r\nERROR\r\n\r\nERROR\r\n");
    EXPECT_EQ(g.events, (std::vector<std::pair<int, int>>{
                            { HSP_EVENT_BUTTON, 0},
                            {HSP_EVENT_SPEAKER, 9},
                            {    HSP_EVENT_MIC, 4}
    }));

    // The gateway's gains, not sent again when the headset has them.
    g.sent.clear();
    hsp_gain(&g.ag, false, 9);
    hsp_gain(&g.ag, false, 12);
    hsp_gain(&g.ag, true, 20);
    hsp_ring(&g.ag);
    EXPECT_EQ(g.sent, "\r\n+VGS=12\r\n\r\n+VGM=15\r\n\r\nRING\r\n");

    EXPECT_EQ(hsp_gain_of_percent(100), 15);
    EXPECT_EQ(hsp_gain_of_percent(0), 0);
    EXPECT_EQ(hsp_gain_of_percent(50), 8);
    EXPECT_EQ(hsp_percent_of_gain(15), 100u);
    EXPECT_EQ(hsp_percent_of_gain(hsp_gain_of_percent(80)), 80u);
}
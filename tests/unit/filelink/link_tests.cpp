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
 * @file link_tests.cpp
 * @brief Tests of FILELINK's link: frames and their CRC as DR DOS 6's FILELINK sent them, acknowledgements, frames
 *        sent again, and the SYNs.
 */

#include <deque>
#include <vector>

#include <gtest/gtest.h>

#include "link.h"

namespace
{
// What the cable brings: bytes, and between them a pause (the bytes after it have not come yet, but come before a
// wait ends) or a wait that ends without a byte. When nothing is left, the user presses Ctrl-C.
constexpr int PAUSE = 0x100;

struct cable
{
    std::deque<int>      input;
    std::vector<uint8_t> output;

    static int read(void *context, uint32_t milliseconds)
    {
        auto *c = static_cast<cable *>(context);

        while(!c->input.empty())
        {
            int next = c->input.front();

            if(!milliseconds && (next == PAUSE || next == FL_TIMEOUT)) return FL_TIMEOUT;

            c->input.pop_front();

            if(next != PAUSE) return next;
        }

        return milliseconds ? FL_BREAK : FL_TIMEOUT;
    }

    static void write(void *context, const uint8_t *bytes, size_t length)
    {
        auto *c = static_cast<cable *>(context);

        c->output.insert(c->output.end(), bytes, bytes + length);
    }

    void bring(const std::vector<uint8_t> &bytes) { input.insert(input.end(), bytes.begin(), bytes.end()); }
};

struct linked
{
    cable   wire;
    fl_link link;

    explicit linked(bool slave) { fl_init(&link, fl_io{cable::read, cable::write, &wire}, slave); }
};

std::vector<uint8_t> frame(uint8_t sequence, uint8_t command, const std::vector<uint8_t> &data)
{
    std::vector<uint8_t> out(FL_DATA_MAX + 7);

    out.resize(fl_frame(sequence, command, data.data(), (uint16_t)data.size(), out.data()));
    return out;
}

// The free space DR DOS 6's slave sent after a directory, as it was on the cable.
const std::vector<uint8_t> disk_free = {0x01, 0x08, 0x05, 0x00, 0x04, 0x00, 0x30, 0x8A, 0x03, 0xEF, 0xEE};
}  // namespace

TEST(FilelinkLink, FramesAsDrDosSendsThem)
{
    static const uint8_t header[] = {0x08, 0x05, 0x00, 0x04, 0x00, 0x30, 0x8A, 0x03};

    EXPECT_EQ(fl_crc(0, header, sizeof(header)), 0xEFEE);
    EXPECT_EQ(frame(8, 0x05, {0x00, 0x30, 0x8A, 0x03}), disk_free);

    // An empty frame: DR DOS's end of a list.
    EXPECT_EQ(frame(7, 0x03, {}), (std::vector<uint8_t>{0x01, 0x07, 0x03, 0x00, 0x00, 0x08, 0x7D}));
}

TEST(FilelinkLink, ReceivesAndAcknowledges)
{
    linked m(false);

    m.link.expected = 8;
    m.wire.bring(disk_free);

    ASSERT_EQ(fl_receive(&m.link), FL_OK);
    EXPECT_EQ(m.link.command, 0x05);
    ASSERT_EQ(m.link.length, 4);
    EXPECT_EQ(m.link.data[2], 0x8A);
    EXPECT_EQ(m.link.expected, 9);
    EXPECT_EQ(m.wire.output, std::vector<uint8_t>{FL_ACK});
}

TEST(FilelinkLink, DropsFramesSentAgain)
{
    linked m(false);

    // Frame 3 again, whose ACK was lost, is acknowledged and dropped; frame 4 is the next one.
    m.link.expected = 4;
    m.wire.bring(frame(3, 0x02, {'o', 'l', 'd'}));
    m.wire.bring(frame(4, 0x02, {'n', 'e', 'w'}));

    ASSERT_EQ(fl_receive(&m.link), FL_OK);
    EXPECT_EQ(m.link.data[0], 'n');
    EXPECT_EQ(m.wire.output, (std::vector<uint8_t>{FL_ACK, FL_ACK}));

    // Far ahead is as good as behind.
    linked far(false);

    far.wire.bring(frame(FL_WINDOW + 1, 0x02, {'x'}));
    far.wire.bring(frame(FL_WINDOW, 0x02, {'y'}));

    ASSERT_EQ(fl_receive(&far.link), FL_OK);
    EXPECT_EQ(far.link.data[0], 'y');
}

TEST(FilelinkLink, AsksAgainForBrokenFrames)
{
    linked m(false);
    auto   broken = frame(0, 0x02, {'a', 'b'});

    broken[5] ^= 0xFF;
    m.wire.bring(broken);
    m.wire.input.push_back(PAUSE);
    m.wire.bring(frame(0, 0x02, {'a', 'b'}));

    ASSERT_EQ(fl_receive(&m.link), FL_OK);
    EXPECT_EQ(m.wire.output, (std::vector<uint8_t>{FL_NAK, FL_ACK}));

    // A frame that stops coming: NAK, and the wait goes on for the next.
    linked cut(false);
    auto   whole = frame(0, 0x02, {'a', 'b'});

    cut.wire.bring(std::vector<uint8_t>(whole.begin(), whole.begin() + 4));
    cut.wire.input.push_back(FL_TIMEOUT);
    cut.wire.input.push_back(FL_TIMEOUT);  // Between frames, nothing is said.
    cut.wire.bring(whole);

    ASSERT_EQ(fl_receive(&cut.link), FL_OK);
    EXPECT_EQ(cut.wire.output, (std::vector<uint8_t>{FL_NAK, FL_ACK}));
}

TEST(FilelinkLink, SynsStartTheSlaveAgain)
{
    linked s(true);

    s.link.sent     = 5;
    s.link.expected = 9;
    s.wire.bring({0x41, FL_SYN, FL_SYN, 0x42, FL_SYN});

    EXPECT_EQ(fl_receive(&s.link), FL_RESYNC);
    EXPECT_EQ(s.link.sent, 0);
    EXPECT_EQ(s.link.expected, 0);
    EXPECT_EQ(s.wire.output, std::vector<uint8_t>{FL_ACK});

    // While it waits for an answer too.
    linked busy(true);

    busy.wire.input = {PAUSE, FL_SYN, FL_SYN, FL_SYN};
    EXPECT_EQ(fl_send(&busy.link, 0x08, "\x01\x00", 2), FL_RESYNC);

    // A master that gets them has lost its slave.
    linked m(false);

    m.wire.bring({FL_SYN, FL_SYN, FL_SYN, FL_SYN, FL_SYN, FL_SYN});
    EXPECT_EQ(fl_receive(&m.link), FL_LOST);
}

TEST(FilelinkLink, SendsUntilAcknowledged)
{
    linked m(false);

    m.link.sent  = 8;
    m.wire.input = {PAUSE, FL_NAK, PAUSE, FL_TIMEOUT, PAUSE, 0x41, FL_ACK};

    ASSERT_EQ(fl_send(&m.link, 0x05, "\x00\x30\x8A\x03", 4), FL_OK);
    EXPECT_EQ(m.link.sent, 9);

    std::vector<uint8_t> thrice;

    for(int i = 0; i < 3; i++) thrice.insert(thrice.end(), disk_free.begin(), disk_free.end());

    EXPECT_EQ(m.wire.output, thrice);

    // What was waiting before the frame went is not its answer.
    linked stale(false);

    stale.wire.input = {FL_ACK, PAUSE, FL_ACK};
    ASSERT_EQ(fl_send(&stale.link, 0x03, nullptr, 0), FL_OK);
    EXPECT_TRUE(stale.wire.input.empty());

    // Ctrl-C gives up.
    linked broken(false);

    EXPECT_EQ(fl_send(&broken.link, 0x03, nullptr, 0), FL_BROKEN);
}

TEST(FilelinkLink, ConnectsAndHangsUp)
{
    linked m(false);

    m.link.sent = m.link.expected = 3;
    m.wire.input                  = {PAUSE, FL_ACK};

    EXPECT_TRUE(fl_connect(&m.link));
    EXPECT_EQ(m.link.sent, 0);
    EXPECT_EQ(m.wire.output, (std::vector<uint8_t>{FL_SYN, FL_SYN, FL_SYN}));

    linked none(false);

    none.wire.input = {FL_TIMEOUT};
    EXPECT_FALSE(fl_connect(&none.link));

    m.wire.output.clear();
    fl_hang_up(&m.link);
    EXPECT_EQ(m.wire.output, std::vector<uint8_t>(6, FL_SYN));
}
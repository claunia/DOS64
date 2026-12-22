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
 * @file sr9700_tests.cpp
 * @brief Tests of SR9700.SYS: the chip's start and receiver on a fake of its control requests, and its frames' headers.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "sr9700.h"

namespace
{

/** A fake SR9700: its registers, and every request made of it, as text. */
struct Chip
{
    uint8_t                  regs[256] = {};
    std::vector<std::string> log;
    unsigned                 reset_reads   = 0;  ///< Reads of NCR that still show the reset, before it clears.
    bool                     fail_write1   = false;
    bool                     short_address = false;

    sr9700_bus bus()
    {
        sr9700_bus b;

        b.context = this;
        b.read    = [](void *c, uint8_t reg, void *data, uint16_t length) -> int
        {
            Chip *chip = static_cast<Chip *>(c);

            chip->log.push_back("read " + std::to_string(reg) + " " + std::to_string(length));

            if(reg == SR9700_NCR && chip->reset_reads)
            {
                chip->reset_reads--;
                *static_cast<uint8_t *>(data) = SR9700_NCR_RESET;
                return 1;
            }

            if(reg == SR9700_PAR && chip->short_address) return 2;

            memcpy(data, chip->regs + reg, length);
            return length;
        };
        b.write = [](void *c, uint8_t reg, const void *data, uint16_t length) -> int
        {
            Chip *chip = static_cast<Chip *>(c);

            chip->log.push_back("write " + std::to_string(reg) + " " + std::to_string(length));
            memcpy(chip->regs + reg, data, length);
            return length;
        };
        b.write1 = [](void *c, uint8_t reg, uint8_t value) -> int
        {
            Chip *chip = static_cast<Chip *>(c);

            chip->log.push_back("write1 " + std::to_string(reg) + " " + std::to_string(value));

            if(chip->fail_write1) return -1;

            // The reset clears itself.
            chip->regs[reg] = reg == SR9700_NCR ? uint8_t(value & ~SR9700_NCR_RESET) : value;
            return 0;
        };
        b.sleep = [](void *c, unsigned ms) { static_cast<Chip *>(c)->log.push_back("sleep " + std::to_string(ms)); };
        return b;
    }
};

const uint8_t address[6] = {0x00, 0x0E, 0xC6, 0x12, 0x34, 0x56};

}  // namespace

TEST(Sr9700Start, ResetsReadsTheAddressAndResetsThePhy)
{
    Chip chip;

    memcpy(chip.regs + SR9700_PAR, address, 6);

    sr9700_bus bus = chip.bus();
    uint8_t    mac[6];

    EXPECT_EQ(sr9700_start(&bus, mac), SR9700_STARTED);
    EXPECT_EQ(0, memcmp(mac, address, 6));

    const std::vector<std::string> expected = {"write1 0 1",  "sleep 1",  "read 0 1",    "read 16 6",
                                               "write1 31 1", "sleep 20", "write1 31 0", "sleep 2"};

    EXPECT_EQ(chip.log, expected);
}

TEST(Sr9700Start, WaitsForTheResetToClear)
{
    Chip chip;

    chip.reset_reads = 3;

    sr9700_bus bus = chip.bus();
    uint8_t    mac[6];

    EXPECT_EQ(sr9700_start(&bus, mac), SR9700_STARTED);
    EXPECT_EQ(std::count(chip.log.begin(), chip.log.end(), "read 0 1"), 4);
}

TEST(Sr9700Start, GivesUpAChipThatStaysInReset)
{
    Chip chip;

    chip.reset_reads = 1000;

    sr9700_bus bus = chip.bus();
    uint8_t    mac[6];

    EXPECT_EQ(sr9700_start(&bus, mac), SR9700_STILL_RESET);
    EXPECT_EQ(std::count(chip.log.begin(), chip.log.end(), "read 0 1"), 50);
}

TEST(Sr9700Start, TellsWhatFailed)
{
    uint8_t mac[6];

    {
        Chip chip;

        chip.fail_write1 = true;

        sr9700_bus bus = chip.bus();

        EXPECT_EQ(sr9700_start(&bus, mac), SR9700_NO_RESET);
    }

    {
        Chip chip;

        chip.short_address = true;

        sr9700_bus bus = chip.bus();

        EXPECT_EQ(sr9700_start(&bus, mac), SR9700_NO_ADDRESS);
    }
}

TEST(Sr9700Receiver, ControlRegister)
{
    EXPECT_EQ(sr9700_receive_control(false, false), 0x31);
    EXPECT_EQ(sr9700_receive_control(false, true), 0x39);
    EXPECT_EQ(sr9700_receive_control(true, false), 0x33);
    EXPECT_EQ(sr9700_receive_control(true, true), 0x3B);
}

TEST(Sr9700Receiver, WritesTheRegisterAndTheAddress)
{
    Chip       chip;
    sr9700_bus bus = chip.bus();

    EXPECT_TRUE(sr9700_set_receiver(&bus, true, true));
    EXPECT_EQ(chip.regs[SR9700_RCR], 0x3B);
    EXPECT_TRUE(sr9700_set_address(&bus, address));
    EXPECT_EQ(0, memcmp(chip.regs + SR9700_PAR, address, 6));

    const std::vector<std::string> expected = {"write1 5 59", "write 16 6"};

    EXPECT_EQ(chip.log, expected);
}

namespace
{

/** A frame as the chip sends it: its status, its length with the CRC, its bytes and its CRC. */
void add_frame(std::vector<uint8_t> &t, uint8_t status, const std::vector<uint8_t> &frame)
{
    uint32_t size = uint32_t(frame.size()) + SR9700_CRC;

    t.push_back(status);
    t.push_back(uint8_t(size));
    t.push_back(uint8_t(size >> 8));
    t.insert(t.end(), frame.begin(), frame.end());
    t.insert(t.end(), {0xDE, 0xAD, 0xBE, 0xEF});
}

std::vector<uint8_t> frame_of(size_t length, uint8_t fill)
{
    std::vector<uint8_t> f(length, fill);

    f[0] = 0xFF;  // A broadcast's destination.
    return f;
}

struct Received
{
    std::vector<std::vector<uint8_t>> frames;
    sr9700_rx_counts                  counts = {};

    void unpack(const std::vector<uint8_t> &t)
    {
        sr9700_unpack(
            t.data(), uint32_t(t.size()), [](void *c, const uint8_t *frame, uint32_t length)
            { static_cast<Received *>(c)->frames.emplace_back(frame, frame + length); }, this, &counts);
    }
};

}  // namespace

TEST(Sr9700Unpack, TakesEveryFrameOfATransfer)
{
    std::vector<uint8_t> t;

    add_frame(t, SR9700_RSR_FRAME, frame_of(60, 0x11));
    add_frame(t, SR9700_RSR_FRAME, frame_of(1514, 0x22));
    add_frame(t, SR9700_RSR_FRAME, frame_of(98, 0x33));

    Received r;

    r.unpack(t);
    ASSERT_EQ(r.frames.size(), 3u);
    EXPECT_EQ(r.frames[0], frame_of(60, 0x11));
    EXPECT_EQ(r.frames[1], frame_of(1514, 0x22));
    EXPECT_EQ(r.frames[2], frame_of(98, 0x33));
    EXPECT_EQ(r.counts.errors, 0u);
    EXPECT_EQ(r.counts.lost, 0u);
}

TEST(Sr9700Unpack, SkipsBadFramesAndKeepsTheRest)
{
    std::vector<uint8_t> t;

    add_frame(t, SR9700_RSR_FRAME | SR9700_RSR_CRC, frame_of(60, 0x11));
    add_frame(t, SR9700_RSR_FRAME | SR9700_RSR_FIFO, frame_of(60, 0x22));
    add_frame(t, SR9700_RSR_FRAME | SR9700_RSR_ALIGNMENT, frame_of(60, 0x33));
    add_frame(t, SR9700_RSR_FRAME, frame_of(10, 0x44));    // Shorter than an Ethernet header.
    add_frame(t, SR9700_RSR_FRAME, frame_of(1515, 0x55));  // Longer than a frame.
    add_frame(t, SR9700_RSR_FRAME, frame_of(64, 0x66));

    Received r;

    r.unpack(t);
    ASSERT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.frames[0], frame_of(64, 0x66));
    EXPECT_EQ(r.counts.errors, 5u);
    EXPECT_EQ(r.counts.crc_errors, 1u);
    EXPECT_EQ(r.counts.fifo_errors, 1u);
    EXPECT_EQ(r.counts.length_errors, 2u);
}

TEST(Sr9700Unpack, GivesUpWhatIsNotAFrame)
{
    std::vector<uint8_t> t;

    add_frame(t, SR9700_RSR_FRAME, frame_of(60, 0x11));
    add_frame(t, 0x00, frame_of(60, 0x22));
    add_frame(t, SR9700_RSR_FRAME, frame_of(60, 0x33));

    Received r;

    r.unpack(t);
    ASSERT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.counts.lost, 1u);
}

TEST(Sr9700Unpack, StopsAtAFramePastTheEnd)
{
    std::vector<uint8_t> t;

    add_frame(t, SR9700_RSR_FRAME, frame_of(60, 0x11));
    add_frame(t, SR9700_RSR_FRAME, frame_of(60, 0x22));
    t.resize(t.size() - 1);

    Received r;

    r.unpack(t);
    ASSERT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.counts.length_errors, 1u);
}

TEST(Sr9700Unpack, IgnoresATailShorterThanAHeader)
{
    std::vector<uint8_t> t;

    add_frame(t, SR9700_RSR_FRAME, frame_of(60, 0x11));
    t.insert(t.end(), {0x40, 0x00, 0x00});

    Received r;

    r.unpack(t);
    EXPECT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.counts.errors + r.counts.lost, 0u);

    Received empty;

    empty.unpack({});
    EXPECT_TRUE(empty.frames.empty());
}

TEST(Sr9700Pack, PutsTheLengthBeforeTheFrame)
{
    std::vector<uint8_t> frame = frame_of(1514, 0x77), out(2048);

    ASSERT_EQ(sr9700_pack(out.data(), uint32_t(out.size()), frame.data(), 1514, 64), 1516u);
    EXPECT_EQ(out[0], 0xEA);
    EXPECT_EQ(out[1], 0x05);
    EXPECT_EQ(0, memcmp(out.data() + 2, frame.data(), frame.size()));
}

TEST(Sr9700Pack, EndsAWholeNumberOfPacketsWithAByteMore)
{
    std::vector<uint8_t> frame = frame_of(126, 0x77), out(2048, 0xCC);

    // 2 + 126 is two packets of 64 bytes: a byte more, which the length counts, ends the transfer.
    ASSERT_EQ(sr9700_pack(out.data(), uint32_t(out.size()), frame.data(), 126, 64), 129u);
    EXPECT_EQ(out[0], 127);
    EXPECT_EQ(out[1], 0);
    EXPECT_EQ(out[128], 0);

    // Without a packet size, as it stays.
    EXPECT_EQ(sr9700_pack(out.data(), uint32_t(out.size()), frame.data(), 126, 0), 128u);
    EXPECT_EQ(out[0], 126);
}

TEST(Sr9700Pack, RefusesWhatDoesNotFit)
{
    std::vector<uint8_t> frame = frame_of(1514, 0x77), out(1515);

    EXPECT_EQ(sr9700_pack(out.data(), uint32_t(out.size()), frame.data(), 1514, 64), 0u);
    EXPECT_EQ(sr9700_pack(out.data(), uint32_t(out.size()), frame.data(), 0, 64), 0u);
}

TEST(Sr9700Status, GivesTheNetworkStatus)
{
    const uint8_t status[8] = {SR9700_NSR_LINK, 0, 0, 0, 0, 0, 0, 0};
    uint8_t       nsr       = 0;

    EXPECT_FALSE(sr9700_status(status, 7, &nsr));
    ASSERT_TRUE(sr9700_status(status, 8, &nsr));
    EXPECT_EQ(nsr, SR9700_NSR_LINK);
}
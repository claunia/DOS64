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
 * @file a2dp_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's stream, from its own a2dp.c: AVDTP's signalling as the source, against a sink
 * the tests play from AVDTP 1.3's procedures, as initiator and as acceptor.
 */

#include <gtest/gtest.h>

#include <vector>

#include "a2dp.h"

namespace
{

typedef std::vector<uint8_t> bytes;

struct Fixture
{
    a2dp_stream        s;
    std::vector<bytes> sent;
    std::vector<int>   events;
    uint64_t           now = 1000;

    static void send(void *context, const uint8_t *packet, size_t length)
    { static_cast<Fixture *>(context)->sent.push_back(bytes(packet, packet + length)); }

    static void event(void *context, int what) { static_cast<Fixture *>(context)->events.push_back(what); }

    const a2dp_ops ops = {send, event};

    explicit Fixture(uint16_t version = 0x0103) { a2dp_init(&s, &ops, this, version); }

    /** The last packet sent, and forgets the others. */
    bytes last()
    {
        bytes b = sent.empty() ? bytes() : sent.back();

        sent.clear();
        return b;
    }

    /** Answers DOS64's last command: its label, @p type, its signal, and @p params. */
    void answer(const bytes &command, uint8_t type, const bytes &params = {})
    {
        bytes packet = {static_cast<uint8_t>((command[0] & 0xF0) | type), command[1]};

        packet.insert(packet.end(), params.begin(), params.end());
        a2dp_receive(&s, packet.data(), packet.size(), now);
    }

    /** Sends a command of the sink's, with label @p label. */
    void sink(uint8_t label, uint8_t signal, const bytes &params = {})
    {
        bytes packet = {static_cast<uint8_t>(label << 4 | AVDTP_COMMAND), signal};

        packet.insert(packet.end(), params.begin(), params.end());
        a2dp_receive(&s, packet.data(), packet.size(), now);
    }
};

/// A sink's capabilities: media transport, SBC at 44.1 and 48 kHz, every mode, bitpools 2 to 53, delay reporting.
const bytes sink_caps = {0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x3F, 0xFF, 0x02, 0x35, 0x08, 0x00};

/** Runs the set-up as the initiator up to the stream open, the sink's end point 4. */
void open(Fixture &f)
{
    a2dp_want_streaming(&f.s, true, f.now);
    EXPECT_TRUE(f.sent.empty());  // Not before the signalling channel is open.
    a2dp_opened(&f.s, 672, f.now);

    bytes discover = f.last();

    ASSERT_EQ(discover.size(), 2u);
    EXPECT_EQ(discover[0] & 0x0F, 0x00);  // A single packet, a command.
    EXPECT_EQ(discover[1], AVDTP_DISCOVER);

    // A source in use, a video sink, an audio sink in use, and the free audio sink 4.
    f.answer(discover, AVDTP_ACCEPT, {1 << 2 | 0x02, 0x00, 2 << 2, 0x18, 3 << 2 | 0x02, 0x08, 4 << 2, 0x08});

    bytes caps = f.last();

    ASSERT_EQ(caps.size(), 3u);
    EXPECT_EQ(caps[1], AVDTP_GET_ALL_CAPABILITIES);
    EXPECT_EQ(caps[2], 4 << 2);
    f.answer(caps, AVDTP_ACCEPT, sink_caps);

    // 48 kHz, joint stereo, 16 blocks, 8 subbands, loudness, the sink's minimum and A2DP's 51, delay reporting.
    bytes set = f.last();

    ASSERT_EQ(set.size(), 16u);
    EXPECT_EQ(set[1], AVDTP_SET_CONFIGURATION);
    EXPECT_EQ(bytes(set.begin() + 2, set.end()),
              (bytes{4 << 2, 1 << 2, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x11, 0x15, 0x02, 51, 0x08, 0x00}));
    EXPECT_EQ(f.s.state, A2DP_CONFIGURING);
    f.answer(set, AVDTP_ACCEPT);

    bytes open = f.last();

    EXPECT_EQ(open, (bytes{static_cast<uint8_t>(open[0] & 0xF0), AVDTP_OPEN, 4 << 2}));
    f.answer(open, AVDTP_ACCEPT);
    EXPECT_EQ(f.events, (std::vector<int>{A2DP_EVENT_OPEN_MEDIA}));
    EXPECT_EQ(f.s.state, A2DP_MEDIA);
    EXPECT_EQ(f.s.config.frequency, SBC_FREQ_48000);
    EXPECT_EQ(f.s.config.bitpool, 51);
}

TEST(A2dp, InitiatorStreamsSuspendsAndCloses)
{
    Fixture f;

    open(f);

    // The media channel opens: ready, and started, as streaming is wanted.
    a2dp_media(&f.s, true, f.now);

    bytes start = f.last();

    EXPECT_EQ(start[1], AVDTP_START);
    EXPECT_EQ(start[2], 4 << 2);
    f.answer(start, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_STREAMING);
    EXPECT_EQ(f.events, (std::vector<int>{A2DP_EVENT_OPEN_MEDIA, A2DP_EVENT_READY, A2DP_EVENT_STREAMING}));

    // The transaction labels go up, one each command.
    EXPECT_EQ(start[0] >> 4, 4);

    a2dp_want_streaming(&f.s, false, f.now);

    bytes suspend = f.last();

    EXPECT_EQ(suspend[1], AVDTP_SUSPEND);
    f.answer(suspend, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_OPEN);
    EXPECT_EQ(f.events.back(), A2DP_EVENT_SUSPENDED);

    // Streaming again needs only a Start.
    a2dp_want_streaming(&f.s, true, f.now);
    start = f.last();
    EXPECT_EQ(start[1], AVDTP_START);
    f.answer(start, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_STREAMING);

    // Closing a stream that streams suspends it first.
    a2dp_want_open(&f.s, false, f.now);
    suspend = f.last();
    EXPECT_EQ(suspend[1], AVDTP_SUSPEND);
    f.answer(suspend, AVDTP_ACCEPT);

    bytes close = f.last();

    EXPECT_EQ(close[1], AVDTP_CLOSE);
    f.answer(close, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_IDLE);
    EXPECT_EQ(f.events.back(), A2DP_EVENT_CLOSED);
    EXPECT_TRUE(f.sent.empty());
}

TEST(A2dp, AnswersOfOtherLabelsAreIgnored)
{
    Fixture f;

    a2dp_want_open(&f.s, true, f.now);
    a2dp_opened(&f.s, 672, f.now);

    bytes discover = f.last();
    bytes wrong    = discover;

    wrong[0] ^= 0x10;
    f.answer(wrong, AVDTP_ACCEPT, {4 << 2, 0x08});
    EXPECT_EQ(f.s.state, A2DP_DISCOVERING);
    EXPECT_TRUE(f.sent.empty());
}

TEST(A2dp, OldSinksAreAskedTheOldWay)
{
    Fixture f;

    a2dp_want_open(&f.s, true, f.now);
    a2dp_opened(&f.s, 672, f.now);
    f.answer(f.last(), AVDTP_ACCEPT, {1 << 2, 0x08});

    bytes caps = f.last();

    EXPECT_EQ(caps[1], AVDTP_GET_ALL_CAPABILITIES);
    f.answer(caps, AVDTP_GENERAL_REJECT);
    caps = f.last();
    EXPECT_EQ(caps[1], AVDTP_GET_CAPABILITIES);
    EXPECT_EQ(caps[2], 1 << 2);

    // An AVDTP 1.2 sink is asked so from the start.
    Fixture old(0x0102);

    a2dp_want_open(&old.s, true, old.now);
    a2dp_opened(&old.s, 672, old.now);
    old.answer(old.last(), AVDTP_ACCEPT, {1 << 2, 0x08});
    EXPECT_EQ(old.last()[1], AVDTP_GET_CAPABILITIES);
}

TEST(A2dp, SinksWithout48kHzOrSbcFail)
{
    Fixture f;

    a2dp_want_open(&f.s, true, f.now);
    a2dp_opened(&f.s, 672, f.now);
    f.answer(f.last(), AVDTP_ACCEPT, {1 << 2, 0x08, 2 << 2, 0x08});

    // End point 1 has only 44.1 kHz; end point 2 another codec (MPEG-1,2 audio): nothing to configure.
    f.answer(f.last(), AVDTP_ACCEPT, {0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x2F, 0xFF, 0x02, 0x35});

    bytes caps = f.last();

    EXPECT_EQ(caps[2], 2 << 2);
    f.answer(caps, AVDTP_ACCEPT, {0x01, 0x00, 0x07, 0x06, 0x00, 0x01, 0xFF, 0xFF, 0x00, 0x00});
    EXPECT_EQ(f.s.state, A2DP_FAILED);
    EXPECT_EQ(f.events, (std::vector<int>{A2DP_EVENT_FAILED}));
    EXPECT_TRUE(f.sent.empty());

    // Asked again, it tries again.
    a2dp_want_open(&f.s, true, f.now);
    EXPECT_EQ(f.last()[1], AVDTP_DISCOVER);
}

TEST(A2dp, ContentProtectionOfferedIsNotAskedFor)
{
    Fixture f;

    a2dp_want_open(&f.s, true, f.now);
    a2dp_opened(&f.s, 672, f.now);

    // A Razer Kraken Kitty V2 BT's SBC end point: SCMS-T offered, and delay reporting.
    f.answer(f.last(), AVDTP_ACCEPT, {1 << 2, 0x08});
    f.answer(f.last(), AVDTP_ACCEPT,
             {0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0xFF, 0xFF, 0x02, 0x35, 0x04, 0x02, 0x02, 0x00, 0x08, 0x00});

    bytes set = f.last();

    ASSERT_EQ(set[1], AVDTP_SET_CONFIGURATION);
    EXPECT_EQ(set[2], 1 << 2);

    // Its service capabilities: media transport, SBC and delay reporting, no content protection.
    for(size_t i = 4; i + 1 < set.size(); i += 2u + set[i + 1]) EXPECT_NE(set[i], AVDTP_CONTENT_PROTECTION);

    EXPECT_EQ(f.s.state, A2DP_CONFIGURING);
}

TEST(A2dp, RefusedConfigurationTriesTheNextSink)
{
    Fixture f;

    a2dp_want_open(&f.s, true, f.now);
    a2dp_opened(&f.s, 672, f.now);
    f.answer(f.last(), AVDTP_ACCEPT, {1 << 2, 0x08, 2 << 2, 0x08});
    f.answer(f.last(), AVDTP_ACCEPT, sink_caps);

    bytes set = f.last();

    EXPECT_EQ(set[2], 1 << 2);
    f.answer(set, AVDTP_REJECT, {AVDTP_MEDIA_CODEC, AVDTP_UNSUPPORTED_CONFIGURATION});
    EXPECT_EQ(f.s.error, AVDTP_UNSUPPORTED_CONFIGURATION);

    bytes caps = f.last();

    EXPECT_EQ(caps[1], AVDTP_GET_ALL_CAPABILITIES);
    EXPECT_EQ(caps[2], 2 << 2);
}

TEST(A2dp, SinkSetsTheStreamUp)
{
    Fixture f;

    a2dp_opened(&f.s, 672, f.now);
    EXPECT_TRUE(f.sent.empty());  // Nothing is wanted yet.

    // Discover: DOS64's one end point, an audio source, free.
    f.sink(1, AVDTP_DISCOVER);
    EXPECT_EQ(f.last(), (bytes{0x12, AVDTP_DISCOVER, 1 << 2, 0x00}));

    f.sink(2, AVDTP_GET_CAPABILITIES, {1 << 2});
    EXPECT_EQ(f.last(),
              (bytes{0x22, AVDTP_GET_CAPABILITIES, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x1F, 0xFF, 0x02, 53}));

    f.sink(3, AVDTP_GET_CAPABILITIES, {5 << 2});
    EXPECT_EQ(f.last(), (bytes{0x33, AVDTP_GET_CAPABILITIES, AVDTP_BAD_ACP_SEID}));

    // 44.1 kHz is refused: the mixer's device plays at 48.
    f.sink(4, AVDTP_SET_CONFIGURATION, {1 << 2, 2 << 2, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x21, 0x15, 2, 53});
    EXPECT_EQ(f.last(), (bytes{0x43, AVDTP_SET_CONFIGURATION, AVDTP_MEDIA_CODEC, AVDTP_UNSUPPORTED_CONFIGURATION}));

    f.sink(5, AVDTP_SET_CONFIGURATION, {1 << 2, 2 << 2, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x11, 0x15, 2, 53});
    EXPECT_EQ(f.last(), (bytes{0x52, AVDTP_SET_CONFIGURATION}));
    EXPECT_EQ(f.s.state, A2DP_CONFIGURED);
    EXPECT_EQ(f.s.remote_seid, 2);
    EXPECT_EQ(f.s.config.bitpool, 53);

    // In use now, and a second configuration is refused.
    f.sink(6, AVDTP_DISCOVER);
    EXPECT_EQ(f.last(), (bytes{0x62, AVDTP_DISCOVER, 1 << 2 | 0x02, 0x00}));
    f.sink(7, AVDTP_SET_CONFIGURATION, {1 << 2, 3 << 2, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x11, 0x15, 2, 53});
    EXPECT_EQ(f.last(), (bytes{0x73, AVDTP_SET_CONFIGURATION, 0x00, AVDTP_SEP_IN_USE}));

    f.sink(8, AVDTP_GET_CONFIGURATION, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0x82, AVDTP_GET_CONFIGURATION, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x11, 0x15, 2, 53}));

    f.sink(9, AVDTP_DELAY_REPORT, {1 << 2, 0x05, 0xDC});
    EXPECT_EQ(f.last(), (bytes{0x92, AVDTP_DELAY_REPORT}));
    EXPECT_EQ(f.s.delay, 1500);

    // The sink opens the stream and its media channel.
    f.sink(10, AVDTP_OPEN, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0xA2, AVDTP_OPEN}));
    EXPECT_TRUE(f.events.empty());
    a2dp_media(&f.s, true, f.now);
    EXPECT_EQ(f.events, (std::vector<int>{A2DP_EVENT_READY}));

    // It starts it while nothing plays: accepted, then suspended by DOS64.
    f.sink(11, AVDTP_START, {1 << 2});
    ASSERT_EQ(f.sent.size(), 2u);
    EXPECT_EQ(f.sent[0], (bytes{0xB2, AVDTP_START}));
    EXPECT_EQ(f.sent[1][1], AVDTP_SUSPEND);
    EXPECT_EQ(f.sent[1][2], 2 << 2);
    EXPECT_EQ(f.events.back(), A2DP_EVENT_STREAMING);
    f.answer(f.last(), AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_OPEN);

    // The mixer plays: DOS64 starts it; the sink suspends it, and DOS64 leaves it so.
    a2dp_want_streaming(&f.s, true, f.now);
    f.answer(f.last(), AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_STREAMING);
    f.sink(12, AVDTP_SUSPEND, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0xC2, AVDTP_SUSPEND}));
    EXPECT_EQ(f.s.state, A2DP_OPEN);
    EXPECT_EQ(f.events.back(), A2DP_EVENT_SUSPENDED);

    // Start and Suspend out of their state are refused with the end point named.
    f.sink(13, AVDTP_SUSPEND, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0xD3, AVDTP_SUSPEND, 1 << 2, AVDTP_BAD_STATE}));

    // The sink closes it.
    f.sink(14, AVDTP_CLOSE, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0xE2, AVDTP_CLOSE}));
    EXPECT_EQ(f.s.state, A2DP_IDLE);
    EXPECT_EQ(f.events.back(), A2DP_EVENT_CLOSED);
}

TEST(A2dp, UnknownSignalsAreRejected)
{
    Fixture f;

    a2dp_opened(&f.s, 672, f.now);
    f.sink(3, 0x2A);
    EXPECT_EQ(f.last(), (bytes{0x31, 0x2A}));
    f.sink(4, AVDTP_RECONFIGURE, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0x43, AVDTP_RECONFIGURE, AVDTP_MEDIA_CODEC, AVDTP_NOT_SUPPORTED_COMMAND}));
    f.sink(5, AVDTP_OPEN, {1 << 2});
    EXPECT_EQ(f.last(), (bytes{0x53, AVDTP_OPEN, AVDTP_BAD_STATE}));

    // An Abort of another end point is not answered.
    f.sink(6, AVDTP_ABORT, {3 << 2});
    EXPECT_TRUE(f.sent.empty());
}

TEST(A2dp, CommandsWithoutAnswersAreAborted)
{
    Fixture f;

    open(f);
    a2dp_media(&f.s, true, f.now);

    bytes start = f.last();

    EXPECT_EQ(start[1], AVDTP_START);
    a2dp_tick(&f.s, f.now + A2DP_TIMEOUT_MS - 1);
    EXPECT_TRUE(f.sent.empty());
    a2dp_tick(&f.s, f.now + A2DP_TIMEOUT_MS);

    bytes abort = f.last();

    EXPECT_EQ(abort[1], AVDTP_ABORT);
    EXPECT_EQ(abort[2], 4 << 2);
    EXPECT_EQ(f.s.state, A2DP_ABORTING);

    // The Start's answer, too late, is ignored; the Abort's ends the stream.
    f.answer(start, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_ABORTING);
    f.answer(abort, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_IDLE);
    EXPECT_EQ(f.events.back(), A2DP_EVENT_CLOSED);

    // A discovery without an answer fails; an Abort without one is forgotten.
    Fixture g;

    a2dp_want_open(&g.s, true, g.now);
    a2dp_opened(&g.s, 672, g.now);
    a2dp_tick(&g.s, g.now + A2DP_TIMEOUT_MS);
    EXPECT_EQ(g.s.state, A2DP_FAILED);
    EXPECT_EQ(g.events, (std::vector<int>{A2DP_EVENT_FAILED}));
}

TEST(A2dp, MediaChannelLostAborts)
{
    Fixture f;

    open(f);
    a2dp_media(&f.s, true, f.now);
    f.answer(f.last(), AVDTP_ACCEPT);
    a2dp_media(&f.s, false, f.now);

    bytes abort = f.last();

    EXPECT_EQ(abort[1], AVDTP_ABORT);
    f.answer(abort, AVDTP_ACCEPT);
    EXPECT_EQ(f.s.state, A2DP_IDLE);

    // The signalling channel lost: everything forgotten, no event.
    Fixture g;

    open(g);
    g.events.clear();
    a2dp_reset(&g.s);
    EXPECT_EQ(g.s.state, A2DP_IDLE);
    EXPECT_TRUE(g.events.empty());
}

}  // namespace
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
 * @file settings_tests.cpp
 * @brief Tests of MIXER.INI's reading, writing and matching (apps/mixer/settings.c).
 */

extern "C"
{
#include "mixer.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>

namespace
{
mixer_settings parse(const std::string &text)
{
    mixer_settings s;

    mixer_settings_parse(text.data(), text.size(), &s);
    return s;
}
}  // namespace

TEST(MixerSettings, EmptyFileKeepsTheKernelsChoices)
{
    mixer_settings s = parse("");

    EXPECT_EQ(s.system[0], 100);
    EXPECT_EQ(s.system[1], 100);
    EXPECT_EQ(s.output, -1);
    EXPECT_EQ(s.input, -1);
    EXPECT_EQ(s.count, 0u);
}

TEST(MixerSettings, ReadsSystemAndCards)
{
    mixer_settings s = parse("[System]\r\nVolume=70,60 ; quieter\r\nOutput=2\r\nInput=1\r\n"
                             "[Card 1]\r\nName=Intel HD Audio, codec 1AF4:0022\r\nMaster=80,80\r\nLine=60\r\n"
                             "[card 2]\r\nname=AC'97, codec 8384:7600\r\nPCM=50,40\r\n");

    EXPECT_EQ(s.system[0], 70);
    EXPECT_EQ(s.system[1], 60);
    EXPECT_EQ(s.output, 1);
    EXPECT_EQ(s.input, 0);
    ASSERT_EQ(s.count, 2u);
    EXPECT_STREQ(s.cards[0].name, "Intel HD Audio, codec 1AF4:0022");
    EXPECT_TRUE(s.cards[0].has[0]);
    EXPECT_EQ(s.cards[0].volume[0][1], 80);
    EXPECT_TRUE(s.cards[0].has[2]);
    EXPECT_EQ(s.cards[0].volume[2][0], 60);
    EXPECT_EQ(s.cards[0].volume[2][1], 60);
    EXPECT_FALSE(s.cards[0].has[1]);
    EXPECT_STREQ(s.cards[1].name, "AC'97, codec 8384:7600");
    EXPECT_EQ(s.cards[1].volume[1][0], 50);
    EXPECT_EQ(s.cards[1].volume[1][1], 40);
}

TEST(MixerSettings, IgnoresBadValues)
{
    mixer_settings s = parse("[System]\nVolume=120\nOutput=3\n[Card 1]\nName=X\nMaster=abc\nPCM=10,101\nCD=5,\n"
                             "[Card 9]\nName=Too far\n");

    EXPECT_EQ(s.system[0], 100);
    EXPECT_EQ(s.output, -1);  // No third card.
    ASSERT_EQ(s.count, 1u);
    EXPECT_FALSE(s.cards[0].has[0]);
    EXPECT_FALSE(s.cards[0].has[1]);
    EXPECT_FALSE(s.cards[0].has[4]);
}

TEST(MixerSettings, WritesWhatItReads)
{
    mixer_settings s;

    mixer_settings_init(&s);
    s.system[0] = 90;
    s.system[1] = 85;
    s.output    = 1;
    s.count     = 2;
    std::strcpy(s.cards[0].name, "Intel HD Audio, codec 1AF4:0022");
    s.cards[0].has[0]       = true;
    s.cards[0].volume[0][0] = 75;
    s.cards[0].volume[0][1] = 70;
    std::strcpy(s.cards[1].name, "AC'97; codec 8384:7600");
    s.cards[1].has[3]       = true;
    s.cards[1].volume[3][0] = 0;
    s.cards[1].volume[3][1] = 100;

    char   text[2048];
    size_t length = mixer_settings_write(&s, text, sizeof(text));

    ASSERT_GT(length, 0u);

    mixer_settings back = parse(std::string(text, length));

    EXPECT_EQ(back.system[0], 90);
    EXPECT_EQ(back.system[1], 85);
    EXPECT_EQ(back.output, 1);
    EXPECT_EQ(back.input, -1);
    ASSERT_EQ(back.count, 2u);
    EXPECT_STREQ(back.cards[0].name, s.cards[0].name);
    EXPECT_EQ(back.cards[0].volume[0][0], 75);
    EXPECT_EQ(back.cards[0].volume[0][1], 70);
    EXPECT_STREQ(back.cards[1].name, s.cards[1].name);  // A ; in a name stays.
    EXPECT_TRUE(back.cards[1].has[3]);
    EXPECT_EQ(back.cards[1].volume[3][1], 100);
}

TEST(MixerSettings, WriteFailsWhenTooSmall)
{
    mixer_settings s;
    char           text[16];

    mixer_settings_init(&s);
    EXPECT_EQ(mixer_settings_write(&s, text, sizeof(text)), 0u);
}

TEST(MixerSettings, MatchesCardsByNameInOrder)
{
    mixer_settings s       = parse("[Card 1]\nName=HDA\n[Card 2]\nName=AC97\n[Card 3]\nName=hda\n");
    const char    *names[] = {"AC97", "HDA", "HDA", "HDA", "Other"};
    int            card_of[5];

    mixer_settings_match(&s, names, 5, card_of);

    EXPECT_EQ(card_of[0], 1);
    EXPECT_EQ(card_of[1], 0);
    EXPECT_EQ(card_of[2], 2);  // The second HDA takes the next card of that name.
    EXPECT_EQ(card_of[3], -1);
    EXPECT_EQ(card_of[4], -1);
}
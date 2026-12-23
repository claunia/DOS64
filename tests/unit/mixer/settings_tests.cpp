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
    mixer_settings s = parse("[System]\r\nVolume=70,60 ; quieter\r\nOutput=1\r\nInput=0\r\n"
                             "[Card 0]\r\nName=Intel HD Audio, codec 1AF4:0022\r\nMaster=80,80\r\nLine=60\r\n"
                             "[card 1]\r\nname=AC'97, codec 8384:7600\r\nPCM=50,40\r\n");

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
    mixer_settings s = parse("[System]\nVolume=120\nOutput=2\nInput=8\n[Card 0]\nName=X\nMaster=abc\n"
                             "PCM=10,101\nCD=5,\n"
                             "[Card 8]\nName=Too far\n[Card -1]\nName=Before\n");

    EXPECT_EQ(s.system[0], 100);
    EXPECT_EQ(s.output, 2);  // No [Card 2]: the third device, matched when there is one.
    EXPECT_EQ(s.input, -1);  // Beyond the cards MIXER.INI keeps.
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
    mixer_settings s       = parse("[Card 0]\nName=HDA\n[Card 1]\nName=AC97\n[Card 2]\nName=hda\n");
    const char    *names[] = {"AC97", "HDA", "HDA", "HDA", "Other"};
    int            card_of[5];

    mixer_settings_match(&s, names, 5, card_of);

    EXPECT_EQ(card_of[0], 1);
    EXPECT_EQ(card_of[1], 0);
    EXPECT_EQ(card_of[2], 2);  // The second HDA takes the next card of that name.
    EXPECT_EQ(card_of[3], 3);  // No [Card 3] or [Card 4]: the devices there by place, with nothing to set.
    EXPECT_EQ(card_of[4], 4);
}

TEST(MixerSettings, CardsWithoutNamesAreTakenByPlace)
{
    // Only [System], as written by hand: Output=1 is the second device.
    mixer_settings s       = parse("[System]\nOutput=1\nInput=0\n");
    const char    *names[] = {"AC97", "HDA"};
    int            card_of[2];

    EXPECT_EQ(s.output, 1);
    EXPECT_EQ(s.input, 0);
    mixer_settings_match(&s, names, 2, card_of);
    EXPECT_EQ(card_of[0], 0);
    EXPECT_EQ(card_of[1], 1);
}

TEST(MixerSettings, VolumesOfACardWithoutANameGoToTheDeviceAtItsPlace)
{
    mixer_settings s       = parse("[Card 1]\nMaster=40,30\n");
    const char    *names[] = {"AC97", "HDA", "USB"};
    int            card_of[3];

    mixer_settings_match(&s, names, 3, card_of);
    ASSERT_EQ(card_of[1], 1);
    EXPECT_TRUE(s.cards[1].has[0]);
    EXPECT_EQ(s.cards[1].volume[0][0], 40);
    EXPECT_EQ(s.cards[1].volume[0][1], 30);
    EXPECT_EQ(card_of[0], 0);  // Cards 0 and 2 have no section: by place too, with nothing to set.
    EXPECT_EQ(card_of[2], 2);
}

TEST(MixerSettings, NamedCardsAreNotTakenByPlace)
{
    // Card 1 is named and absent: the second device is not it, so Output=1 chooses nothing.
    mixer_settings s       = parse("[System]\nOutput=1\n[Card 0]\nName=HDA\n[Card 1]\nName=USB\n");
    const char    *names[] = {"HDA", "AC97"};
    int            card_of[2];

    mixer_settings_match(&s, names, 2, card_of);
    EXPECT_EQ(card_of[0], 0);
    EXPECT_EQ(card_of[1], -1);
    EXPECT_EQ(s.output, 1);
}

TEST(MixerSettings, ANamedCardIsFoundWhereverItsDeviceIs)
{
    mixer_settings s       = parse("[System]\nOutput=0\n[Card 0]\nName=HDA\n");
    const char    *names[] = {"AC97", "HDA"};
    int            card_of[2];

    mixer_settings_match(&s, names, 2, card_of);
    EXPECT_EQ(card_of[0], -1);  // Card 0 is named, so not the first device by place.
    EXPECT_EQ(card_of[1], 0);   // Card 1 has no section, but the HDA has its card by name.
}

TEST(MixerSettings, OutputBeyondTheDevicesMatchesNone)
{
    mixer_settings s       = parse("[System]\nOutput=2\n");
    const char    *names[] = {"AC97", "HDA"};
    int            card_of[2];

    mixer_settings_match(&s, names, 2, card_of);
    EXPECT_EQ(s.output, 2);
    EXPECT_NE(card_of[0], s.output);
    EXPECT_NE(card_of[1], s.output);
}

TEST(MixerSettings, CardsWithoutNamesAreWrittenWithout)
{
    mixer_settings s;

    mixer_settings_init(&s);
    s.count = 2;
    std::strcpy(s.cards[1].name, "HDA");

    char   text[512];
    size_t length = mixer_settings_write(&s, text, sizeof(text));
    auto   out    = std::string(text, length);

    EXPECT_EQ(out.find("Name=\r\n"), std::string::npos);
    EXPECT_NE(out.find("[Card 1]\r\nName=HDA\r\n"), std::string::npos);
}

TEST(MixerSettings, OutputZeroChoosesTheFirstDevice)
{
    mixer_settings s       = parse("[System]\nOutput=0\nInput=0\n");
    const char    *names[] = {"HDA", "AC97"};
    int            card_of[2];

    EXPECT_EQ(s.output, 0);
    EXPECT_EQ(s.input, 0);
    mixer_settings_match(&s, names, 2, card_of);
    EXPECT_EQ(card_of[0], s.output);
    EXPECT_NE(card_of[1], s.output);
}

TEST(MixerSettings, CardOneWithoutANameIsTheSecondDevice)
{
    mixer_settings s       = parse("[System]\nOutput=1\n[Card 1]\nMaster=30,20\n");
    const char    *names[] = {"HDA", "AC97"};
    int            card_of[2];

    ASSERT_EQ(s.count, 2u);
    mixer_settings_match(&s, names, 2, card_of);
    ASSERT_EQ(card_of[1], 1);
    EXPECT_EQ(card_of[1], s.output);
    EXPECT_TRUE(s.cards[1].has[0]);
    EXPECT_EQ(s.cards[1].volume[0][0], 30);
    EXPECT_EQ(s.cards[1].volume[0][1], 20);
    EXPECT_FALSE(s.cards[0].has[0]);  // Card 0 has no section: the first device, with nothing to set.
}

TEST(MixerSettings, CardsAreWrittenFromZero)
{
    mixer_settings s;

    mixer_settings_init(&s);
    s.output = 1;
    s.input  = 0;
    s.count  = 2;
    std::strcpy(s.cards[0].name, "HDA");
    std::strcpy(s.cards[1].name, "AC97");

    char   text[512];
    size_t length = mixer_settings_write(&s, text, sizeof(text));
    auto   out    = std::string(text, length);

    EXPECT_NE(out.find("Output=1\r\nInput=0\r\n"), std::string::npos);
    EXPECT_NE(out.find("[Card 0]\r\nName=HDA\r\n"), std::string::npos);
    EXPECT_NE(out.find("[Card 1]\r\nName=AC97\r\n"), std::string::npos);
    EXPECT_EQ(out.find("[Card 2]"), std::string::npos);
}
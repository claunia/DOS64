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
 * @file ansi_tests.cpp
 * @brief Tests of lib/ansi: the actions ANSI escape sequences give.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <ansi/parser.h>

namespace
{
// Feeds @p text, written with @p attribute, and returns every action that is not ANSI_NONE.
std::vector<ansi_action> Feed(ansi_parser &parser, const std::string &text, uint8_t attribute = 0x07)
{
    std::vector<ansi_action> actions;

    for(unsigned char c : text)
    {
        ansi_action action;

        if(ansi_feed(&parser, c, attribute, &action))
        {
            if(action.kind != ANSI_NONE) actions.push_back(action);

            ansi_pending(&parser, &action);
        }

        if(action.kind != ANSI_NONE)
        {
            actions.push_back(action);

            if(action.kind == ANSI_ATTRIBUTE) attribute = (uint8_t)action.a;
        }
    }

    return actions;
}

std::string Shown(const std::vector<ansi_action> &actions)
{
    std::string text;

    for(const ansi_action &action : actions)
        if(action.kind == ANSI_SHOW) text += (char)action.a;

    return text;
}

ansi_action Last(const std::vector<ansi_action> &actions) { return actions.empty() ? ansi_action{} : actions.back(); }
}  // namespace

TEST(Ansi, PlainTextShows)
{
    ansi_parser parser;
    ansi_init(&parser);

    EXPECT_EQ(Shown(Feed(parser, "Hello\r\n")), "Hello\r\n");
    EXPECT_TRUE(ansi_idle(&parser));
}

TEST(Ansi, ColoursBecomeAttributes)
{
    ansi_parser parser;
    ansi_init(&parser);

    // Red foreground, then bold, then a blue background, then reset.
    EXPECT_EQ(Last(Feed(parser, "\x1b[31m")).a, 0x04);
    EXPECT_EQ(Last(Feed(parser, "\x1b[1m", 0x04)).a, 0x0C);
    EXPECT_EQ(Last(Feed(parser, "\x1b[44m", 0x0C)).a, 0x1C);
    EXPECT_EQ(Last(Feed(parser, "\x1b[0m", 0x1C)).a, 0x07);
    EXPECT_EQ(Last(Feed(parser, "\x1b[m", 0x1C)).a, 0x07);
    EXPECT_EQ(Last(Feed(parser, "\x1b[1;32;45m")).a, 0x5A);
}

TEST(Ansi, BrightAndDefaultColours)
{
    ansi_parser parser;
    ansi_init(&parser);

    EXPECT_EQ(Last(Feed(parser, "\x1b[93m")).a, 0x0E);
    EXPECT_EQ(Last(Feed(parser, "\x1b[104m", 0x0E)).a, 0x9E);
    EXPECT_EQ(Last(Feed(parser, "\x1b[39;49m", 0x9E)).a, 0x8F);
    EXPECT_EQ(Last(Feed(parser, "\x1b[22;25m", 0x8F)).a, 0x07);
    EXPECT_EQ(Last(Feed(parser, "\x1b[38;5;9m")).a, 0x0C);
}

TEST(Ansi, ReverseAndConcealUndo)
{
    ansi_parser parser;
    ansi_init(&parser);

    EXPECT_EQ(Last(Feed(parser, "\x1b[33;44m")).a, 0x16);
    EXPECT_EQ(Last(Feed(parser, "\x1b[7m", 0x16)).a, 0x61);
    EXPECT_EQ(Last(Feed(parser, "\x1b[27m", 0x61)).a, 0x16);
    EXPECT_EQ(Last(Feed(parser, "\x1b[8m", 0x16)).a, 0x11);
    EXPECT_EQ(Last(Feed(parser, "\x1b[28m", 0x11)).a, 0x16);
}

TEST(Ansi, StartsFromAnAttributeSomeoneElseSet)
{
    ansi_parser parser;
    ansi_init(&parser);

    Feed(parser, "\x1b[31m");

    // A program set 0x1E itself since: bold keeps its colours.
    EXPECT_EQ(Last(Feed(parser, "\x1b[5m", 0x1E)).a, 0x9E);
}

TEST(Ansi, CursorPositions)
{
    ansi_parser parser;
    ansi_init(&parser);

    ansi_action action = Last(Feed(parser, "\x1b[5;10H"));
    EXPECT_EQ(action.kind, ANSI_CURSOR_TO);
    EXPECT_EQ(action.a, 9);
    EXPECT_EQ(action.b, 4);

    action = Last(Feed(parser, "\x1b[H"));
    EXPECT_EQ(action.a, 0);
    EXPECT_EQ(action.b, 0);

    action = Last(Feed(parser, "\x1b[;7f"));
    EXPECT_EQ(action.a, 6);
    EXPECT_EQ(action.b, 0);
}

TEST(Ansi, CursorMoves)
{
    ansi_parser parser;
    ansi_init(&parser);

    struct
    {
        const char *sequence;
        int32_t     a, b;
    } moves[] = {
        {  "\x1b[A",   0, -1},
        { "\x1b[3B",   0,  3},
        { "\x1b[0C",   1,  0},
        {"\x1b[12D", -12,  0}
    };

    for(const auto &move : moves)
    {
        ansi_action action = Last(Feed(parser, move.sequence));
        EXPECT_EQ(action.kind, ANSI_CURSOR_BY) << move.sequence + 1;
        EXPECT_EQ(action.a, move.a) << move.sequence + 1;
        EXPECT_EQ(action.b, move.b) << move.sequence + 1;
    }

    EXPECT_EQ(Last(Feed(parser, "\x1b[s")).kind, ANSI_SAVE_CURSOR);
    EXPECT_EQ(Last(Feed(parser, "\x1b[u")).kind, ANSI_RESTORE_CURSOR);
}

TEST(Ansi, ErasesAndReports)
{
    ansi_parser parser;
    ansi_init(&parser);

    ansi_action action = Last(Feed(parser, "\x1b[2J"));
    EXPECT_EQ(action.kind, ANSI_ERASE_DISPLAY);
    EXPECT_EQ(action.a, 2);

    action = Last(Feed(parser, "\x1b[K"));
    EXPECT_EQ(action.kind, ANSI_ERASE_LINE);
    EXPECT_EQ(action.a, 0);

    EXPECT_EQ(Last(Feed(parser, "\x1b[6n")).kind, ANSI_REPORT_CURSOR);
    EXPECT_TRUE(Feed(parser, "\x1b[5n").empty());
}

TEST(Ansi, Modes)
{
    ansi_parser parser;
    ansi_init(&parser);

    ansi_action action = Last(Feed(parser, "\x1b[=7h"));
    EXPECT_EQ(action.kind, ANSI_SET_MODE);
    EXPECT_EQ(action.a, 7);

    action = Last(Feed(parser, "\x1b[?7l"));
    EXPECT_EQ(action.kind, ANSI_RESET_MODE);
    EXPECT_EQ(action.a, 7);
}

TEST(Ansi, UnknownSequencesAndKeyReassignmentsAreDropped)
{
    ansi_parser parser;
    ansi_init(&parser);

    EXPECT_EQ(Shown(Feed(parser, "a\x1b[1;2zb")), "ab");
    EXPECT_EQ(Shown(Feed(parser, "c\x1b[0;68;\"dir m;x\";13pd")), "cd");
    EXPECT_TRUE(ansi_idle(&parser));
}

TEST(Ansi, LoneEscapeShowsWithWhatFollows)
{
    ansi_parser parser;
    ansi_init(&parser);

    EXPECT_EQ(Shown(Feed(parser, "a\x1bxb")), "a\x1bxb");

    // An ESC after ESC starts the sequence: the first one shows.
    std::vector<ansi_action> actions = Feed(parser, "\x1b\x1b[31m");
    EXPECT_EQ(Shown(actions), "\x1b");
    EXPECT_EQ(Last(actions).kind, ANSI_ATTRIBUTE);
}

TEST(Ansi, ControlCharactersActInsideSequences)
{
    ansi_parser parser;
    ansi_init(&parser);

    std::vector<ansi_action> actions = Feed(parser, "\x1b[3\r1m");
    EXPECT_EQ(Shown(actions), "\r");
    EXPECT_EQ(Last(actions).a, 0x04);
}

TEST(Ansi, LargeParametersAreHeld)
{
    ansi_parser parser;
    ansi_init(&parser);

    ansi_action action = Last(Feed(parser, "\x1b[99999;1H"));
    EXPECT_EQ(action.kind, ANSI_CURSOR_TO);
    EXPECT_EQ(action.b, 65534);
}
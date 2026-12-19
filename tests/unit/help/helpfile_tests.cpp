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
 * @file helpfile_tests.cpp
 * @brief Tests of HELP.HLP's reader (apps/help/helpfile.c).
 */

extern "C"
{
#include "helpfile.h"
}

#include <gtest/gtest.h>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
const char sample[] = "DOS64 HELP 1\r\n"
                      ".topic CD CHDIR\r\n"
                      ".title CD (CHDIR)\r\n"
                      "Changes the directory.\r\n"
                      "See <DIR>, and SORT << IN.TXT.\r\n"
                      ".page Notes\r\n"
                      "..BAT files too.\r\n"
                      ".page Examples\r\n"
                      "  CD \\DOS64\r\n"
                      ".topic DIR\r\n"
                      ".title DIR\r\n"
                      "Lists files; <CD> and <CHDIR>.\r\n";

bool load(help_book *book)
{
    char *text = static_cast<char *>(malloc(sizeof(sample)));

    memcpy(text, sample, sizeof(sample));
    return help_parse(text, sizeof(sample) - 1, book);
}
}  // namespace

TEST(HelpFile, ReadsTopicsAndPages)
{
    help_book book;

    ASSERT_TRUE(load(&book));
    ASSERT_EQ(book.topic_count, 2u);

    const help_topic *cd = help_find(&book, "chdir");

    ASSERT_NE(cd, nullptr);
    EXPECT_STREQ(cd->title, "CD (CHDIR)");
    ASSERT_EQ(cd->page_count, 3u);
    EXPECT_STREQ(cd->pages[0].name, "");
    EXPECT_EQ(cd->pages[0].count, 2u);
    EXPECT_STREQ(cd->pages[1].name, "Notes");
    EXPECT_STREQ(cd->pages[2].name, "Examples");
    EXPECT_EQ(help_find(&book, "CD"), cd);
    EXPECT_EQ(help_index(&book, help_find(&book, "DIR")), 1u);
    EXPECT_EQ(help_find(&book, "NOPE"), nullptr);

    help_free(&book);
}

TEST(HelpFile, RendersLinksAndEscapes)
{
    help_book book;
    char      line[HELP_LINE_MAX];
    help_link links[HELP_LINKS];

    ASSERT_TRUE(load(&book));

    const help_topic *cd = help_find(&book, "CD");

    ASSERT_EQ(help_render(&book, cd->pages[0].first + 1, line, links), 1u);
    EXPECT_STREQ(line, "See <DIR>, and SORT < IN.TXT.");
    EXPECT_EQ(links[0].column, 4);
    EXPECT_EQ(links[0].width, 5);
    EXPECT_STREQ(links[0].target, "DIR");

    help_render(&book, cd->pages[1].first, line, links);
    EXPECT_STREQ(line, ".BAT files too.");

    const help_topic *dir = help_find(&book, "DIR");

    ASSERT_EQ(help_render(&book, dir->pages[0].first, line, links), 2u);
    EXPECT_STREQ(links[1].target, "CHDIR");

    help_free(&book);
}

TEST(HelpFile, RefusesOtherFiles)
{
    help_book book;
    char     *text = static_cast<char *>(malloc(16));

    memcpy(text, "not a help file", 16);
    EXPECT_FALSE(help_parse(text, 15, &book));
}
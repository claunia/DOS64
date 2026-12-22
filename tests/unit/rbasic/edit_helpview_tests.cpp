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
 * @file edit_helpview_tests.cpp
 * @brief The help window's model: the cursor, the links, the way back and copying, as QBasic 1.1's help window was
 *        measured to move them (D336).
 */

#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "ref_helpers.h"

extern "C"
{
#include "edit/helpview.h"
}

using rbref_test::generated;
using rbref_test::read_file;

namespace
{
struct FileDeleter
{
    void operator()(rbh_file *f) const { rbh_close(f); }
};

using File = std::unique_ptr<rbh_file, FileDeleter>;

File open_generated()
{
    const auto &g = generated();
    if(g.status != 0) return nullptr;
    std::string data = read_file(g.help_file());
    return File(rbh_open(data.data(), data.size()));
}

/** A help window of 78 columns and 19 rows, as QBasic's on 25 rows, on a topic. */
struct Window
{
    rbe_help h;

    Window(const rbh_file *f, int topic)
    {
        rbe_help_init(&h, f, 78);
        h.rows = 19;
        EXPECT_TRUE(rbe_help_show(&h, topic));
    }

    ~Window() { rbe_help_free(&h); }

    std::string title() const { return rbh_title(h.file, rbe_help_topic(&h)); }

    std::string row(int r) const
    {
        std::string s((const char *)h.page->text + r * h.page->width, h.page->width);
        return s.substr(0, s.find_last_not_of(' ') + 1);
    }
};
}  // namespace

TEST(EditHelp, ATopicStartsAtItsTopOnItsFirstLink)
{
    File f = open_generated();
    ASSERT_TRUE(f);
    Window w(f.get(), rbh_find(f.get(), "PRINT"));
    // QBasic 1.1: the cursor on "Contents", the bar's first link, after its arrow.
    EXPECT_EQ(w.h.top, 0);
    EXPECT_EQ(w.h.row, 0);
    EXPECT_EQ(w.h.col, 3);
    EXPECT_EQ(rbe_help_target(&w.h), rbh_special(f.get(), RBH_CONTENTS));
}

TEST(EditHelp, TabGoesFromLinkToLink)
{
    File f = open_generated();
    ASSERT_TRUE(f);
    Window w(f.get(), rbh_find(f.get(), "PRINT"));
    ASSERT_TRUE(rbe_help_tab(&w.h, false));
    EXPECT_EQ(w.h.col, 15) << "on Index";
    ASSERT_TRUE(rbe_help_tab(&w.h, false));
    EXPECT_EQ(w.h.col, 24) << "on Back";
    EXPECT_EQ(rbe_help_target(&w.h), RBH_TARGET_BACK);
    ASSERT_TRUE(rbe_help_tab(&w.h, true));
    EXPECT_EQ(w.h.col, 15) << "Shift+Tab: back on Index";
    ASSERT_TRUE(rbe_help_tab(&w.h, true));
    ASSERT_TRUE(rbe_help_tab(&w.h, true));
    EXPECT_GT(w.h.row, 0) << "Shift+Tab before the first link goes round to the last";
}

TEST(EditHelp, FollowingALinkAndComingBack)
{
    File f = open_generated();
    ASSERT_TRUE(f);
    int    print = rbh_find(f.get(), "PRINT");
    Window w(f.get(), print);
    EXPECT_FALSE(rbe_help_back(&w.h)) << "nothing seen before";
    rbe_help_tab(&w.h, false);
    ASSERT_TRUE(rbe_help_follow(&w.h));
    EXPECT_EQ(rbe_help_topic(&w.h), rbh_special(f.get(), RBH_INDEX));
    EXPECT_EQ(w.h.col, 3);

    // In the index, a letter goes to the next keyword that starts with it.
    ASSERT_TRUE(rbe_help_letter(&w.h, 'p'));
    EXPECT_EQ(w.row(w.h.row)[w.h.col], 'P');
    EXPECT_EQ(w.h.top, w.h.row - 5) << "on the window's sixth row, under the letter's box, as QBasic 1.1 shows it";
    int first = w.h.row * 100 + w.h.col;
    ASSERT_TRUE(rbe_help_letter(&w.h, 'P'));
    EXPECT_NE(w.h.row * 100 + w.h.col, first) << "the next one";
    ASSERT_TRUE(rbe_help_follow(&w.h));
    EXPECT_NE(rbe_help_topic(&w.h), rbh_special(f.get(), RBH_INDEX));

    // Alt+F1 goes back, each topic from its top, as QBasic does.
    ASSERT_TRUE(rbe_help_back(&w.h));
    EXPECT_EQ(rbe_help_topic(&w.h), rbh_special(f.get(), RBH_INDEX));
    EXPECT_EQ(w.h.top, 0);
    ASSERT_TRUE(rbe_help_back(&w.h));
    EXPECT_EQ(rbe_help_topic(&w.h), print);
    EXPECT_FALSE(rbe_help_back(&w.h));

    // The bar's Back link goes back as Alt+F1 does.
    rbe_help_show(&w.h, rbh_find(f.get(), "CLS"));
    rbe_help_tab(&w.h, false);
    rbe_help_tab(&w.h, false);
    ASSERT_TRUE(rbe_help_follow(&w.h));
    EXPECT_EQ(rbe_help_topic(&w.h), print);
}

TEST(EditHelp, AWordOfTheTextIsLookedUp)
{
    File f = open_generated();
    ASSERT_TRUE(f);
    Window w(f.get(), rbh_find(f.get(), "CLS"));
    for(int r = 2; r < w.h.page->rows; r++)
    {
        size_t at = w.row(r).find("CLS");
        if(at == std::string::npos || rbh_page_link_at(w.h.page, r, (int)at) >= 0) continue;
        rbe_help_goto(&w.h, r, (int)at + 1, false);
        EXPECT_EQ(rbe_help_target(&w.h), rbh_find(f.get(), "CLS")) << w.row(r);
        return;
    }
    FAIL() << "CLS's topic names CLS outside a link";
}

TEST(EditHelp, PagesAndTheCursor)
{
    File f = open_generated();
    ASSERT_TRUE(f);
    Window w(f.get(), rbh_special(f.get(), RBH_INDEX));
    ASSERT_GT(w.h.page->rows, 40);
    rbe_help_page(&w.h, 1, false);
    EXPECT_EQ(w.h.top, 19) << "PgDn: a window's rows";
    EXPECT_EQ(w.h.row, 19) << "the cursor keeps its place in the window";
    rbe_help_page(&w.h, -1, false);
    EXPECT_EQ(w.h.top, 0);
    EXPECT_EQ(w.h.row, 0);
    rbe_help_move(&w.h, 25, 0, false);
    EXPECT_EQ(w.h.row, 25);
    EXPECT_EQ(w.h.top, 7) << "the window follows the cursor down";
    rbe_help_move(&w.h, -100, -100, false);
    EXPECT_EQ(w.h.row, 0);
    EXPECT_EQ(w.h.col, 0);
    rbe_help_page(&w.h, 1000, false);
    EXPECT_EQ(w.h.top, w.h.page->rows - 19) << "the last page fills the window";
}

TEST(EditHelp, CopyingAnExample)
{
    File f = open_generated();
    ASSERT_TRUE(f);
    Window w(f.get(), rbh_find(f.get(), "CLS"));
    int    example = -1;
    for(int r = 0; r < w.h.page->rows && example < 0; r++)
        if(w.row(r).find("Example") == 0) example = r + 1;
    ASSERT_GT(example, 0);
    size_t len = 0;
    EXPECT_EQ(rbe_help_copy(&w.h, &len), nullptr) << "nothing selected";

    // Shift+Down twice: two whole rows, as QBasic selects them.
    rbe_help_goto(&w.h, example, 5, false);
    rbe_help_move(&w.h, 2, 0, true);
    EXPECT_TRUE(rbe_help_selected(&w.h, example, 0));
    EXPECT_TRUE(rbe_help_selected(&w.h, example + 2, 77));
    EXPECT_FALSE(rbe_help_selected(&w.h, example + 3, 0));
    char *text = rbe_help_copy(&w.h, &len);
    ASSERT_NE(text, nullptr);
    std::string copied(text, len);
    free(text);
    EXPECT_EQ(copied, w.row(example) + "\n" + w.row(example + 1) + "\n" + w.row(example + 2) + "\n");

    // Within a row: its columns, the links' arrows left out.
    rbe_help_goto(&w.h, 0, 2, false);
    rbe_help_goto(&w.h, 0, 12, true);
    text = rbe_help_copy(&w.h, &len);
    ASSERT_NE(text, nullptr);
    EXPECT_EQ(std::string(text, len), "Contents");
    free(text);
    rbe_help_move(&w.h, 0, 1, false);
    EXPECT_FALSE(w.h.marking) << "a move without Shift ends the selection";
}
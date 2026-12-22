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
 * @file help_engine.cpp
 * @brief The help engine on RBASIC.HLP as the generator makes it: topics found by name and by the word under the
 *        cursor, laid out as QBasic 1.1 lays out its help, links, Tab, letters and the way back (D333).
 *
 * RBREF_SHOW, when set to a name, prints that topic as the help window shows it at 78 columns, ◄ and ► for the
 * markers, so that a topic's writer can see it.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "ref_helpers.h"

extern "C"
{
#include "help/help.h"
}

using rbref_test::generated;
using rbref_test::read_file;

namespace
{
struct FileDeleter
{
    void operator()(rbh_file *f) const { rbh_close(f); }
};

struct PageDeleter
{
    void operator()(rbh_page *p) const { rbh_page_free(p); }
};

using File = std::unique_ptr<rbh_file, FileDeleter>;
using Page = std::unique_ptr<rbh_page, PageDeleter>;

File open_generated()
{
    const auto &g = generated();
    if(g.status != 0) return nullptr;
    std::string data = read_file(g.help_file());
    return File(rbh_open(data.data(), data.size()));
}

/** A row as UTF-8, the markers and the box characters the help uses shown as themselves. */
std::string row_text(const rbh_page *p, int row)
{
    std::string out;
    for(int c = 0; c < p->width; c++)
    {
        uint8_t ch = p->text[row * p->width + c];
        switch(ch)
        {
            case 0x10:
                out += "\u25BA";
                break;
            case 0x11:
                out += "\u25C4";
                break;
            case 0xFE:
                out += "\u25A0";
                break;
            case 0xC4:
                out += "\u2500";
                break;
            case 0xCD:
                out += "\u2550";
                break;
            case 0xC9:
                out += "\u2554";
                break;
            case 0xBB:
                out += "\u2557";
                break;
            case 0xC8:
                out += "\u255A";
                break;
            case 0xBC:
                out += "\u255D";
                break;
            case 0xB9:
                out += "\u2563";
                break;
            case 0xBA:
                out += "\u2551";
                break;
            default:
                out += ch >= 32 && ch < 127 ? static_cast<char>(ch) : '?';
        }
    }
    while(!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string lookup(const rbh_file *f, const std::string &line, int col)
{
    int t = rbh_lookup_at(f, line.data(), static_cast<int>(line.size()), col);
    return t < 0 ? "" : rbh_title(f, t);
}
}  // namespace

TEST(HelpFile, Opens)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr) << generated().messages;
    EXPECT_GT(rbh_topics(f.get()), 4);
    EXPECT_STREQ(rbh_title(f.get(), rbh_special(f.get(), RBH_CONTENTS)), "Table of Contents");
    EXPECT_STREQ(rbh_title(f.get(), rbh_special(f.get(), RBH_INDEX)), "Index");
    EXPECT_STREQ(rbh_title(f.get(), rbh_special(f.get(), RBH_USING_HELP)), "Using Help");
}

TEST(HelpFile, RefusesWhatIsNotOne)
{
    EXPECT_EQ(rbh_open("RBHLP1", 6), nullptr);
    std::string data = read_file(generated().help_file());
    ASSERT_GT(data.size(), 64u);
    EXPECT_EQ(rbh_open(data.data(), 40), nullptr);
    std::string bad = data;
    bad[0]          = 'X';
    EXPECT_EQ(rbh_open(bad.data(), bad.size()), nullptr);
    bad     = data;
    bad[16] = static_cast<char>(0xFF);  // the topics' table past the end
    bad[17] = static_cast<char>(0xFF);
    bad[18] = static_cast<char>(0xFF);
    EXPECT_EQ(rbh_open(bad.data(), bad.size()), nullptr);
}

TEST(HelpFile, FindsByName)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    EXPECT_STREQ(rbh_title(f.get(), rbh_find(f.get(), "abs")), "ABS Function");
    EXPECT_STREQ(rbh_title(f.get(), rbh_find(f.get(), " ABS ")), "ABS Function");
    EXPECT_EQ(rbh_find(f.get(), "NOSUCHWORD"), -1);
    EXPECT_EQ(rbh_find(f.get(), ""), -1);
    EXPECT_TRUE(rbh_is_keyword(f.get(), rbh_find(f.get(), "ABS")));
    EXPECT_FALSE(rbh_is_keyword(f.get(), rbh_find(f.get(), "INDEX")));
}

TEST(HelpFile, NextAndPreviousGoRound)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    int n = rbh_topics(f.get());
    EXPECT_EQ(rbh_next(f.get(), n - 1), 0);
    EXPECT_EQ(rbh_prev(f.get(), 0), n - 1);
    EXPECT_EQ(rbh_next(f.get(), 0), 1);
    EXPECT_EQ(rbh_prev(f.get(), 1), 0);
    EXPECT_EQ(rbh_special(f.get(), RBH_CONTENTS), 0) << "the contents come first, as Ctrl+F1 goes from them";
}

TEST(HelpLookup, TheWordUnderTheCursor)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    const rbh_file *h = f.get();
    EXPECT_EQ(lookup(h, "x = ABS(y)", 4), "ABS Function");
    EXPECT_EQ(lookup(h, "x = ABS(y)", 6), "ABS Function");
    EXPECT_EQ(lookup(h, "x = abs(y)", 7), "ABS Function") << "on the parenthesis just past the word: that word";
    EXPECT_EQ(lookup(h, "x = ABS", 7), "ABS Function") << "the cursor just past the word";
    EXPECT_EQ(lookup(h, "x = ABS(y)", 8), "") << "a variable is the IDE's symbol help";
    EXPECT_EQ(lookup(h, "", 0), "");
    EXPECT_EQ(lookup(h, "   ", 1), "");
}

TEST(HelpLayout, TheBarAndTheRuleAsQBasic)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    Page p(rbh_layout(f.get(), rbh_find(f.get(), "ABS"), 78));
    ASSERT_NE(p, nullptr);
    ASSERT_GT(p->rows, 3);
    EXPECT_EQ(row_text(p.get(), 0), "  \u25C4Contents\u25BA  \u25C4Index\u25BA  \u25C4Back\u25BA");
    std::string rule;
    for(int i = 0; i < 78; i++) rule += "\u2500";
    EXPECT_EQ(row_text(p.get(), 1), rule);
    ASSERT_GE(p->links, 3);
    EXPECT_EQ(p->link[0].row, 0);
    EXPECT_EQ(p->link[0].col, 2);
    EXPECT_EQ(p->link[0].width, 10);
    EXPECT_EQ(p->link[0].target, rbh_special(f.get(), RBH_CONTENTS));
    EXPECT_EQ(p->link[1].col, 14);
    EXPECT_EQ(p->link[1].target, rbh_special(f.get(), RBH_INDEX));
    EXPECT_EQ(p->link[2].col, 23);
    EXPECT_EQ(p->link[2].target, RBH_TARGET_BACK);
    EXPECT_EQ(p->cls[2], RBH_C_MARKER);
    EXPECT_EQ(p->cls[3], RBH_C_LINK);
    EXPECT_EQ(p->cls[0], RBH_C_TEXT);
    EXPECT_EQ(rbh_page_link_at(p.get(), 0, 5), 0);
    EXPECT_EQ(rbh_page_link_at(p.get(), 0, 12), -1);
    EXPECT_EQ(rbh_page_link_at(p.get(), 0, 15), 1);
}

TEST(HelpLayout, WrapsToTheWidth)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    for(int width : {20, 40, 78, 132})
    {
        Page p(rbh_layout(f.get(), rbh_find(f.get(), "USING HELP"), width));
        ASSERT_NE(p, nullptr);
        for(int r = 0; r < p->rows; r++)
        {
            std::string row = row_text(p.get(), r);
            EXPECT_EQ(row.find("\u25C4 "), std::string::npos) << "a link starts with its text: " << row;
        }
        for(int i = 0; i < p->links; i++)
        {
            const rbh_link &l = p->link[i];
            EXPECT_LE(l.col + l.width, width);
            EXPECT_EQ(p->text[l.row * width + l.col], 0x11);
        }
    }
    EXPECT_EQ(rbh_layout(f.get(), 0, 10), nullptr);
    EXPECT_EQ(rbh_layout(f.get(), -1, 78), nullptr);
}

TEST(HelpLayout, TabAndLetters)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    Page p(rbh_layout(f.get(), rbh_find(f.get(), "USING HELP"), 78));
    ASSERT_NE(p, nullptr);
    ASSERT_GE(p->links, 4);
    EXPECT_EQ(rbh_page_tab(p.get(), 0, 0, false), 0);
    EXPECT_EQ(rbh_page_tab(p.get(), 0, 2, false), 1);
    EXPECT_EQ(rbh_page_tab(p.get(), 0, 2, true), p->links - 1) << "Shift+Tab before the first goes round";
    EXPECT_EQ(rbh_page_tab(p.get(), p->link[p->links - 1].row, p->link[p->links - 1].col, false), 0);
    EXPECT_EQ(rbh_page_tab(p.get(), 0, 14, true), 0);
    EXPECT_EQ(rbh_page_letter(p.get(), 0, 0, 'i'), 1);
    EXPECT_EQ(rbh_page_letter(p.get(), 0, 0, 'b'), 2);
    EXPECT_EQ(rbh_page_letter(p.get(), 0, 0, 'z'), -1);
}

TEST(HelpLayout, TheIndexHasALetterForEachKeyword)
{
    File f = open_generated();
    ASSERT_NE(f, nullptr);
    Page p(rbh_layout(f.get(), rbh_special(f.get(), RBH_INDEX), 78));
    ASSERT_NE(p, nullptr);
    ASSERT_GE(p->letter[0], 0);
    std::string a = row_text(p.get(), p->letter[0]);
    EXPECT_NE(a.find("\u2563 A \u2551"), std::string::npos) << a;
    EXPECT_EQ(a.find("\u2563"), 66u * 3) << "the box ends 7 columns from the edge, as QBasic's";
    int abs = rbh_page_letter(p.get(), 0, 0, 'A');
    ASSERT_GE(abs, 0);
    EXPECT_EQ(p->link[abs].target, rbh_find(f.get(), "ABS"));
}

TEST(HelpHistory, BackGoesThroughTwenty)
{
    rbh_history h;
    rbh_history_clear(&h);
    rbh_place p;
    EXPECT_FALSE(rbh_history_back(&h, &p));
    for(int i = 0; i < 25; i++) rbh_history_push(&h, rbh_place{i, i, 0, 0});
    for(int i = 24; i >= 5; i--)
    {
        ASSERT_TRUE(rbh_history_back(&h, &p));
        EXPECT_EQ(p.topic, i);
        EXPECT_EQ(p.top, i);
    }
    EXPECT_FALSE(rbh_history_back(&h, &p));
}

TEST(HelpShow, Topic)
{
    const char *name = std::getenv("RBREF_SHOW");
    if(!name) GTEST_SKIP() << "RBREF_SHOW names the topic to show";
    File f = open_generated();
    ASSERT_NE(f, nullptr) << generated().messages;
    int t = rbh_find(f.get(), name);
    ASSERT_GE(t, 0) << name;
    Page p(rbh_layout(f.get(), t, 78));
    ASSERT_NE(p, nullptr);
    std::printf("HELP: %s\n", rbh_title(f.get(), t));
    for(int r = 0; r < p->rows; r++) std::printf("|%s\n", row_text(p.get(), r).c_str());
}
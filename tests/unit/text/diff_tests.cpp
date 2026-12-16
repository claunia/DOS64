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
 * @file diff_tests.cpp
 * @brief Unit tests for FC's comparisons in lib/text.
 */

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <text/diff.h>

namespace
{
struct Compared
{
    int         result;
    std::string output;
};

std::vector<text_line> lines_of(const std::vector<std::string> &in)
{
    std::vector<text_line> lines;

    for(const auto &s : in) lines.push_back({s.data(), s.size()});

    return lines;
}

struct Context
{
    const fc_text    *a, *b;
    const fc_options *options;
    std::string       out;
};

void write_out(void *context, const char *text, size_t length)
{ static_cast<Context *>(context)->out.append(text, length); }

void on_hunk(void *context, const fc_hunk *hunk)
{
    auto *c = static_cast<Context *>(context);

    fc_write_hunk(hunk, c->a, c->b, "A", "B", c->options, write_out, c);
}

Compared compare(const std::vector<std::string> &a, const std::vector<std::string> &b, fc_options options = {})
{
    auto    la = lines_of(a), lb = lines_of(b);
    fc_text ta, tb;

    EXPECT_TRUE(fc_prepare(&ta, la.data(), la.size(), &options));
    EXPECT_TRUE(fc_prepare(&tb, lb.data(), lb.size(), &options));

    Context c{&ta, &tb, &options, ""};
    int     result = fc_compare_text(&ta, &tb, &options, on_hunk, &c);

    fc_text_free(&ta);
    fc_text_free(&tb);

    return {result, c.out};
}
}  // namespace

TEST(TextDiff, Same)
{
    auto r = compare({"a", "b"}, {"a", "b"});

    EXPECT_EQ(r.result, FC_SAME);
    EXPECT_EQ(r.output, "");
    EXPECT_EQ(compare({}, {}).result, FC_SAME);
}

TEST(TextDiff, ChangedLine)
{
    auto r = compare({"a", "b", "c", "d"}, {"a", "x", "c", "d"});

    EXPECT_EQ(r.result, FC_DIFFERENT);
    EXPECT_EQ(r.output, "***** A\na\nb\nc\n***** B\na\nx\nc\n*****\n\n");
}

TEST(TextDiff, InsertedAndDeleted)
{
    auto r = compare({"1", "2", "3", "4", "5"}, {"1", "2", "new", "3", "4", "5"});

    EXPECT_EQ(r.output, "***** A\n2\n3\n***** B\n2\nnew\n3\n*****\n\n");

    r = compare({"1", "2", "3", "4", "5"}, {"1", "3", "4", "5"});
    EXPECT_EQ(r.output, "***** A\n1\n2\n3\n***** B\n1\n3\n*****\n\n");
}

TEST(TextDiff, Ends)
{
    // At the start there is no line before; at the end none after.
    auto r = compare({"x", "b", "c"}, {"y", "b", "c"});

    EXPECT_EQ(r.output, "***** A\nx\nb\n***** B\ny\nb\n*****\n\n");

    r = compare({"a", "b"}, {"a", "b", "c", "d"});
    EXPECT_EQ(r.output, "***** A\nb\n***** B\nb\nc\nd\n*****\n\n");

    r = compare({"a", "b", "c"}, {"a", "b", "z"});
    EXPECT_EQ(r.output, "***** A\nb\nc\n***** B\nb\nz\n*****\n\n");
}

TEST(TextDiff, TwoSets)
{
    auto r = compare({"1", "2", "3", "4", "5", "6", "7", "8"}, {"1", "X", "3", "4", "5", "6", "Y", "8"});

    EXPECT_EQ(r.output, "***** A\n1\n2\n3\n***** B\n1\nX\n3\n*****\n\n"
                        "***** A\n6\n7\n8\n***** B\n6\nY\n8\n*****\n\n");
}

TEST(TextDiff, ResyncLines)
{
    // With one line needed, the lone matching "3" resynchronises; with two (the default) it does not.
    std::vector<std::string> a = {"1", "a", "3", "b", "5", "6"}, b = {"1", "x", "3", "y", "5", "6"};
    fc_options               o = {};

    o.resync = 1;
    EXPECT_EQ(compare(a, b, o).output, "***** A\n1\na\n3\n***** B\n1\nx\n3\n*****\n\n"
                                       "***** A\n3\nb\n5\n***** B\n3\ny\n5\n*****\n\n");
    EXPECT_EQ(compare(a, b).output, "***** A\n1\na\n3\nb\n5\n***** B\n1\nx\n3\ny\n5\n*****\n\n");
}

TEST(TextDiff, ResyncFails)
{
    std::vector<std::string> a, b;

    for(int i = 0; i < 10; i++)
    {
        a.push_back("a" + std::to_string(i));
        b.push_back("b" + std::to_string(i));
    }

    a.push_back("same");
    a.push_back("end");
    b.push_back("same");
    b.push_back("end");

    fc_options o = {};

    EXPECT_EQ(compare(a, b, o).result, FC_DIFFERENT);
    o.buffer = 5;
    EXPECT_EQ(compare(a, b, o).result, FC_RESYNC_FAILED);
}

TEST(TextDiff, Options)
{
    fc_options o = {};

    EXPECT_EQ(compare({"Hello"}, {"HELLO"}).result, FC_DIFFERENT);
    o.ignore_case = true;
    EXPECT_EQ(compare({"Hello \xC3\xA9"}, {"HELLO \xC3\x89"}, o).result, FC_SAME);

    o = {};
    EXPECT_EQ(compare({"a\tb"}, {"a       b"}, o).result, FC_SAME);
    o.keep_tabs = true;
    EXPECT_EQ(compare({"a\tb"}, {"a       b"}, o).result, FC_DIFFERENT);

    o       = {};
    o.white = true;
    EXPECT_EQ(compare({"  a \t b  "}, {"a b"}, o).result, FC_SAME);
    EXPECT_EQ(compare({"ab"}, {"a b"}, o).result, FC_DIFFERENT);
}

TEST(TextDiff, AbbreviatedAndNumbered)
{
    fc_options o = {};

    o.abbreviate = true;
    auto r       = compare({"1", "2", "3", "4", "5", "6"}, {"1", "x", "y", "z", "5", "6"}, o);

    EXPECT_EQ(r.output, "***** A\n1\n...\n5\n***** B\n1\n...\n5\n*****\n\n");

    o         = {};
    o.numbers = true;
    r         = compare({"1", "2", "3"}, {"1", "x", "3"}, o);
    EXPECT_EQ(r.output,
              "***** A\n    1:  1\n    2:  2\n    3:  3\n***** B\n    1:  1\n    2:  x\n    3:  3\n*****\n\n");
}

TEST(TextDiff, TabsShown)
{
    fc_options o = {};
    auto       r = compare({"a\tb"}, {"c"}, o);

    EXPECT_EQ(r.output, "***** A\na       b\n***** B\nc\n*****\n\n");
    o.keep_tabs = true;
    r           = compare({"a\tb"}, {"c"}, o);
    EXPECT_EQ(r.output, "***** A\na\tb\n***** B\nc\n*****\n\n");
}

TEST(TextDiff, BinaryLine)
{
    char out[32];

    EXPECT_EQ(fc_binary_line(0x1A, 0x41, 0x42, out, sizeof(out)), 16u);
    EXPECT_STREQ(out, "0000001A: 41 42\n");
    fc_binary_line(0x123456789ull, 0, 0xFF, out, sizeof(out));
    EXPECT_STREQ(out, "123456789: 00 FF\n");
}
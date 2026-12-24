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
 * @file srclist_tests.cpp
 * @brief Tests of DEBUG's .SRC: the lines around where the program stopped or around a place, their marks, and a
 * repeated .SRC going on, on the images the SDK built.
 */

#include <cstdio>
#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

#include "bp.h"
#include "debugged.h"
#include "srclist.h"
#include "srcpos.h"

namespace
{

/** Runs .SRC with @p args, giving what it printed; *ok is what it returned. */
std::string list(src_listing *listing, const program &p, const bp_table *table, const src_here &here, const char *args,
                 bool *ok = nullptr)
{
    char  *text = nullptr;
    size_t size = 0;
    FILE  *out  = open_memstream(&text, &size);
    bool   done = src_list_command(listing, &p.session, table, &here, args, out);

    fclose(out);

    std::string result(text, size);

    free(text);

    if(ok) *ok = done;

    return result;
}

/** The program stopped at line @p line of prog.c. */
src_here stopped_at(const program &p, uint32_t line)
{
    src_here     here{};
    src_position at;

    here.address = address_of(p, line);
    src_position_of(&p.session, here.address, &at);
    here.file = at.line.file;
    here.line = at.line.line;
    return here;
}

/** The number of lines in @p text. */
size_t lines(const std::string &text)
{
    size_t n = 0;

    for(char c : text) n += c == '\n';

    return n;
}

std::string numbered(uint32_t line, const char *text, char mark = ' ', char breakpoint = ' ')
{
    char buffer[256];

    snprintf(buffer, sizeof(buffer), "%c%c%5u  %s\n", mark, breakpoint, (unsigned)line, text);
    return buffer;
}

TEST(sourceList, AroundTheStopThenOn)
{
    program     p;
    src_listing listing{};
    uint32_t    line = line_of("total += square;");
    src_here    here = stopped_at(p, line);
    bool        ok;

    std::string out = list(&listing, p, nullptr, here, "", &ok);

    ASSERT_TRUE(ok);
    EXPECT_EQ(lines(out), size_t(SRC_LIST_LINES)) << out;
    EXPECT_NE(out.find(numbered(line, "        total += square;", '>')), std::string::npos) << out;
    EXPECT_EQ(out.find(numbered(line - 5, "")), 0u) << out;

    // Again: the ten lines after, without the stop's mark.
    out = list(&listing, p, nullptr, here, "");
    EXPECT_EQ(out.find(numbered(line + 5, "")), 0u) << out;
    EXPECT_EQ(out.find('>'), std::string::npos) << out;

    // Stopped elsewhere: around there again.
    src_here moved = stopped_at(p, line_of("int sum = a->x + b->x;"));

    out = list(&listing, p, nullptr, moved, "");
    EXPECT_NE(out.find(numbered(moved.line, "    int sum = a->x + b->x;", '>')), std::string::npos) << out;
}

TEST(sourceList, AroundAPlace)
{
    program     p;
    src_listing listing{};
    src_here    none{};
    uint32_t    line = line_of("int sum = a->x + b->x;");
    bool        ok;

    std::string out = list(&listing, p, nullptr, none, ("prog.c:" + std::to_string(line)).c_str(), &ok);

    ASSERT_TRUE(ok);
    EXPECT_NE(out.find(numbered(line, "    int sum = a->x + b->x;")), std::string::npos) << out;

    // Then on, with no program stopped.
    out = list(&listing, p, nullptr, none, "");
    EXPECT_EQ(out.find(numbered(line + 5, "")), 0u) << out;

    // A function: around its first line.
    out = list(&listing, p, nullptr, none, "count_down");
    EXPECT_NE(out.find("static __attribute__((noinline)) int count_down(int n)"), std::string::npos) << out;

    // An address.
    out = list(&listing, p, nullptr, none, ("0x" + std::to_string(0) + "").c_str());
    EXPECT_EQ(out, "No source line there\n");

    char address[32];

    snprintf(address, sizeof(address), "%#llx", (unsigned long long)address_of(p, line));
    out = list(&listing, p, nullptr, none, address);
    EXPECT_NE(out.find(numbered(line, "    int sum = a->x + b->x;")), std::string::npos) << out;

    EXPECT_EQ(list(&listing, p, nullptr, none, "no_such_function"), "No symbol of that name\n");
    list(&listing, p, nullptr, none, "0x12z", &ok);
    EXPECT_FALSE(ok);
}

TEST(sourceList, MarksTheBreakpoints)
{
    program     p;
    src_listing listing{};
    bp_table    table{};
    src_here    none{};
    uint32_t    line = line_of("total += square;"), other = line_of("int square = i * i;");
    FILE       *sink = fopen("/dev/null", "w");

    bp_command(&table, &p.session, (".BP prog.c:" + std::to_string(line)).c_str(), sink);
    bp_command(&table, &p.session, (".BP prog.c:" + std::to_string(other)).c_str(), sink);
    bp_command(&table, &p.session, ".BD 2", sink);
    fclose(sink);

    std::string out = list(&listing, p, &table, none, ("prog.c:" + std::to_string(line)).c_str());

    EXPECT_NE(out.find(numbered(line, "        total += square;", ' ', '*')), std::string::npos) << out;
    EXPECT_NE(out.find(numbered(other, "        int square = i * i;", ' ', '-')), std::string::npos) << out;
}

TEST(sourceList, EndsAndMissing)
{
    program     p;
    src_listing listing{};
    src_here    none{};

    EXPECT_EQ(list(&listing, p, nullptr, none, "prog.c:100000"), "No more lines\n");
    EXPECT_EQ(list(&listing, p, nullptr, none, "nothere.c:1"), "Source file not found: nothere.c\n");
    EXPECT_EQ(list(&listing, p, nullptr, none, ""), "No program loaded\n");
}

}  // namespace
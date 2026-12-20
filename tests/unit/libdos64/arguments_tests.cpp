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
 * @file arguments_tests.cpp
 * @brief Unit tests for dos64_expand_arguments(), with a directory of the tests' own in place of DOS64's searches.
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <dos64/dos64.h>

namespace
{

/// The files the stubbed searches find, in the directory's order.
const std::vector<std::string> files = {"B.TXT", "A.TXT", "README", "C.DOC"};

size_t position;

/// * and ? as a search matches them, enough for these tests.
bool matches(const char *pattern, const char *name)
{
    if(!*pattern) return !*name;

    if(*pattern == '*') return matches(pattern + 1, name) || (*name && matches(pattern, name + 1));

    return *name && (*pattern == '?' || *pattern == *name) && matches(pattern + 1, name + 1);
}

std::string pattern;

bool next(dos64_find_data *data)
{
    for(; position < files.size(); position++)
        if(matches(pattern.c_str(), files[position].c_str()))
        {
            snprintf(data->name, sizeof(data->name), "%s", files[position++].c_str());
            return true;
        }

    return false;
}

std::vector<std::string> expand(std::vector<std::string> arguments, const char *switches)
{
    std::vector<char *> argv;
    char              **expanded;

    for(auto &argument : arguments) argv.push_back(argument.data());

    const int count = dos64_expand_arguments(static_cast<int>(argv.size()), argv.data(), switches, &expanded);

    std::vector<std::string> result(expanded, expanded + count);

    EXPECT_EQ(expanded[count], nullptr);
    return result;
}

}  // namespace

// What the searches find, from the last part of the pattern.
extern "C" int64_t dos64_find_first(const char *path, unsigned, dos64_find_data *data)
{
    const char *last = path;

    for(const char *p = path; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') last = p + 1;

    pattern  = last;
    position = 0;
    return next(data) ? 1 : -DOS64_E_FILE_NOT_FOUND;
}

extern "C" int64_t dos64_find_next(int64_t, dos64_find_data *data) { return next(data) ? 0 : -DOS64_E_NO_MORE_FILES; }

extern "C" int64_t dos64_find_close(int64_t) { return 0; }

TEST(Arguments, WildcardsBecomeTheFilesInTheDirectorysOrder)
{ EXPECT_EQ(expand({"ZSTD", "*.TXT", "README"}, "-"), (std::vector<std::string>{"ZSTD", "B.TXT", "A.TXT", "README"})); }

TEST(Arguments, TheDirectoryPartStaysBeforeEachName)
{
    EXPECT_EQ(expand({"GZIP", "C:\\DOCS\\*.DOC", "D:?.TXT"}, "-"),
              (std::vector<std::string>{"GZIP", "C:\\DOCS\\C.DOC", "D:B.TXT", "D:A.TXT"}));
}

TEST(Arguments, ANameThatMatchesNothingStays)
{ EXPECT_EQ(expand({"LZIP", "*.ZIP"}, "-"), (std::vector<std::string>{"LZIP", "*.ZIP"})); }

TEST(Arguments, SwitchesStayUntilTwoDashes)
{
    EXPECT_EQ(expand({"FIND", "-A", "*.TXT", "--", "-*.DOC"}, "-"),
              (std::vector<std::string>{"FIND", "-A", "B.TXT", "A.TXT", "--", "-*.DOC"}));
    EXPECT_EQ(expand({"P", "/X*", "*.DOC"}, "/"), (std::vector<std::string>{"P", "/X*", "C.DOC"}));
    EXPECT_EQ(expand({"P", "-*.DOC"}, nullptr), (std::vector<std::string>{"P", "-*.DOC"}));
}
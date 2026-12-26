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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file strings_tests.cpp
 * @brief Tests that cpanel.srs's STRINGTABLE 1 and strings.h's CP_STR_* ids never drift apart (D409).
 */

#include <cstdio>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#ifndef CPANEL_DIR
#define CPANEL_DIR "."
#endif

namespace
{

std::string read_file(const char *name)
{
    std::string path = std::string(CPANEL_DIR) + "/" + name;
    FILE       *f    = fopen(path.c_str(), "rb");

    EXPECT_NE(f, nullptr) << "cannot open " << path;

    if(!f) return "";

    std::string data;
    char        buf[4096];
    size_t      n;

    while((n = fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);

    fclose(f);
    return data;
}

std::vector<std::string> lines_of(const std::string &data)
{
    std::vector<std::string> lines;
    size_t                   start = 0;

    for(size_t i = 0; i <= data.size(); i++)
        if(i == data.size() || data[i] == '\n')
        {
            std::string line = data.substr(start, i - start);

            if(!line.empty() && line.back() == '\r') line.pop_back();

            lines.push_back(line);
            start = i + 1;
        }

    return lines;
}

std::string trimmed(const std::string &line)
{
    size_t first = line.find_first_not_of(" \t");

    if(first == std::string::npos) return "";

    size_t last = line.find_last_not_of(" \t");
    return line.substr(first, last - first + 1);
}

std::map<std::string, int> header_strings()
{
    std::map<std::string, int> strings;
    const std::regex           entry(R"(^\s*(CP_STR_[A-Z0-9_]+)\s*=\s*([0-9]+)\s*,?)");

    for(const std::string &line : lines_of(read_file("strings.h")))
    {
        std::smatch match;

        if(!std::regex_search(line, match, entry)) continue;

        std::string name = match[1];

        if(name == "CP_STR_NONE") continue;

        strings[name] = std::stoi(match[2]);
    }

    return strings;
}

std::map<std::string, int> script_strings()
{
    std::map<std::string, int> strings;
    const std::regex           entry(R"(^\s*([0-9]+)\s+\"((?:[^\"\\]|\\.)*)\"\s*;\s*(CP_STR_[A-Z0-9_]+))");
    bool                       in_table = false, in_block = false;

    for(const std::string &line : lines_of(read_file("cpanel.srs")))
    {
        std::string text = trimmed(line);

        if(!in_table)
        {
            if(text == "STRINGTABLE 1") in_table = true;

            continue;
        }

        if(!in_block)
        {
            if(text == "BEGIN") in_block = true;

            continue;
        }

        if(text == "END") break;

        std::smatch match;

        if(!std::regex_search(line, match, entry)) continue;

        strings[match[3]] = std::stoi(match[1]);
    }

    return strings;
}

TEST(CpanelStrings, ScriptMatchesHeader)
{
    std::map<std::string, int> header = header_strings();
    std::map<std::string, int> script = script_strings();

    ASSERT_FALSE(header.empty()) << "no CP_STR_* values found in strings.h";
    ASSERT_FALSE(script.empty()) << "no named strings found in cpanel.srs's STRINGTABLE 1";
    ASSERT_EQ(header.size(), script.size()) << "the header and the script name different numbers of strings";

    for(const auto &pair : header)
    {
        ASSERT_TRUE(script.count(pair.first)) << pair.first << " is missing from cpanel.srs";
        EXPECT_EQ(pair.second, script[pair.first]) << pair.first << " has different ids in strings.h and cpanel.srs";
    }

    for(const auto &pair : script) EXPECT_TRUE(header.count(pair.first)) << pair.first << " is missing from strings.h";
}

TEST(CpanelStrings, IdsAreUniqueAndContiguous)
{
    std::map<std::string, int> script = script_strings();
    std::set<int>              ids;

    ASSERT_FALSE(script.empty());

    for(const auto &pair : script)
    {
        EXPECT_GT(pair.second, 0) << pair.first;
        EXPECT_TRUE(ids.insert(pair.second).second) << "id " << pair.second << " is used more than once";
    }

    for(size_t id = 1; id <= script.size(); id++) EXPECT_TRUE(ids.count((int)id)) << "id " << id << " is missing";
}

}  // namespace
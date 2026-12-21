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
 * @file tui_reference_tests.cpp
 * @brief The text-mode user interface guide's reference against <tui/tui.h> and <tui/dos64.h> (D273).
 *
 * The headers' functions are their declarations of a name beginning with tui_ followed by a parenthesis; an entry is
 * a section with the role "function" in docs/tui, its title the names it describes, separated by commas. Every function
 * has an entry or a line in docs/tui/pending.txt, not both, and every entry and line names one of the headers'.
 */

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace
{

std::string read(const std::filesystem::path &path)
{
    std::ifstream     in(path);
    std::stringstream text;

    text << in.rdbuf();
    return text.str();
}

std::set<std::string> header_functions()
{
    static const std::regex declaration(
        R"(^\s+(?:static\s+inline\s+)?(?:_Noreturn\s+)?[A-Za-z_][\w\s\*]*?\b(tui_\w+)\s*\()");
    std::set<std::string> names;
    std::smatch           match;

    for(const char *header : {DOS64_TUI_HEADERS})
    {
        std::istringstream lines(read(header));

        for(std::string line; std::getline(lines, line);)
        {
            const auto first = line.find_first_not_of(" \t");

            if(first == std::string::npos || line[first] == '#' || line.compare(first, 2, "//") == 0 ||
               line[first] == '*' || line.compare(first, 2, "/*") == 0)
                continue;

            if(std::regex_search(line, match, declaration)) names.insert(match[1]);
        }
    }

    return names;
}

/** The names of the entries: the title after each [.function] line. */
std::multiset<std::string> documented()
{
    std::multiset<std::string> names;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_TUI_DOCS))
    {
        if(file.path().extension() != ".adoc") continue;

        std::istringstream lines(read(file.path()));
        bool               entry = false;

        for(std::string line; std::getline(lines, line);)
        {
            if(line.rfind("[.function", 0) == 0)
            {
                entry = true;
                continue;
            }

            if(!entry || line.rfind("=", 0) != 0) continue;

            entry = false;

            std::string        title = line.substr(line.find_first_not_of('=')), name;
            std::istringstream parts(title);

            while(std::getline(parts, name, ','))
            {
                name.erase(0, name.find_first_not_of(" \t"));
                name.erase(name.find_last_not_of(" \t\r()") + 1);
                names.insert(name);
            }
        }
    }

    return names;
}

std::set<std::string> pending()
{
    std::set<std::string> names;
    std::istringstream    lines(read(std::filesystem::path(DOS64_TUI_DOCS) / "pending.txt"));

    for(std::string line; std::getline(lines, line);)
        if(!line.empty() && line[0] != '#') names.insert(line);

    return names;
}

}  // namespace

TEST(TuiReference, FindsTheHeaderFunctions)
{
    const auto functions = header_functions();

    EXPECT_GT(functions.size(), 35u);
    EXPECT_TRUE(functions.count("tui_open"));
    EXPECT_TRUE(functions.count("tui_dialog_run"));
    EXPECT_TRUE(functions.count("tui_dos64_open"));
}

TEST(TuiReference, EveryFunctionHasAnEntryOrIsPending)
{
    const auto functions = header_functions();
    const auto entries   = documented();
    const auto waiting   = pending();

    for(const auto &name : functions)
        EXPECT_TRUE(entries.count(name) || waiting.count(name))
            << name << " has no entry in docs/tui, nor a line in pending.txt";

    for(const auto &name : waiting)
    {
        EXPECT_TRUE(functions.count(name)) << name << " in pending.txt is not a function of <tui/tui.h> or <tui/dos64.h>";
        EXPECT_FALSE(entries.count(name)) << name << " has an entry: take it out of pending.txt";
    }

    for(const auto &name : entries)
    {
        EXPECT_TRUE(functions.count(name)) << "the entry " << name << " is not a function of <tui/tui.h> or <tui/dos64.h>";
        EXPECT_EQ(entries.count(name), 1u) << name << " has more than one entry";
    }
}
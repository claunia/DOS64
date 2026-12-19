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
 * @file usage_tests.cpp
 * @brief Tests of COMMAND.COM's /? texts (apps/command/usage.c): one for every internal command, and fitting the
 * screen.
 */

extern "C"
{
#include "usage.h"
}

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace
{
/** The internal commands' names, from the builtin tables of COMMAND.COM's sources: {"NAME", cmd_...}. */
std::set<std::string> internal_commands()
{
    std::set<std::string> names;
    std::regex            entry(R"re(\{\s*"([A-Z?]+)",\s*cmd_\w+)re");

    for(const auto &file : std::filesystem::directory_iterator(COMMAND_SOURCES))
    {
        if(file.path().extension() != ".c") continue;

        std::ifstream     in(file.path());
        std::stringstream text;

        text << in.rdbuf();

        std::string source = text.str();

        for(std::sregex_iterator i(source.begin(), source.end(), entry), end; i != end; ++i) names.insert((*i)[1]);
    }

    return names;
}
}  // namespace

TEST(Usage, EveryInternalCommandHasOne)
{
    std::set<std::string> names = internal_commands();

    ASSERT_GT(names.size(), 100u) << "the builtin tables were not found";

    for(const auto &name : names) EXPECT_NE(usage_text(name.c_str()), nullptr) << name;
}

TEST(Usage, EveryOneIsAnInternalCommand)
{
    std::set<std::string> names = internal_commands();

    for(size_t i = 0; usage_name(i); i++) EXPECT_TRUE(names.count(usage_name(i))) << usage_name(i);
}

TEST(Usage, FitsTheScreen)
{
    for(size_t i = 0; usage_name(i); i++)
    {
        std::string text = usage_text(usage_name(i)), line;

        ASSERT_FALSE(text.empty()) << usage_name(i);
        EXPECT_EQ(text.back(), '\n') << usage_name(i);

        // A summary sentence, a blank line, then the syntax.
        EXPECT_NE(text.find(".\n\n"), std::string::npos) << usage_name(i);

        for(std::istringstream lines(text); std::getline(lines, line);)
        {
            EXPECT_LE(line.size(), 79u) << usage_name(i) << ": " << line;

            for(char c : line) EXPECT_TRUE(c >= ' ' && c <= '~') << usage_name(i) << ": " << line;
        }
    }
}

TEST(Usage, NamesInAnyCase)
{
    ASSERT_NE(usage_text("DIR"), nullptr);
    EXPECT_EQ(usage_text("dir"), usage_text("DIR"));
    EXPECT_EQ(usage_text("NOSUCHCOMMAND"), nullptr);

    // A second name gives the same text as the first.
    EXPECT_EQ(usage_text("CHDIR"), usage_text("CD"));
    EXPECT_EQ(usage_text("ERASE"), usage_text("DEL"));
}
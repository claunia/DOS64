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
 * @file topic_tests.cpp
 * @brief CONFIGURE's HELP topic names every page its categories have.
 *
 * Each category's pages are a table, {"Title", show, applies}, in its source file: each title must be in
 * apps/help/topics/CONFIGURE.txt. Numbered pages, as "Network card 1", are named once without their number.
 */

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>

namespace
{
std::string read_file(const std::filesystem::path &path)
{
    std::ifstream     in(path, std::ios::binary);
    std::stringstream text;

    text << in.rdbuf();
    return text.str();
}
}  // namespace

TEST(ConfigureTopic, NamesEveryPage)
{
    const std::filesystem::path sources = CONFIGURE_SOURCES;
    const std::string           topic   = read_file(sources / ".." / "help" / "topics" / "CONFIGURE.txt");
    const std::regex            table(R"re(static const configure_page pages\[\] = \{([^;]*)\};)re");
    const std::regex            title(R"re(\{\s*"([^"]+)")re");
    const std::regex            number(R"re( [1-4]('s address)?$)re");
    unsigned                    pages = 0;

    ASSERT_FALSE(topic.empty());

    for(const auto &entry : std::filesystem::directory_iterator(sources))
    {
        if(entry.path().extension() != ".c") continue;

        const std::string source = read_file(entry.path());
        std::smatch       found;

        if(!std::regex_search(source, found, table)) continue;

        const std::string list = found[1];

        for(std::sregex_iterator t(list.begin(), list.end(), title), end; t != end; ++t)
        {
            const std::string name = (*t)[1];

            pages++;
            EXPECT_TRUE(topic.find(name) != std::string::npos ||
                        topic.find(std::regex_replace(name, number, "$1")) != std::string::npos)
                << entry.path().filename() << ": " << name;
        }
    }

    EXPECT_GT(pages, 40u);
}
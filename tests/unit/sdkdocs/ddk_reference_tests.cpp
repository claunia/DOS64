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
 * @file ddk_reference_tests.cpp
 * @brief The DDK's reference against <dos64/driver.h> (D273).
 *
 * The header's functions are its declarations of a name beginning with dos64k_ followed by a parenthesis; an entry is
 * a section with the role "function" in docs/ddk, its title the names it describes, separated by commas. Every function
 * has an entry or a line in docs/ddk/pending.txt, not both, and every entry and line names one of the header's. Every
 * structure the header names with a typedef is named in the reference, written as `dos64_...`.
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
        R"(^\s+(?:static\s+inline\s+)?(?:_Noreturn\s+)?[A-Za-z_][\w\s\*]*?\b(dos64k_\w+|FSH?_[A-Z]\w+|MFS_\w+)\s*\()");
    std::set<std::string> names;
    std::smatch           match;

    for(const char *header : {DOS64_DRIVER_HEADER, DOS64_IFS_HEADER})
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

    for(const auto &file : std::filesystem::directory_iterator(DOS64_DDK_DOCS))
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
    std::istringstream    lines(read(std::filesystem::path(DOS64_DDK_DOCS) / "pending.txt"));

    for(std::string line; std::getline(lines, line);)
        if(!line.empty() && line[0] != '#') names.insert(line);

    return names;
}

}  // namespace

TEST(DdkReference, FindsTheHeaderFunctions)
{
    const auto functions = header_functions();

    EXPECT_GT(functions.size(), 70u);
    EXPECT_TRUE(functions.count("dos64k_alloc"));
    EXPECT_TRUE(functions.count("dos64k_pci_read"));
    EXPECT_TRUE(functions.count("dos64k_timer_add"));
    EXPECT_TRUE(functions.count("FS_MOUNT"));
    EXPECT_TRUE(functions.count("FSH_DOVOLIO"));
    EXPECT_TRUE(functions.count("MFS_INIT"));
}

TEST(DdkReference, EveryFunctionHasAnEntryOrIsPending)
{
    const auto functions = header_functions();
    const auto entries   = documented();
    const auto waiting   = pending();

    for(const auto &name : functions)
        EXPECT_TRUE(entries.count(name) || waiting.count(name))
            << name << " has no entry in docs/ddk, nor a line in pending.txt";

    for(const auto &name : waiting)
    {
        EXPECT_TRUE(functions.count(name))
            << name << " in pending.txt is not a function of <dos64/driver.h> or <dos64/ifs.h>";
        EXPECT_FALSE(entries.count(name)) << name << " has an entry: take it out of pending.txt";
    }

    for(const auto &name : entries)
    {
        EXPECT_TRUE(functions.count(name))
            << "the entry " << name << " is not a function of <dos64/driver.h> or <dos64/ifs.h>";
        EXPECT_EQ(entries.count(name), 1u) << name << " has more than one entry";
    }
}

TEST(DdkReference, EveryStructureIsNamed)
{
    static const std::regex structure(R"(^\s*(?:\}|typedef\s+(?:struct|union)\s+\w+)\s*(dos64_\w+)\s*;)");
    std::string             docs;
    std::istringstream      lines(read(DOS64_DRIVER_HEADER));
    std::smatch             match;
    size_t                  count = 0;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_DDK_DOCS))
        if(file.path().extension() == ".adoc") docs += read(file.path());

    for(std::string line; std::getline(lines, line);)
    {
        if(!std::regex_search(line, match, structure)) continue;

        count++;
        EXPECT_NE(docs.find("`" + match[1].str() + "`"), std::string::npos)
            << match[1] << " of <dos64/driver.h> is not named in docs/ddk";
    }

    EXPECT_GT(count, 30u);
}

TEST(DdkReference, EveryFileSystemStructureIsNamed)
{
    // <dos64/ifs.h>'s structures, OS/2's lower-case ones and its typedefs in capitals.
    static const std::regex structure(R"(^\s*(?:struct\s+([a-z]\w+)\s*$|\}\s*([A-Z][A-Z0-9_]+)\s*;))");
    std::string             docs;
    std::istringstream      lines(read(DOS64_IFS_HEADER));
    std::smatch             match;
    size_t                  count = 0;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_DDK_DOCS))
        if(file.path().extension() == ".adoc") docs += read(file.path());

    for(std::string line; std::getline(lines, line);)
    {
        if(!std::regex_search(line, match, structure)) continue;

        const std::string name = match[1].matched ? "struct " + match[1].str() : match[2].str();
        const std::string bare = match[1].matched ? match[1].str() : name;

        count++;
        EXPECT_TRUE(docs.find("`" + name + "`") != std::string::npos ||
                    docs.find("`" + bare + "`") != std::string::npos ||
                    docs.find("(`" + bare + "`)") != std::string::npos)
            << bare << " of <dos64/ifs.h> is not named in docs/ddk";
    }

    EXPECT_GT(count, 20u);
}
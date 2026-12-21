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
 * @file sdk_reference_tests.cpp
 * @brief The SDK's reference against <dos64.h> and <dos64/tls.h> (D273), and against <ioctl.h> (D302).
 *
 * The header's functions are its lines that declare one named dos64_ and followed by a parenthesis; an entry is a
 * section with the role "function" in docs/sdk, its title the names it describes, separated by commas. Every function
 * has an entry or a line in docs/sdk/pending.txt, not both, and every entry and line names one of the header's. Every
 * IOCTL function <ioctl.h> numbers is named in the reference, written as `DOS64_IOCTL_...`.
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
        R"(^\s+(?:static\s+inline\s+)?(?:_Noreturn\s+)?[A-Za-z_][\w\s\*]*?\b(dos64_\w+)\s*\()");
    std::set<std::string> names;
    std::smatch           match;

    for(const char *header : {DOS64_HEADER, DOS64_TLS_HEADER})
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

    for(const auto &file : std::filesystem::directory_iterator(DOS64_SDK_DOCS))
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
    std::istringstream    lines(read(std::filesystem::path(DOS64_SDK_DOCS) / "pending.txt"));

    for(std::string line; std::getline(lines, line);)
        if(!line.empty() && line[0] != '#') names.insert(line);

    return names;
}

}  // namespace

TEST(SdkReference, FindsTheHeaderFunctions)
{
    const auto functions = header_functions();

    EXPECT_GT(functions.size(), 200u);
    EXPECT_TRUE(functions.count("dos64_open"));
    EXPECT_TRUE(functions.count("dos64_syscall"));
    EXPECT_TRUE(functions.count("dos64_exit"));
    EXPECT_TRUE(functions.count("dos64_tls_connect"));
    EXPECT_TRUE(functions.count("dos64_tls_ca_file"));
}

TEST(SdkReference, EveryFunctionHasAnEntryOrIsPending)
{
    const auto functions = header_functions();
    const auto entries   = documented();
    const auto waiting   = pending();

    for(const auto &name : functions)
        EXPECT_TRUE(entries.count(name) || waiting.count(name))
            << name << " has no entry in docs/sdk, nor a line in pending.txt";

    for(const auto &name : waiting)
    {
        EXPECT_TRUE(functions.count(name)) << name << " in pending.txt is not a function of the SDK's headers";
        EXPECT_FALSE(entries.count(name)) << name << " has an entry: take it out of pending.txt";
    }

    for(const auto &name : entries)
    {
        EXPECT_TRUE(functions.count(name)) << "the entry " << name << " is not a function of the SDK's headers";
        EXPECT_EQ(entries.count(name), 1u) << name << " has more than one entry";
    }
}

TEST(SdkReference, EveryIoctlIsNamed)
{
    static const std::regex function(R"(^#define\s+(DOS64_IOCTL_\w+)\s)");
    std::string             docs;
    std::istringstream      lines(read(DOS64_IOCTL_HEADER));
    std::smatch             match;
    size_t                  count = 0;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_SDK_DOCS))
        if(file.path().extension() == ".adoc") docs += read(file.path());

    for(std::string line; std::getline(lines, line);)
    {
        if(!std::regex_search(line, match, function)) continue;

        count++;
        EXPECT_NE(docs.find("`" + match[1].str() + "`"), std::string::npos)
            << match[1] << " of <ioctl.h> is not named in docs/sdk";
    }

    EXPECT_GT(count, 15u);
}
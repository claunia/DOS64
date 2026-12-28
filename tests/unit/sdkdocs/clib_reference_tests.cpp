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
 * @file clib_reference_tests.cpp
 * @brief The DOS64 C Library Reference against the C library's entry points (D273).
 *
 * The entry points are the lines of sdk/libc/overlay/config/dos64/entrypoints.txt that are not comments, each naming
 * libc.src.<header>.<function>, or libc.src.<header>.dos64.<function> for DOS64's own; those whose names begin with
 * two underscores are the compiler's and are left out. An entry is a section with the role "function" in docs/clib,
 * its title the names it describes, separated by commas. Every entry point has an entry or a line in
 * docs/clib/pending.txt, not both, and every entry and line names an entry point, or a macro of the few that have an
 * entry, as assert.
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

/** The entry points that only the SDK's start-up code calls: no public header declares them, so programs never call
 *  them and the book has no entry for them. dos64_app_init() fills the program's properties for crt1 and sapcrt1. */
const std::set<std::string> startup = {"dos64_app_init"};

std::set<std::string> entry_points()
{
    static const std::regex entry(R"(^\s*libc\.src\.[\w.]*\.(\w+)\s*$)");
    std::set<std::string>   names;
    std::istringstream      lines(read(DOS64_LIBC_ENTRYPOINTS));
    std::smatch             match;

    for(std::string line; std::getline(lines, line);)
        if(std::regex_match(line, match, entry) && match[1].str().rfind("__", 0) != 0 && !startup.count(match[1]))
            names.insert(match[1]);

    return names;
}

/** The library's macros that have an entry of their own, as functions do, though they are no entry points. */
const std::set<std::string> macros = {"assert"};

/** The names of the entries: the title after each [.function] line. */
std::multiset<std::string> documented()
{
    std::multiset<std::string> names;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_CLIB_DOCS))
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
    std::istringstream    lines(read(std::filesystem::path(DOS64_CLIB_DOCS) / "pending.txt"));

    for(std::string line; std::getline(lines, line);)
        if(!line.empty() && line[0] != '#') names.insert(line);

    return names;
}

}  // namespace

TEST(ClibReference, FindsTheEntryPoints)
{
    const auto functions = entry_points();

    EXPECT_GT(functions.size(), 900u);
    EXPECT_TRUE(functions.count("fopen"));
    EXPECT_TRUE(functions.count("sinf"));
    EXPECT_TRUE(functions.count("dos64_fileno"));
    EXPECT_TRUE(functions.count("thrd_create"));
    EXPECT_FALSE(functions.count("epoll_pwait2"));
    EXPECT_FALSE(functions.count("__assert_fail"));
}

TEST(ClibReference, EveryEntryPointHasAnEntryOrIsPending)
{
    const auto functions = entry_points();
    const auto entries   = documented();
    const auto waiting   = pending();

    for(const auto &name : functions)
        EXPECT_TRUE(entries.count(name) || waiting.count(name))
            << name << " has no entry in docs/clib, nor a line in pending.txt";

    for(const auto &name : waiting)
    {
        EXPECT_TRUE(functions.count(name)) << name << " in pending.txt is not an entry point of the C library";
        EXPECT_FALSE(entries.count(name)) << name << " has an entry: take it out of pending.txt";
    }

    for(const auto &name : entries)
    {
        EXPECT_TRUE(functions.count(name) || macros.count(name))
            << "the entry " << name << " is not an entry point of the C library";
        EXPECT_EQ(entries.count(name), 1u) << name << " has more than one entry";
    }
}
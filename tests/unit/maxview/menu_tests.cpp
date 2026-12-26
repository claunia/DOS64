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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file menu_tests.cpp
 * @brief Unit tests for MAXVIEW's menu resource (D344): maxview.srs's MENU statements against commands.h's
 * CMD_* values, so the two never drift apart, and the bar's titles in the order main.c's menu_item() expects.
 */

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#ifndef MAXVIEW_DIR
#define MAXVIEW_DIR "."
#endif

namespace
{

std::string read_file(const char *name)
{
    std::string path = std::string(MAXVIEW_DIR) + "/" + name;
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
    size_t                  start = 0;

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

/* ----- commands.h: the CMD_* values, in enum order, from 1. */

std::map<std::string, int> command_values()
{
    std::map<std::string, int> values;
    int                        next = 1;

    for(const std::string &line : lines_of(read_file("commands.h")))
    {
        size_t p = line.find("CMD_");

        if(p == std::string::npos) continue;

        size_t end = line.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_", p);

        if(end == std::string::npos) end = line.size();

        std::string name = line.substr(p, end - p);
        int         value = next;

        size_t eq = line.find('=', end);

        if(eq != std::string::npos) value = atoi(line.c_str() + eq + 1);

        values[name] = value;
        next         = value + 1;
    }

    return values;
}

/* ----- maxview.srs: the MENU block's titles, items and separators. */

struct MenuItem
{
    std::string text;
    int         command;
    std::string command_name; /* the trailing comment, CMD_* */
    bool        separator;
};

struct MenuScript
{
    std::vector<std::string> titles;
    std::vector<MenuItem>    items;
};

MenuScript menu_script()
{
    MenuScript                  script;
    std::vector<std::string>    lines = lines_of(read_file("maxview.srs"));
    bool                        in_menu = false, in_block = false;

    for(const std::string &line : lines)
    {
        size_t p = line.find_first_not_of(" \t");

        if(p == std::string::npos || line[p] == ';') continue;

        std::string stripped = line.substr(p);

        if(!in_menu)
        {
            if(stripped.rfind("MENU", 0) == 0) in_menu = true;
            continue;
        }

        if(!in_block)
        {
            if(stripped == "BEGIN") in_block = true;
            continue;
        }

        if(stripped == "END") break;

        bool indented = p > 0;

        if(stripped.rfind("SEPARATOR", 0) == 0)
        {
            EXPECT_TRUE(indented) << "a separator is an item, not a title: " << line;
            script.items.push_back({"", 0, "", true});
            continue;
        }

        /* A quoted text, then for items a command and its CMD_* comment. */
        if(stripped[0] != '"') continue;

        size_t close = stripped.find('"', 1);

        if(close == std::string::npos) continue;

        std::string text = stripped.substr(1, close - 1);

        if(!indented)
        {
            script.titles.push_back(text);
            continue;
        }

        size_t comma = stripped.find(',', close);

        if(comma == std::string::npos) continue;

        int         command = atoi(stripped.c_str() + comma + 1);
        size_t      semi    = stripped.find(';', comma);
        std::string cname;

        if(semi != std::string::npos)
        {
            size_t cs = stripped.find("CMD_", semi);

            if(cs != std::string::npos)
            {
                size_t ce = stripped.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_", cs);

                if(ce == std::string::npos) ce = stripped.size();
                cname = stripped.substr(cs, ce - cs);
            }
        }

        script.items.push_back({text, command, cname, false});
    }

    return script;
}

TEST(MaxviewMenu, CommandsMatchCommandsH)
{
    std::map<std::string, int> values = command_values();
    MenuScript                 script = menu_script();

    ASSERT_FALSE(values.empty()) << "no CMD_* found in commands.h";
    ASSERT_FALSE(script.items.empty()) << "no menu items found in maxview.srs";

    std::map<std::string, int> seen;

    for(const MenuItem &item : script.items)
    {
        if(item.separator) continue;

        ASSERT_FALSE(item.command_name.empty()) << "item without its CMD_* comment: " << item.text;
        ASSERT_TRUE(values.count(item.command_name)) << "unknown command " << item.command_name;
        EXPECT_EQ(values[item.command_name], item.command)
            << item.command_name << " is " << values[item.command_name] << " in commands.h but " << item.command
            << " in maxview.srs";
        seen[item.command_name]++;
    }

    /* Every command is on the bar exactly once. */
    for(const auto &pair : values)
        EXPECT_EQ(seen[pair.first], 1) << pair.first << " appears " << seen[pair.first] << " times in maxview.srs";
}

TEST(MaxviewMenu, TitlesInOrder)
{
    MenuScript script = menu_script();

    /* main.c's menu_item() finds "Show as icons" under the title at index 2, the View menu. */
    std::vector<std::string> expected = {"&File", "&Options", "&View", "&Help", "&MAXVIEW"};

    ASSERT_EQ(script.titles.size(), expected.size());

    for(size_t i = 0; i < expected.size(); i++) EXPECT_EQ(script.titles[i], expected[i]) << "title " << i;
}

TEST(MaxviewMenu, ViewMenuHasTheIconsItem)
{
    MenuScript script = menu_script();

    /* The View title is the third; its items follow it in the script. Find "Show as &icons" with CMD_ICONS. */
    bool found = false;

    for(const MenuItem &item : script.items)
        if(!item.separator && item.command_name == "CMD_ICONS")
        {
            EXPECT_EQ(item.text, "Show as &icons");
            found = true;
        }

    EXPECT_TRUE(found) << "CMD_ICONS is not on the bar";
}

} // namespace

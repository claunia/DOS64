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

#include <cctype>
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
    std::vector<std::string> expected = {"&File", "&Options", "&View", "&Groups", "&Help", "&MAXVIEW"};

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

/* ----- The DIALOG resources: their controls' values identify them when the code patches states (res.h),
 * so they must be unique within each dialog and never match a field's maximum length (a field keeps its
 * maximum in value until the program patches in its sap_field, and is found by label or kind instead);
 * and the MV_PREF_* constants must match the script. */

struct DlgControl
{
    std::string statement; /* BOX, FRAME, CHECK, ... */
    int         value;     /* the command/value argument, -1 when the statement has none */
    std::string value_name; /* the trailing comment */
};

static std::vector<std::pair<int, std::vector<DlgControl>>> dialog_scripts()
{
    std::vector<std::pair<int, std::vector<DlgControl>>> dialogs;
    std::vector<std::string>                             lines = lines_of(read_file("maxview.srs"));
    bool                                                in_block = false;

    for(const std::string &line : lines)
    {
        size_t p = line.find_first_not_of(" \t");

        if(p == std::string::npos || line[p] == ';') continue;

        std::string stripped = line.substr(p);

        if(!in_block && stripped.rfind("DIALOG", 0) == 0)
        {
            dialogs.push_back({atoi(stripped.c_str() + 6), {}});
            continue;
        }

        if(dialogs.empty()) continue;

        if(!in_block)
        {
            if(stripped == "BEGIN") in_block = true;
            continue;
        }

        if(stripped == "END")
        {
            in_block = false;
            continue;
        }

        size_t      sp = stripped.find_first_of(" \t");
        std::string kw = stripped.substr(0, sp);
        DlgControl  c{kw, -1, ""};

        if(kw == "BUTTON" || kw == "CHECK" || kw == "RADIO" || kw == "TEXT")
        {
            /* The value is the number after the label's closing quote, when the statement has one;
             * the search stops at the comment, so a comment's digits are not read as the value. */
            size_t q1 = stripped.find('"');
            size_t q2 = q1 == std::string::npos ? std::string::npos : stripped.find('"', q1 + 1);

            if(q2 != std::string::npos)
            {
                size_t end = stripped.find(';', q2);

                if(end == std::string::npos) end = stripped.size();

                size_t num = stripped.find_first_of("0123456789", q2);

                if(num != std::string::npos && num < end) c.value = atoi(stripped.c_str() + num);
            }
        }
        else if(kw == "FIELD")
        {
            /* The value is the field's max: the last number before its optional label, the flags or the
             * comment, read in full. Quoted sections are dropped first, so a label's digits are not read
             * as the max. */
            std::string bare;
            bool        in_quote = false;

            for(char ch : stripped)
            {
                if(ch == '"') { in_quote = !in_quote; continue; }
                if(!in_quote) bare += ch;
            }

            size_t end = bare.find(';');

            if(end == std::string::npos) end = bare.size();

            size_t num = std::string::npos;

            for(size_t i = 0; i < end; i++)
                if(isdigit((unsigned char)bare[i])) num = i;

            if(num != std::string::npos)
            {
                size_t start = num;

                while(start > 0 && isdigit((unsigned char)bare[start - 1])) start--;

                c.value = atoi(bare.c_str() + start);
            }
        }

        size_t semi = stripped.find(';');

        if(semi != std::string::npos)
        {
            size_t cs = stripped.find_first_not_of(" \t", semi + 1);

            if(cs != std::string::npos) c.value_name = stripped.substr(cs);
        }

        dialogs.back().second.push_back(c);
    }

    return dialogs;
}

TEST(MaxviewMenu, DialogValuesUnique)
{
    auto dialogs = dialog_scripts();

    ASSERT_FALSE(dialogs.empty()) << "no DIALOG resources found in maxview.srs";

    for(auto &dlg : dialogs)
    {
        std::map<int, int> seen;       /* values the code looks up with mv_find(): must be unique */
        std::map<int, int> field_max; /* a field's maximum length: not an identifier */

        for(const DlgControl &c : dlg.second)
        {
            if(c.value < 0) continue;

            /* Fields are found by label or kind, never by their maximum, so maximums may repeat among
             * themselves; what must not happen is a looked-up value matching a field's maximum, which
             * would make mv_find() return the field instead of the control meant. */
            if(c.statement == "FIELD")
            {
                field_max[c.value]++;
                continue;
            }

            seen[c.value]++;
            EXPECT_EQ(seen[c.value], 1) << "dialog " << dlg.first << ": value " << c.value << " used "
                                        << seen[c.value] << " times (" << c.statement << ")";
        }

        for(auto &f : field_max)
            EXPECT_EQ(seen.count(f.first), 0u) << "dialog " << dlg.first << ": value " << f.first
                                               << " is both a control's value and a field's maximum";
    }
}

TEST(MaxviewMenu, DialogValuesMatchResH)
{
    /* res.h's MV_PREF_* constants, named in the script's trailing comments. */
    std::map<std::string, int> values;
    int                        next = 0;

    for(const std::string &line : lines_of(read_file("res.h")))
    {
        size_t p = line.find("MV_PREF_");

        if(p == std::string::npos) continue;

        size_t end = line.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_", p);

        if(end == std::string::npos) end = line.size();

        std::string name = line.substr(p, end - p);
        int         value = next;
        size_t      eq = line.find('=', end);

        if(eq != std::string::npos) value = atoi(line.c_str() + eq + 1);

        values[name] = value;
        next         = value + 1;
    }

    ASSERT_FALSE(values.empty()) << "no MV_PREF_* found in res.h";

    int matched = 0;

    for(auto &dlg : dialog_scripts())
        for(const DlgControl &c : dlg.second)
        {
            if(c.value_name.rfind("MV_PREF_", 0) != 0) continue;
            ASSERT_TRUE(values.count(c.value_name)) << "unknown " << c.value_name;
            EXPECT_EQ(values[c.value_name], c.value) << c.value_name;
            matched++;
        }

    /* Every constant but the speed base (a code-side convention, not a control's value) is named in the
     * script. */
    size_t expected = values.size() - (values.count("MV_PREF_SPEED_BASE") ? 1 : 0);

    EXPECT_EQ(matched, (int)expected) << "every MV_PREF_* control value must be named in the script";
}

/* ----- The STRINGTABLE resource: each entry's trailing comment names its constant of mvstrings.h, and the
 * two must never drift apart. */

TEST(MaxviewMenu, StringTableMatchesMvstringsH)
{
    /* mvstrings.h's constants: the enum lines of the form `MV_STR_NAME = <id>,`. */
    std::map<std::string, int> values;

    for(const std::string &line : lines_of(read_file("mvstrings.h")))
    {
        size_t p = line.find_first_not_of(" \t");

        if(p == std::string::npos || line.compare(p, 7, "MV_STR_") != 0) continue;

        size_t end = line.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789", p);

        if(end == std::string::npos) continue;

        size_t eq = line.find('=', end);

        if(eq == std::string::npos) continue;

        values[line.substr(p, end - p)] = atoi(line.c_str() + eq + 1);
    }

    values.erase("MV_STR_NONE");  /* Slot 0, not a script entry. */
    values.erase("MV_STR_COUNT"); /* The array's size, not a string. */

    ASSERT_FALSE(values.empty()) << "no MV_STR_* constants found in mvstrings.h";

    /* The script's STRINGTABLE entries: <id> "<text>" ; MV_STR_NAME. The text may hold escaped quotes
     * and semicolons, so it is scanned rather than split. */
    std::map<int, std::string> entries;
    bool                        in_table = false, in_block = false;

    for(const std::string &line : lines_of(read_file("maxview.srs")))
    {
        size_t p = line.find_first_not_of(" \t");

        if(p == std::string::npos || line[p] == ';') continue;

        std::string stripped = line.substr(p);

        if(!in_table)
        {
            if(stripped.rfind("STRINGTABLE", 0) == 0) in_table = true;
            continue;
        }

        if(!in_block)
        {
            if(stripped == "BEGIN") in_block = true;
            continue;
        }

        if(stripped.rfind("END", 0) == 0)
        {
            in_block = in_table = false;
            continue;
        }

        size_t i = p;

        while(i < line.size() && isdigit((unsigned char)line[i])) i++;

        int id = atoi(line.substr(p, i - p).c_str());

        while(i < line.size() && isspace((unsigned char)line[i])) i++;

        if(i >= line.size() || line[i] != '"') continue;

        i++;

        while(i < line.size() && line[i] != '"')
        {
            if(line[i] == '\\' && i + 1 < line.size()) i++;
            i++;
        }

        if(i >= line.size()) continue;

        i++;

        while(i < line.size() && isspace((unsigned char)line[i])) i++;

        if(i >= line.size() || line[i] != ';') continue;

        std::string name = line.substr(i + 1);
        size_t      b     = name.find_first_not_of(" \t\r");
        size_t      e     = name.find_last_not_of(" \t\r");

        if(b == std::string::npos) continue;

        name = name.substr(b, e - b + 1);

        EXPECT_EQ(entries.count(id), 0u) << "string id " << id << " appears twice in maxview.srs";
        entries[id] = name;
    }

    ASSERT_FALSE(entries.empty()) << "no STRINGTABLE entries found in maxview.srs";

    int matched = 0;

    for(auto &e : entries)
    {
        ASSERT_TRUE(values.count(e.second)) << "unknown " << e.second << " in maxview.srs";
        EXPECT_EQ(values[e.second], e.first) << e.second;
        matched++;
    }

    EXPECT_EQ(matched, (int)values.size()) << "every MV_STR_* constant must be named in the script";
}

/* ----- The push buttons' standard (D437): every BUTTON of a dialog is at least 72 by 22 pixels, and none
 * ends nearer than 8 pixels of paper to its box's right and bottom borders. The host draws a dialog's
 * children 8 pixels across and 4 down from the box's origin, inside a 3-pixel border on those two edges,
 * so a button ends at w - 19 and h - 15 at most; buttons of a row stay 8 pixels apart. */

TEST(MaxviewMenu, DialogButtonsFollowTheStandard)
{
    struct Rect
    {
        int x, y, w, h;
    };

    std::vector<std::string> lines = lines_of(read_file("maxview.srs"));
    int                      dialog = 0, buttons = 0;
    Rect                     box{0, 0, 0, 0};
    std::vector<Rect>        row;

    for(const std::string &line : lines)
    {
        size_t p = line.find_first_not_of(" \t");

        if(p == std::string::npos || line[p] == ';') continue;

        std::string stripped = line.substr(p);
        Rect        r{0, 0, 0, 0};

        if(stripped.rfind("DIALOG", 0) == 0)
        {
            dialog = atoi(stripped.c_str() + 6);
            row.clear();
        }
        else if(dialog && sscanf(stripped.c_str(), "BOX %d,%d,%d,%d", &r.x, &r.y, &r.w, &r.h) == 4)
            box = r;
        else if(dialog && sscanf(stripped.c_str(), "BUTTON %d,%d,%d,%d", &r.x, &r.y, &r.w, &r.h) == 4)
        {
            buttons++;

            EXPECT_GE(r.w, 72) << "dialog " << dialog << ": " << stripped;
            EXPECT_GE(r.h, 22) << "dialog " << dialog << ": " << stripped;
            EXPECT_LE(r.x + r.w, box.w - 19) << "dialog " << dialog << ": " << stripped;
            EXPECT_LE(r.y + r.h, box.h - 15) << "dialog " << dialog << ": " << stripped;

            for(const Rect &o : row)
                EXPECT_TRUE(r.x >= o.x + o.w + 8 || o.x >= r.x + r.w + 8 || r.y >= o.y + o.h || o.y >= r.y + r.h)
                    << "dialog " << dialog << ": " << stripped << " is nearer than 8 pixels to another button";

            row.push_back(r);
        }
        else if(stripped == "END")
            dialog = 0;
    }

    EXPECT_GT(buttons, 0) << "no BUTTON found in maxview.srs";
}

} // namespace
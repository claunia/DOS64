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
 * @file desktop_tests.cpp
 * @brief Unit tests for MAXVIEW's desktop model: items' kinds, orders, wildcards and information lines, the folder
 *        tree, and the grid of icons and text.
 */

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "grid.h"
#include "items.h"
#include "tree.h"

namespace
{

item *Add(item_list &l, const char *name, uint8_t attributes, uint64_t size = 0, uint32_t when = 0)
{
    item *it       = items_add(&l, items_kind_of(name, attributes), name);
    it->size       = size;
    it->when       = when;
    it->attributes = attributes;
    return it;
}

std::vector<std::string> Names(const item_list &l)
{
    std::vector<std::string> out;

    for(int i = 0; i < l.count; i++) out.push_back(l.items[i].name);

    return out;
}

TEST(MaxviewItems, Kinds)
{
    EXPECT_EQ(items_kind_of("EDIT.EXE", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("go.bat", 0), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("README.TXT", 0), ITEM_DOCUMENT);
    EXPECT_EQ(items_kind_of("NOTYPE", 0), ITEM_DOCUMENT);
    EXPECT_EQ(items_kind_of("DOS64", 0x10), ITEM_FOLDER);
    EXPECT_STREQ(items_type("archive.tar.gz"), "gz");
    EXPECT_STREQ(items_type(".hidden"), "");
}

TEST(MaxviewItems, Wildcards)
{
    EXPECT_TRUE(items_match("*.*", "ANYTHING"));
    EXPECT_TRUE(items_match("*.BAT", "autoexec.bat"));
    EXPECT_FALSE(items_match("*.BAT", "AUTOEXEC.BAK"));
    EXPECT_TRUE(items_match("CHAP*.*", "CHAPTER1.DOC"));
    EXPECT_TRUE(items_match("CHAP*.*", "CHAP"));
    EXPECT_TRUE(items_match("???.*", "ABC.TXT"));
    EXPECT_FALSE(items_match("???.*", "ABCD.TXT"));
    EXPECT_TRUE(items_match("*.", "NOTYPE"));
    EXPECT_FALSE(items_match("*.", "HAS.TYPE"));
    EXPECT_TRUE(items_match("a long*", "A Long File Name.txt"));
    EXPECT_TRUE(items_match("*", "HAS.TYPE"));
    EXPECT_TRUE(items_match("NOTYPE.*", "NOTYPE"));
    EXPECT_TRUE(items_match("NOTY??", "NOTY"));
}

TEST(MaxviewItems, WildcardsTakeCharacters)
{
    // ΑΒΓΔ.TXT, four Greek letters of two bytes each: ? is one character, not one byte.
    EXPECT_TRUE(items_match("????.TXT", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT"));
    EXPECT_FALSE(items_match("???.TXT", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT"));
    EXPECT_TRUE(items_match("????????.TXT", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT")) << "? at a dot matches nothing";
    EXPECT_TRUE(items_match("?\xCE\x92*.*", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT"));

    // Letters beyond ASCII match whatever their case: αβγδ.txt is ΑΒΓΔ.TXT, café is CAFÉ.
    EXPECT_TRUE(items_match("\xCE\xB1\xCE\xB2\xCE\xB3\xCE\xB4.txt", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT"));
    EXPECT_TRUE(items_match("CAF\xC3\x89.*", "caf\xC3\xA9.doc"));
    EXPECT_FALSE(items_match("CAFE.*", "caf\xC3\xA9.doc"));
    EXPECT_TRUE(items_match("*\xD0\xBA\xD0\xB0", "\xD0\x9A\xD0\x90"));
}

TEST(MaxviewItems, Orders)
{
    item_list l{};

    Add(l, "ZETA.TXT", 0, 10, 3);
    Add(l, "SUB", 0x10);
    Add(l, "ALPHA.EXE", 0, 300, 1);
    Add(l, "BETA.BAT", 0, 20, 2);
    Add(l, "AAA", 0x10);
    items_add(&l, ITEM_NEW_FOLDER, "New Folder");

    items_sort(&l, ORDER_NAME);
    EXPECT_EQ(Names(l), (std::vector<std::string>{"New Folder", "AAA", "SUB", "ALPHA.EXE", "BETA.BAT", "ZETA.TXT"}));

    items_sort(&l, ORDER_TYPE);
    EXPECT_EQ(Names(l), (std::vector<std::string>{"New Folder", "AAA", "SUB", "BETA.BAT", "ALPHA.EXE", "ZETA.TXT"}));

    items_sort(&l, ORDER_SIZE);
    EXPECT_EQ(Names(l), (std::vector<std::string>{"New Folder", "AAA", "SUB", "ALPHA.EXE", "BETA.BAT", "ZETA.TXT"}));

    items_sort(&l, ORDER_DATE);
    EXPECT_EQ(Names(l), (std::vector<std::string>{"New Folder", "AAA", "SUB", "ZETA.TXT", "BETA.BAT", "ALPHA.EXE"}));

    items_free(&l);
}

TEST(MaxviewItems, InformationLine)
{
    item_list l{};
    char      line[128];

    items_add(&l, ITEM_NEW_FOLDER, "New Folder");
    Add(l, "SUB", 0x10);
    Add(l, "A.TXT", 0, 6323000);
    Add(l, "B.TXT", 0, 154);

    items_info(&l, ORDER_TYPE, true, line, sizeof(line));
    EXPECT_STREQ(line, "1 folder(s).  6,323,154 bytes in 2 file(s) sorted by type.");
    items_info(&l, ORDER_TYPE, false, line, sizeof(line));
    EXPECT_STREQ(line, "1 folder(s).  6,323,154 bytes in 2 file(s).");

    char n[32];

    items_thousands(0, n, sizeof(n));
    EXPECT_STREQ(n, "0");
    items_thousands(999, n, sizeof(n));
    EXPECT_STREQ(n, "999");
    items_thousands(1000, n, sizeof(n));
    EXPECT_STREQ(n, "1,000");
    items_free(&l);
}

/** A made-up disk: each folder's subfolders. */
std::map<std::string, std::vector<std::string>> disk = {
    {                       "C:\\", {"DRDOS", "VENTURA", "TYPESET"}},
    {                  "C:\\DRDOS",                         {"TMP"}},
    {             "C:\\DRDOS\\TMP",                              {}},
    {                "C:\\VENTURA",                        {"DICT"}},
    {          "C:\\VENTURA\\DICT",                              {}},
    {                "C:\\TYPESET",                      {"LEVEL2"}},
    {        "C:\\TYPESET\\LEVEL2",                      {"LEVEL3"}},
    {"C:\\TYPESET\\LEVEL2\\LEVEL3",                              {}},
};

int List(void *, const char *path, char (*names)[ITEM_NAME], int max)
{
    auto found = disk.find(path);
    int  n     = 0;

    if(found == disk.end()) return 0;

    for(auto &name : found->second)
        if(n < max) std::strcpy(names[n++], name.c_str());

    return (int)found->second.size() < max ? (int)found->second.size() : n;
}

std::vector<std::string> Shown(const tree &t)
{
    std::vector<std::string> out;

    for(int i = 0; i < t.count; i++)
        out.push_back(std::string(t.nodes[i].depth, ' ') +
                      (t.nodes[i].has_children ? (t.nodes[i].open ? "-" : "+") : "") + t.nodes[i].name);

    return out;
}

TEST(MaxviewTree, OpensAndCloses)
{
    tree t{};

    t.list = List;
    ASSERT_TRUE(tree_load(&t, "C:\\"));
    EXPECT_EQ(Shown(t), (std::vector<std::string>{"-C:\\", " +DRDOS", " +TYPESET", " +VENTURA"}));

    char path[256];

    tree_path(&t, 2, path, sizeof(path));
    EXPECT_STREQ(path, "C:\\TYPESET");

    tree_open(&t, 2, true);
    EXPECT_EQ(Shown(t),
              (std::vector<std::string>{"-C:\\", " +DRDOS", " -TYPESET", "  -LEVEL2", "   LEVEL3", " +VENTURA"}));
    tree_path(&t, 4, path, sizeof(path));
    EXPECT_STREQ(path, "C:\\TYPESET\\LEVEL2\\LEVEL3");

    tree_close(&t, 2);
    EXPECT_EQ(Shown(t), (std::vector<std::string>{"-C:\\", " +DRDOS", " +TYPESET", " +VENTURA"}));

    // Finding a folder opens the ones on the way.
    EXPECT_EQ(tree_find(&t, "C:\\VENTURA\\DICT"), 4);
    EXPECT_EQ(tree_find(&t, "c:\\drdos"), 1);
    EXPECT_EQ(tree_find(&t, "C:\\NOWHERE"), -1);
    tree_free(&t);
}

/** Shows a folder by its path in brackets, as MAXVIEW shows one by its alias. */
void ShowByPath(void *, const char *path, const char *, char *out, size_t size)
{ std::snprintf(out, size, "[%s]", path); }

TEST(MaxviewTree, FoldersAreShownAsTheShowerSays)
{
    tree t{};

    t.list = List;
    ASSERT_TRUE(tree_load(&t, "C:\\"));
    EXPECT_STREQ(t.nodes[1].shown, "DRDOS") << "by its name without one";
    tree_free(&t);

    t      = tree{};
    t.list = List;
    t.show = ShowByPath;
    ASSERT_TRUE(tree_load(&t, "C:\\"));
    EXPECT_STREQ(t.nodes[0].shown, "C:\\");
    EXPECT_STREQ(t.nodes[1].shown, "[C:\\DRDOS]");
    EXPECT_STREQ(t.nodes[1].name, "DRDOS") << "the name kept for its path";
    tree_open(&t, 1, false);
    EXPECT_STREQ(t.nodes[2].shown, "[C:\\DRDOS\\TMP]");
    tree_free(&t);
}

TEST(MaxviewGrid, IconsAndText)
{
    grid g = grid_make({10, 20, 600, 150}, false);

    EXPECT_EQ(g.columns, 6);
    EXPECT_EQ(g.cell_w, 100);
    EXPECT_EQ(g.rows, 3);
    EXPECT_EQ(grid_total_rows(&g, 13), 3);

    gfx_rect c = grid_cell(&g, 7, 0);

    EXPECT_EQ(c.x, 110);
    EXPECT_EQ(c.y, 20 + GRID_ICON_H);
    EXPECT_EQ(grid_at(&g, 0, 13, c.x + 5, c.y + 5), 7);
    EXPECT_EQ(grid_at(&g, 1, 13, c.x + 5, c.y + 5), 13 > 13 ? 13 : -1);  // Past the last item.
    EXPECT_EQ(grid_at(&g, 0, 13, 5, 25), -1);

    EXPECT_EQ(grid_scroll_to(&g, 0, 20), 1);
    EXPECT_EQ(grid_scroll_to(&g, 3, 2), 0);
    EXPECT_EQ(grid_scroll_to(&g, 1, 7), 1);

    // A group's shortcuts get wider cells, so that a label such as "Control Panel" is whole.
    grid s = grid_make_icons({10, 20, 600, 150}, GRID_SHORTCUT_W);

    EXPECT_EQ(s.columns, 4);
    EXPECT_EQ(s.cell_w, 150);
    EXPECT_EQ(s.rows, 3);
    EXPECT_GE(s.cell_w / 8, 13);
    EXPECT_EQ(grid_at(&s, 0, 5, 10 + 150 + 5, 25), 1);

    grid narrow = grid_make_icons({0, 0, 100, 150}, GRID_SHORTCUT_W);

    EXPECT_EQ(narrow.columns, 1);
    EXPECT_EQ(narrow.cell_w, 100);

    grid t = grid_make({0, 0, 300, 160}, true);

    EXPECT_EQ(t.columns, 1);
    EXPECT_EQ(t.rows, 10);
    EXPECT_EQ(grid_at(&t, 2, 30, 50, 17), 3);
}

}  // namespace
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
 * @file tree_tests.cpp
 * @brief Unit tests for MAXVIEW's tree of folders (tree.c) on a made-up disk: finding a folder, which opens the
 *        folders on the way to it, and looking one up among those shown, which opens nothing.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C"
{
#include "tree.h"
}

namespace
{

/** A made-up disk: each folder's subfolders. */
std::map<std::string, std::vector<std::string>> disk = {
    {"C:\\", {"DRDOS", "TYPESET", "VENTURA"}},
    {"C:\\DRDOS", {}},
    {"C:\\TYPESET", {"LEVEL2"}},
    {"C:\\TYPESET\\LEVEL2", {"LEVEL3"}},
    {"C:\\TYPESET\\LEVEL2\\LEVEL3", {}},
    {"C:\\VENTURA", {}},
};

int List(void *, const char *path, char (*names)[ITEM_NAME], int max)
{
    auto found = disk.find(path);
    int  n     = 0;

    if(found == disk.end()) return 0;

    for(auto &name : found->second)
        if(n < max) std::strcpy(names[n++], name.c_str());

    return n;
}

/** The shown folders, each indented by its depth, with - when it is open and + when it has hidden subfolders. */
std::vector<std::string> Shown(const tree &t)
{
    std::vector<std::string> out;

    for(int i = 0; i < t.count; i++)
        out.push_back(std::string(t.nodes[i].depth, ' ') +
                      (t.nodes[i].has_children ? (t.nodes[i].open ? "-" : "+") : "") + t.nodes[i].name);

    return out;
}

/* Finding a folder opens the folders on the way to it. */
TEST(MaxviewTree, FindingAFolderOpensTheWay)
{
    tree t{};

    t.list = List;
    ASSERT_TRUE(tree_load(&t, "C:\\"));
    EXPECT_EQ(tree_find(&t, "C:\\TYPESET\\LEVEL2"), 3);
    EXPECT_EQ(Shown(t), (std::vector<std::string>{"-C:\\", " DRDOS", " -TYPESET", "  +LEVEL2", " VENTURA"}));
    tree_free(&t);
}

/* Looking a folder up among those shown opens nothing: a folder closed on the way to it stays closed. */
TEST(MaxviewTree, AnIndexLookupOpensNothing)
{
    tree t{};

    t.list = List;
    ASSERT_TRUE(tree_load(&t, "C:\\"));
    ASSERT_EQ(tree_find(&t, "C:\\TYPESET\\LEVEL2"), 3);

    tree_close(&t, 2);
    EXPECT_EQ(tree_index(&t, "C:\\TYPESET\\LEVEL2"), -1);
    EXPECT_EQ(Shown(t), (std::vector<std::string>{"-C:\\", " DRDOS", " +TYPESET", " VENTURA"}));
    EXPECT_EQ(tree_index(&t, "c:\\ventura"), 3);
    tree_free(&t);
}

/* Opening every level below an open folder opens those below its open subfolders too. */
TEST(MaxviewTree, OpeningAllLevelsGoesThroughOpenSubfolders)
{
    tree t{};

    t.list = List;
    ASSERT_TRUE(tree_load(&t, "C:\\"));
    tree_open(&t, 2, false);  // TYPESET open, LEVEL2 closed below it

    tree_open(&t, 0, true);
    EXPECT_EQ(Shown(t),
              (std::vector<std::string>{"-C:\\", " DRDOS", " -TYPESET", "  -LEVEL2", "   LEVEL3", " VENTURA"}));
    tree_free(&t);
}

}  // namespace

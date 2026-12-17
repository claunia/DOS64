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
 * @file glob_tests.cpp
 * @brief Tests for the SDK POSIX shim's glob(), in a directory tree made for them on the host.
 */

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "../../../sdk/libdos64/include/glob.h"

namespace
{

namespace fs = std::filesystem;

class Glob : public ::testing::Test
{
protected:
    fs::path root;

    void SetUp() override
    {
        root = fs::temp_directory_path() /
               ("dos64-glob-" + std::to_string(::testing::UnitTest::GetInstance()->random_seed()));
        fs::remove_all(root);
        fs::create_directories(root / "Sub" / "Deep");

        for(const char *name : {"Alpha.txt", "beta.TXT", "gamma.doc", ".hidden.txt", "Sub/one.txt", "Sub/Deep/two.txt"})
            std::ofstream(root / name) << "x";
    }

    void TearDown() override { fs::remove_all(root); }

    std::vector<std::string> run(const std::string &pattern, int flags = 0, int *result = nullptr)
    {
        glob_t                   found{};
        int                      r = glob((root.string() + "/" + pattern).c_str(), flags, nullptr, &found);
        std::vector<std::string> names;

        for(size_t i = 0; i < found.gl_pathc; i++)
            names.push_back(fs::path(found.gl_pathv[found.gl_offs + i]).lexically_relative(root).generic_string());

        if(result) *result = r;

        globfree(&found);
        return names;
    }
};

}  // namespace

TEST_F(Glob, MatchesIgnoringCaseAndSorts)
{
    EXPECT_EQ(run("*.txt"), (std::vector<std::string>{"Alpha.txt", "beta.TXT"}));
    EXPECT_EQ(run("[ab]*"), (std::vector<std::string>{"Alpha.txt", "beta.TXT"}));
}

TEST_F(Glob, HiddenNamesNeedAPeriod) { EXPECT_EQ(run(".*.txt"), (std::vector<std::string>{".hidden.txt"})); }

TEST_F(Glob, ComponentsAndLiterals)
{
    EXPECT_EQ(run("*/*.txt"), (std::vector<std::string>{"Sub/one.txt"}));
    // Components without wildcards are taken as they are: the host's file system, unlike DOS64's, minds their case.
    EXPECT_EQ(run("Sub/*/two.txt"), (std::vector<std::string>{"Sub/Deep/two.txt"}));
    EXPECT_EQ(run("Sub/one.txt"), (std::vector<std::string>{"Sub/one.txt"}));
}

TEST_F(Glob, NoMatchAndNoCheck)
{
    int result = 0;

    EXPECT_TRUE(run("*.exe", 0, &result).empty());
    EXPECT_EQ(result, GLOB_NOMATCH);
    EXPECT_EQ(run("*.exe", GLOB_NOCHECK, &result), (std::vector<std::string>{"*.exe"}));
    EXPECT_EQ(result, 0);
}

TEST_F(Glob, MarkAndAppend)
{
    EXPECT_EQ(run("S*", GLOB_MARK), (std::vector<std::string>{"Sub/"}));

    glob_t found{};

    glob((root.string() + "/*.doc").c_str(), 0, nullptr, &found);
    glob((root.string() + "/Sub/*.txt").c_str(), GLOB_APPEND, nullptr, &found);
    ASSERT_EQ(found.gl_pathc, 2u);
    EXPECT_NE(std::string(found.gl_pathv[0]).find("gamma.doc"), std::string::npos);
    EXPECT_NE(std::string(found.gl_pathv[1]).find("one.txt"), std::string::npos);
    EXPECT_EQ(found.gl_pathv[2], nullptr);
    globfree(&found);
}

TEST_F(Glob, Offsets)
{
    glob_t found{};

    found.gl_offs = 2;
    ASSERT_EQ(glob((root.string() + "/*.doc").c_str(), GLOB_DOOFFS, nullptr, &found), 0);
    EXPECT_EQ(found.gl_pathv[0], nullptr);
    EXPECT_EQ(found.gl_pathv[1], nullptr);
    EXPECT_NE(std::string(found.gl_pathv[2]).find("gamma.doc"), std::string::npos);
    globfree(&found);
}
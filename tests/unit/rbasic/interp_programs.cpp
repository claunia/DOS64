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
 * @file interp_programs.cpp
 * @brief The suite of BASIC programs: each of programs/NAME.BAS checked and run, its output compared with NAME.OUT.
 *
 * Every expected output is what QBasic 1.1 showed for the program on MS-DOS 6.22: run with QBASIC /RUN, its screen
 * read back. A program QBasic would not run, or that stopped with a run-time error, ends its output with the error's
 * message (`ERROR: ...`) and the line QBasic showed it on (`AT: ...`, as listed). Lines are compared without the
 * blanks at their ends, as a screen does not keep them. NAME.IN, when there is one, holds the lines typed at the
 * program's INPUTs.
 */

#include "interp_helpers.h"

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

static fs::path programs_dir() { return fs::path(__FILE__).parent_path() / "programs"; }

static std::string read_file(const fs::path &p)
{
    std::ifstream     in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

class Programs : public ::testing::TestWithParam<std::string>
{
};

TEST_P(Programs, GivesQBasicsOutput)
{
    fs::path                bas      = programs_dir() / (GetParam() + ".BAS");
    std::string             expected = read_file(programs_dir() / (GetParam() + ".OUT"));
    std::string             text     = read_file(bas);
    // NAME.IN holds what is typed at the program's INPUTs, a line each
    std::deque<std::string> typed;
    fs::path                in = programs_dir() / (GetParam() + ".IN");
    if(fs::exists(in))
    {
        std::istringstream lines(read_file(in));
        for(std::string line; std::getline(lines, line);) typed.push_back(line);
    }
    EXPECT_EQ(trim_output(run_program(text, typed)), trim_output(expected));
}

static std::vector<std::string> program_names()
{
    std::vector<std::string> names;
    for(const auto &e : fs::directory_iterator(programs_dir()))
        if(e.path().extension() == ".BAS") names.push_back(e.path().stem().string());
    std::sort(names.begin(), names.end());
    return names;
}

INSTANTIATE_TEST_SUITE_P(Suite, Programs, ::testing::ValuesIn(program_names()),
                         [](const ::testing::TestParamInfo<std::string> &info) { return info.param; });

TEST(Programs, SuiteIsThere) { EXPECT_GE(program_names().size(), 50u); }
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
 * @file comp_programs.cpp
 * @brief The suite of BASIC programs compiled: each of programs/NAME.BAS compiled to x86-64, its code run on the host
 *        with the runtime's table, and its output compared with NAME.OUT, which QBasic 1.1 gave.
 *
 * The program section the compiler writes is copied into executable memory and run as RBRT.OVL runs it, on the same
 * test host as the interpreter's tests (interp_helpers.h). Compiled with /D, a program gives what the interpreter
 * gives; without it, the programs that do not overflow give the same.
 */

#include "comp_helpers.h"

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

static std::deque<std::string> typed_lines(const std::string &name)
{
    std::deque<std::string> typed;
    fs::path                in = programs_dir() / (name + ".IN");
    if(fs::exists(in))
    {
        std::istringstream lines(read_file(in));
        for(std::string line; std::getline(lines, line);) typed.push_back(line);
    }
    return typed;
}

class CompiledPrograms : public ::testing::TestWithParam<std::string>
{
};

/** Whether a program loads another, which only the interpreter can: CHAIN, RUN file$ (D339). */
static bool loads_another(const std::string &text)
{ return text.find("CHAIN \"") != std::string::npos || text.find("RUN \"") != std::string::npos; }

TEST_P(CompiledPrograms, GiveQBasicsOutputWithChecks)
{
    std::string expected = read_file(programs_dir() / (GetParam() + ".OUT"));
    std::string text     = read_file(programs_dir() / (GetParam() + ".BAS"));
    if(loads_another(text)) GTEST_SKIP() << "loads another program";
    rbx_options o = {};
    o.checks      = true;
    o.count       = true;
    EXPECT_EQ(trim_output(run_compiled(text, o, typed_lines(GetParam()))), trim_output(expected));
}

TEST_P(CompiledPrograms, GiveQBasicsOutputWithoutChecks)
{
    std::string expected = read_file(programs_dir() / (GetParam() + ".OUT"));
    // What only /D catches, and programs that loop until the tests stop them
    for(const char *only : {"Overflow", "Subscript out of range", "Out of stack space", "TIMEOUT"})
        if(expected.find(only) != std::string::npos) GTEST_SKIP() << "needs /D";
    std::string text = read_file(programs_dir() / (GetParam() + ".BAS"));
    if(loads_another(text)) GTEST_SKIP() << "loads another program";
    EXPECT_EQ(trim_output(run_compiled(text, rbx_options{}, typed_lines(GetParam()))), trim_output(expected));
}

static std::vector<std::string> program_names()
{
    std::vector<std::string> names;
    for(const auto &e : fs::directory_iterator(programs_dir()))
        if(e.path().extension() == ".BAS") names.push_back(e.path().stem().string());
    std::sort(names.begin(), names.end());
    return names;
}

INSTANTIATE_TEST_SUITE_P(Suite, CompiledPrograms, ::testing::ValuesIn(program_names()),
                         [](const ::testing::TestParamInfo<std::string> &info) { return info.param; });
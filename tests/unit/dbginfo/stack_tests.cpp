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
 * @file stack_tests.cpp
 * @brief Tests of DEBUG's call stack (.K, .F, .V): frames walked from a DLL into the program to the end of the stack,
 * with their functions, arguments, files and lines, a frame chosen and its locals, on images the SDK built.
 */

#include <string>

#include <gtest/gtest.h>

#include "program.h"

namespace
{

constexpr uint64_t vars_base  = 0x140000000;
constexpr uint64_t lib_base   = 0x180000000;
constexpr uint64_t stack_base = 0x10000000;

/**
 * vars.exe stopped in lib_scale of lib.dll, called by walk, called by dos64_start, whose return address is 0: the
 * stack's end. Each frame's slots are where the images' CFI and DWARF put them.
 */
struct stack_test : ::testing::Test
{
    debugged d;
    uint64_t rsp   = stack_base + 0x100;
    uint64_t walk  = 0;  ///< walk's RSP.
    uint64_t start = 0;  ///< dos64_start's RSP.

    void prepare(const char *dll)
    {
        d.load("vars.exe", vars_base);
        d.load(dll, lib_base);
        d.program.stack(stack_base, 0x1000);

        walk  = rsp + 0x10;
        start = walk + 0x50;

        // lib_scale(value, factor), after its push: factor at RSP, value at RSP + 4, CFA RSP + 16.
        d.program.put32(rsp, 3);
        d.program.put32(rsp + 4, 60);
        d.program.put64(rsp + 8, vars_base + 0x1092);

        // walk(list, limit): CFA RSP + 0x50.
        d.program.put64(walk + 0x40, start + 0x28);  // list, dos64_start's own
        d.program.put32(walk + 0x3C, 0);             // limit
        d.program.put32(walk + 0x38, 60);            // total
        d.program.put64(walk + 0x48, vars_base + 0x10DF);

        // dos64_start: local at RSP + 0x44, own at RSP + 0x28; its return address 0 ends the stack.
        d.program.put32(start + 0x44, 5);
        d.program.put32(start + 0x28, 3);
        d.program.put64(start + 0x30, 0);
        d.program.put64(start + 0x38, 0);
        d.program.put64(start + 0x48, 0);
        d.stop(lib_base + 0x1017, rsp);
    }

    std::vector<std::string> lines(const std::string &text)
    {
        std::vector<std::string> out;
        size_t                   at = 0;

        while(at <= text.size())
        {
            size_t end = text.find('\n', at);

            if(end == std::string::npos) end = text.size();

            out.push_back(text.substr(at, end - at));
            at = end + 1;
        }

        return out;
    }
};

TEST_F(stack_test, WalksFromTheDllToTheEnd)
{
    prepare("lib.dll");

    std::vector<std::string> k = lines(d.run(".K"));

    ASSERT_EQ(k.size(), 3u) << d.run(".K");
    EXPECT_EQ(k[0].rfind(">0  0000000180001017  lib_scale(value=60, factor=3)  ", 0), 0u) << k[0];
    EXPECT_NE(k[0].find("lib.c:29"), std::string::npos) << k[0];
    EXPECT_EQ(k[1].rfind(" 1  0000000140001092  walk(list=0x0000000010000188, limit=0)  ", 0), 0u) << k[1];
    EXPECT_NE(k[1].find("vars.c:86"), std::string::npos) << k[1];
    EXPECT_EQ(k[2].rfind(" 2  00000001400010DF  dos64_start()  ", 0), 0u) << k[2];
    EXPECT_NE(k[2].find("vars.c:94"), std::string::npos) << k[2];
}

TEST_F(stack_test, ChoosesAFrameAndShowsItsLocals)
{
    prepare("lib.dll");

    EXPECT_EQ(d.run(".V"), "int value = 60\nint factor = 3");
    EXPECT_EQ(d.run(".F").rfind(">0  0000000180001017  lib_scale", 0), 0u);
    EXPECT_EQ(d.run(".F 1").rfind(">1  0000000140001092  walk", 0), 0u);
    EXPECT_EQ(d.run(".V"), "struct node *list = 0x0000000010000188\nint limit = 0\nint total = 60");
    EXPECT_EQ(d.print("list->value"), "(int) 3");
    EXPECT_EQ(d.run(".F 2").rfind(">2  00000001400010DF  dos64_start", 0), 0u);
    EXPECT_EQ(d.run(".V"), "int local = 5\nstruct node own = {value = 3, name = 0x0000000000000000, next = "
                           "0x0000000000000000}");

    // The chosen frame is marked in the stack, and a new stop chooses frame 0 again.
    EXPECT_NE(d.run(".K").find("\n>2  "), std::string::npos);
    EXPECT_EQ(d.run(".F 3"), "There are 3 frames");
    EXPECT_EQ(d.run(".F x"), "(refused)");
    d.stop(lib_base + 0x1017, rsp);
    EXPECT_EQ(d.run(".F").rfind(">0  ", 0), 0u);
}

TEST_F(stack_test, AFrameWithoutDebuggingInformation)
{
    prepare("libframes.dll");

    std::vector<std::string> k = lines(d.run(".K"));

    ASSERT_EQ(k.size(), 3u) << d.run(".K");
    EXPECT_EQ(k[0], ">0  0000000180001017  lib_scale+17  libframes.dll");
    EXPECT_EQ(k[1].rfind(" 1  0000000140001092  walk(list=0x0000000010000188, limit=0)  ", 0), 0u) << k[1];
    EXPECT_EQ(d.run(".V"), "No debugging information for this frame");
}

/** progopt.exe, built with -O2: a call inlined into a function is a frame of its own. */
TEST_F(stack_test, InlinedCallsAreFrames)
{
    d.load("progopt.exe", vars_base);
    d.load("lib.dll", lib_base);
    d.program.stack(stack_base, 0x1000);

    // In add_points, at twice's code: RSP holds the return into dos64_start, whose CFA is its RSP + 48.
    d.program.put64(rsp, vars_base + 0x1028);
    d.program.put64(rsp + 8 + 40, 0);
    d.stop(vars_base + 0x100A, rsp,
           {
               {DW_X86_RCX, 0x1000},
               {DW_X86_RDX, 0x2000}
    });

    std::vector<std::string> k = lines(d.run(".K"));

    ASSERT_EQ(k.size(), 3u) << d.run(".K");
    EXPECT_EQ(k[0].rfind(">0  000000014000100A  twice(", 0), 0u) << k[0];
    EXPECT_NE(k[0].find(") inlined  ./prog.c:"), std::string::npos) << k[0];
    EXPECT_EQ(k[1], " 1  000000014000100A  add_points(a=0x0000000000001000, b=0x0000000000002000)  ./prog.c:58");
    EXPECT_EQ(k[2].rfind(" 2  0000000140001028  dos64_start()  ./prog.c:", 0), 0u) << k[2];

    // The inlined call sees its own parameter, the function its own.
    EXPECT_EQ(d.print("a"), "No symbol \"a\" in the current context");
    d.run(".F 1");
    EXPECT_EQ(d.print("a"), "(const point_t *) 0x0000000000001000");
}

TEST_F(stack_test, WithoutAProgram)
{
    d.load("vars.exe", vars_base);

    EXPECT_EQ(d.run(".K"), "No program is stopped");
    EXPECT_EQ(d.run(".F 1"), "No program is stopped");
    EXPECT_EQ(d.run(".V"), "No program is stopped");
    EXPECT_EQ(d.run(".K 1"), "(refused)");

    insp_ended(d.inspect.get());
    EXPECT_EQ(d.print("local"), "No symbol \"local\" in the current context");
}

TEST_F(stack_test, AFramePointerOutOfEveryImageEndsTheStack)
{
    d.load("vars.exe", vars_base);
    d.program.stack(stack_base, 0x1000);

    // In the import thunk, which has no CFI, RBP pointing at a frame whose return address is in no image.
    d.program.put64(rsp, rsp + 0x40);
    d.program.put64(rsp + 8, 0x5000);
    d.stop(vars_base + 0x1100, rsp,
           {
               {DW_X86_RBP, rsp}
    });

    EXPECT_EQ(d.run(".K"), ">0  0000000140001100  vars.exe+1100");
}

TEST_F(stack_test, WhereTheStackCannotBeFollowed)
{
    d.load("vars.exe", vars_base);
    d.program.stack(stack_base, 0x1000);

    // In walk, its return address unreadable.
    d.stop(vars_base + 0x104F, stack_base + 0x1000 - 0x20);

    std::vector<std::string> k = lines(d.run(".K"));

    ASSERT_EQ(k.size(), 2u) << d.run(".K");
    EXPECT_EQ(k[1], "The stack cannot be followed further");
}

}  // namespace
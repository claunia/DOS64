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
 * @file breakpoint_tests.cpp
 * @brief Tests of DEBUG's breakpoints (.BP, .BL, .BC, .BD, .BE): their places, hits and conditions, on the images
 * the SDK built.
 */

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

#include "bp.h"
#include "debugged.h"
#include "expr.h"

namespace
{

/** Runs a breakpoint command, giving what it printed; *ok is what it returned. */
std::string run(bp_table *table, const src_session *session, const char *line, bool *ok = nullptr)
{
    char  *text = nullptr;
    size_t size = 0;
    FILE  *out  = open_memstream(&text, &size);
    bool   done = bp_command(table, session, line, out);

    fclose(out);

    std::string result(text, size);

    free(text);

    if(ok) *ok = done;

    return result;
}

TEST(breakpoints, SetsThemOnFunctionsLinesAndAddresses)
{
    program  p;
    bp_table table{};
    bool     ok;

    std::string out = run(&table, &p.session, ".BP add_points", &ok);
    ASSERT_TRUE(ok);

    const dbg_function *add_points = dbg_function_named(&p.info(), "add_points");
    uint64_t            body       = dbg_function_body(&p.info(), add_points);

    EXPECT_EQ(table.list[0].number, 1u);
    ASSERT_EQ(table.list[0].address_count, 1u);
    EXPECT_EQ(table.list[0].addresses[0], body);
    EXPECT_EQ(body, address_of(p, line_of("int sum = a->x + b->x;")));
    EXPECT_NE(out.find("Breakpoint 1 at "), std::string::npos) << out;
    EXPECT_NE(out.find("add_points+"), std::string::npos) << out;
    EXPECT_NE(out.find("prog.c:" + std::to_string(line_of("int sum = a->x + b->x;"))), std::string::npos) << out;

    uint32_t line = line_of("total += square;");

    out = run(&table, &p.session, (".bp prog.c:" + std::to_string(line)).c_str(), &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(table.list[1].number, 2u);
    ASSERT_EQ(table.list[1].address_count, 1u);
    EXPECT_EQ(table.list[1].addresses[0], address_of(p, line));

    out = run(&table, &p.session, ".BP 0x140001000", &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ(table.list[2].address_count, 1u);
    EXPECT_EQ(table.list[2].addresses[0], 0x140001000u);

    // A function of the DLL, by its name.
    out = run(&table, &p.session, ".BP lib_scale", &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ(table.list[3].address_count, 1u);
    EXPECT_EQ(src_image_at(&p.session, table.list[3].addresses[0]), &p.session.images[1]);

    uint64_t places[16];

    EXPECT_EQ(bp_addresses(&table, places, 16), 4u);
    EXPECT_EQ(bp_at(&table, body), &table.list[0]);
    EXPECT_EQ(bp_at(&table, body + 1), nullptr);
}

TEST(breakpoints, TakesEveryPlaceAFunctionWasInlinedAt)
{
    program  p;
    bp_table table{};
    bool     ok;

    run(&table, &p.session, ".BP twice", &ok);
    ASSERT_TRUE(ok);
    ASSERT_GE(table.list[0].address_count, 1u);

    // twice is always inlined: its place is in add_points.
    const dbg_function *add_points = dbg_function_named(&p.info(), "add_points");

    EXPECT_TRUE(dbg_function_holds(&p.info(), add_points, table.list[0].addresses[0]));
}

TEST(breakpoints, WaitForTheImageThatHasThem)
{
    program  p(false);
    bp_table table{};
    bool     ok;

    std::string out = run(&table, &p.session, ".BP lib_scale", &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(out, "Breakpoint 1 pending: lib_scale is in no image loaded\n");
    EXPECT_EQ(table.list[0].address_count, 0u);
    EXPECT_NE(run(&table, &p.session, ".BL").find("pending"), std::string::npos);

    // The DLL comes with the program loaded again.
    p.add_dll();
    bp_resolve(&table, &p.session);
    ASSERT_EQ(table.list[0].address_count, 1u);
    EXPECT_EQ(src_image_at(&p.session, table.list[0].addresses[0]), &p.session.images[1]);
    EXPECT_EQ(run(&table, &p.session, ".BL").find("pending"), std::string::npos);
}

TEST(breakpoints, CountHitsWhenTheirConditionHolds)
{
    program  p;
    bp_table table{};
    stopped  s(p);
    bool     ok;

    run(&table, &p.session, ".BP add_points IF counter == 7 HITS 2", &ok);
    ASSERT_TRUE(ok);
    EXPECT_STREQ(table.list[0].condition, "counter == 7");
    EXPECT_EQ(table.list[0].wanted, 2u);

    run(&table, &p.session, ".BP count_down IF counter == 8", &ok);
    ASSERT_TRUE(ok);
    run(&table, &p.session, ".BP lib_scale if nosuch", &ok);
    ASSERT_TRUE(ok);

    uint64_t first  = table.list[0].addresses[0];
    uint64_t second = table.list[1].addresses[0];
    uint64_t third  = table.list[2].addresses[0];

    char  *text = nullptr;
    size_t size = 0;
    FILE  *out  = open_memstream(&text, &size);

    EXPECT_EQ(bp_hit(&table, first, stopped::truth, &s, out), BP_GO_ON);
    EXPECT_EQ(bp_hit(&table, first, stopped::truth, &s, out), BP_STOP);
    EXPECT_EQ(bp_hit(&table, first, stopped::truth, &s, out), BP_STOP);
    EXPECT_EQ(table.list[0].hits, 3u);

    EXPECT_EQ(bp_hit(&table, second, stopped::truth, &s, out), BP_GO_ON);
    EXPECT_EQ(table.list[1].hits, 0u);

    EXPECT_EQ(bp_hit(&table, third, stopped::truth, &s, out), BP_STOP);
    EXPECT_EQ(bp_hit(&table, first + 1, stopped::truth, &s, out), BP_NOT_ONE);

    fclose(out);

    std::string said(text, size);

    free(text);
    EXPECT_EQ(said, "Breakpoint 1, hit 2\nBreakpoint 1, hit 3\n"
                    "Breakpoint 3: cannot evaluate nosuch: No symbol \"nosuch\" in the current context\n");

    std::string list = run(&table, &p.session, ".BL");

    EXPECT_NE(list.find("1   enabled   add_points IF counter == 7 HITS 2  hits 3"), std::string::npos) << list;
    EXPECT_NE(list.find("2   enabled   count_down IF counter == 8  hits 0"), std::string::npos) << list;
}

TEST(breakpoints, AreDisabledEnabledAndCleared)
{
    program  p;
    bp_table table{};

    run(&table, &p.session, ".BP add_points");
    run(&table, &p.session, ".BP count_down");

    uint64_t first = table.list[0].addresses[0];
    uint64_t places[8];

    run(&table, &p.session, ".BD 1");
    EXPECT_EQ(bp_at(&table, first), nullptr);
    EXPECT_EQ(bp_addresses(&table, places, 8), 1u);
    EXPECT_NE(run(&table, &p.session, ".BL").find("1   disabled  add_points"), std::string::npos);

    run(&table, &p.session, ".BE 1");
    EXPECT_EQ(bp_at(&table, first), &table.list[0]);

    run(&table, &p.session, ".BD *");
    EXPECT_EQ(bp_addresses(&table, places, 8), 0u);
    run(&table, &p.session, ".BE *");
    EXPECT_EQ(bp_addresses(&table, places, 8), 2u);

    run(&table, &p.session, ".BC 1");
    EXPECT_EQ(bp_at(&table, first), nullptr);
    EXPECT_EQ(run(&table, &p.session, ".BC 7"), "No breakpoint 7\n");

    // Numbers are not given again.
    run(&table, &p.session, ".BP add_points");
    EXPECT_EQ(table.list[0].number, 3u);

    run(&table, &p.session, ".BC *");
    EXPECT_EQ(run(&table, &p.session, ".BL"), "No breakpoints\n");
}

TEST(breakpoints, RefuseWrongParameters)
{
    program  p;
    bp_table table{};
    bool     ok;

    for(const char *line : {".BP", ".BP main IF", ".BP main HITS 0", ".BP main HITS x", ".BP main extra", ".BC",
                            ".BC x", ".BD 1 2", ".BL x", ".BX 1"})
    {
        run(&table, &p.session, line, &ok);
        EXPECT_FALSE(ok) << line;
    }

    // Not a breakpoint command at all.
    run(&table, &p.session, ".SYM main", &ok);
    EXPECT_FALSE(ok);
}

}  // namespace
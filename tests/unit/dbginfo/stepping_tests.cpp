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
 * @file stepping_tests.cpp
 * @brief Tests of where DEBUG's steps by line stop, the inlined calls they step over, and the source shown at a stop,
 * on the images the SDK built.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "debugged.h"
#include "srcpos.h"

namespace
{

TEST(stepping, StopsAtTheStartOfAnotherLine)
{
    program  p;
    uint32_t sum = line_of("int sum = a->x + b->x;"), next = line_of("sum += a->y + b->y;");
    uint64_t at_sum = address_of(p, sum), at_next = address_of(p, next);

    src_position from, to, middle;

    src_position_of(&p.session, at_sum, &from);
    ASSERT_TRUE(from.has_line);
    EXPECT_EQ(from.line.line, sum);
    EXPECT_STREQ(from.function->name, "add_points");

    src_position_of(&p.session, at_next, &to);
    EXPECT_TRUE(src_stops_at(&from, at_next, &to));

    // Not on the same line, nor in the middle of the next.
    EXPECT_FALSE(src_stops_at(&from, at_sum, &from));

    src_position_of(&p.session, at_next + 1, &middle);

    if(middle.has_line && middle.line.address != at_next + 1) EXPECT_FALSE(src_stops_at(&from, at_next + 1, &middle));

    // From code of no line, the first statement.
    src_position none{};

    EXPECT_TRUE(src_stops_at(&none, at_next, &to));
}

TEST(stepping, KnowsTheCallsInlinedIntoAFunction)
{
    program             p;
    const dbg_function *add_points = dbg_function_named(&p.info(), "add_points");
    const dbg_function *twice      = nullptr;

    for(size_t i = 0; i < p.info().function_count; i++)
        if(p.info().functions[i].inlined && !strcmp(p.info().functions[i].name, "twice"))
            twice = &p.info().functions[i];

    ASSERT_NE(twice, nullptr);
    EXPECT_TRUE(src_inlined_into(&p.info(), twice, add_points));
    EXPECT_FALSE(src_inlined_into(&p.info(), add_points, twice));
    EXPECT_FALSE(src_inlined_into(&p.info(), add_points, add_points));
}

TEST(stepping, ShowsWhereTheProgramStoppedWithItsSource)
{
    program  p;
    uint32_t line    = line_of("int sum = a->x + b->x;");
    uint64_t address = address_of(p, line);
    char    *text    = nullptr;
    size_t   size    = 0;
    FILE    *out     = open_memstream(&text, &size);

    src_show(&p.session, address, out);
    fclose(out);

    std::string shown(text, size);

    free(text);

    // The source is found beside the program, by its name.
    EXPECT_NE(shown.find("add_points+"), std::string::npos) << shown;
    EXPECT_NE(shown.find("prog.c:" + std::to_string(line) + "\n"), std::string::npos) << shown;
    EXPECT_NE(shown.find(std::to_string(line) + "      int sum = a->x + b->x;\n"), std::string::npos) << shown;
}

TEST(stepping, KnowsTheLinesOfAProgramWhosePdbIsBesideIt)
{
    // progpdb.exe's lines are in progpdb.pdb: a stop and a step find them there as they find DWARF's.
    src_session          session{};
    std::vector<uint8_t> image = read_image("progpdb.exe");
    pefile               pe{};

    pefile_parse(&pe, image.data(), image.size());
    ASSERT_TRUE(src_add_image(&session, image_path("progpdb.exe").c_str(), pe.image_base));
    ASSERT_EQ(session.images[0].found, DBG_FOUND_PDB);

    uint64_t     text = 0x140001000;
    src_position from, to;

    src_position_of(&session, text, &from);
    ASSERT_TRUE(from.has_line);
    EXPECT_EQ(from.line.line, 54u);
    ASSERT_NE(from.function, nullptr);

    src_position_of(&session, text + 0x20, &to);
    ASSERT_TRUE(to.has_line);
    EXPECT_EQ(to.line.line, 57u);
    EXPECT_TRUE(src_stops_at(&from, text + 0x20, &to));

    src_clear(&session);
    pefile_free(&pe);
}

}  // namespace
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
 * @file lines_tests.cpp
 * @brief Tests of DEBUG's line tables: DWARF 4 and 5 line programs, from an address to its line and from a line to
 * its addresses, with the statement, prologue and epilogue marks, on images the SDK built.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "dbginfo.h"
#include "images.h"

namespace
{

/** Each test runs on the DWARF 5 image and on the DWARF 4 one, which have the same lines. */
struct lines_test : ::testing::TestWithParam<const char *>
{
    std::vector<uint8_t> data;
    dbg_info             info{};

    void SetUp() override
    {
        data = read_image(GetParam());
        ASSERT_FALSE(data.empty());
        ASSERT_TRUE(dbg_info_load(&info, data.data(), data.size()));
        ASSERT_TRUE(info.has_dwarf);
    }

    void TearDown() override { dbg_info_free(&info); }

    std::string where(uint64_t address)
    {
        dbg_line line;

        if(!dbg_line_at(&info, address, &line)) return "none";

        return std::string(line.file ? line.file : "?") + ":" + std::to_string(line.line) + ":" +
               std::to_string(line.column);
    }

    std::vector<uint64_t> addresses(const char *file, uint32_t line, uint32_t *found = nullptr)
    {
        uint64_t out[8];
        size_t   count = dbg_line_addresses(&info, file, line, out, 8, found);

        return std::vector<uint64_t>(out, out + (count < 8 ? count : 8));
    }
};

TEST_P(lines_test, ReadsTheFiles)
{
    ASSERT_GE(info.file_count, 1u);
    EXPECT_STREQ(info.files[0], "./prog.c");
    ASSERT_EQ(info.unit_count, 1u);
    EXPECT_EQ(dbg_unit_file(&info, 0, info.dw.units[0].version >= 5 ? 0 : 1), 0u);
}

TEST_P(lines_test, FindsTheLineOfAnAddress)
{
    // As llvm-dwarfdump lists the rows.
    EXPECT_EQ(where(0x140001000), "./prog.c:54:0");
    EXPECT_EQ(where(0x14000100E), "./prog.c:55:15");
    EXPECT_EQ(where(0x140001014), "./prog.c:55:18");
    EXPECT_EQ(where(0x140001042), "./prog.c:51:76");  // twice(), inlined
    EXPECT_EQ(where(0x140001054), "./prog.c:77:13");
    EXPECT_EQ(where(0x14000110B), "./prog.c:72:5");

    // Before the code, and the end of its sequence.
    EXPECT_EQ(where(0x140000FFF), "none");
    EXPECT_EQ(where(0x14000110C), "none");
    EXPECT_EQ(where(0x150000000), "none");
}

TEST_P(lines_test, KeepsTheMarks)
{
    dbg_line line;

    ASSERT_TRUE(dbg_line_at(&info, 0x14000100E, &line));
    EXPECT_EQ(line.address, 0x14000100Eu);
    EXPECT_EQ(line.flags, DBG_ROW_STMT | DBG_ROW_PROLOGUE_END);

    ASSERT_TRUE(dbg_line_at(&info, 0x140001014, &line));
    EXPECT_EQ(line.address, 0x140001013u);
    EXPECT_EQ(line.flags, 0);

    ASSERT_TRUE(dbg_line_at(&info, 0x140001046, &line));
    EXPECT_EQ(line.flags, DBG_ROW_STMT | DBG_ROW_EPILOGUE_BEGIN);

    ASSERT_TRUE(dbg_line_at(&info, 0x140001108, &line));
    EXPECT_EQ(line.flags, DBG_ROW_EPILOGUE_BEGIN);

    // Rows in order, the last one ending the sequence.
    ASSERT_EQ(info.row_count, 43u);
    EXPECT_TRUE(info.rows[info.row_count - 1].flags & DBG_ROW_END_SEQUENCE);

    for(size_t i = 1; i < info.row_count; i++) EXPECT_LE(info.rows[i - 1].address, info.rows[i].address);
}

TEST_P(lines_test, FindsTheAddressesOfALine)
{
    using v = std::vector<uint64_t>;

    EXPECT_EQ(addresses("prog.c", 55), v{0x14000100E});
    EXPECT_EQ(addresses("prog.c", 80), v{0x140001087});

    // A loop's line starts twice: its start and its step.
    EXPECT_EQ(addresses("prog.c", 65), (v{0x1400010D0, 0x1400010F6}));

    // A line without code gives the next one with.
    uint32_t found = 0;

    EXPECT_EQ(addresses("prog.c", 56, &found), v{0x140001020});
    EXPECT_EQ(found, 57u);

    // The inlined function's line, where it was inlined.
    EXPECT_EQ(addresses("prog.c", 51), v{0x140001040});

    EXPECT_TRUE(addresses("prog.c", 85).empty());
}

TEST_P(lines_test, NamesFilesByTheirEnds)
{
    using v = std::vector<uint64_t>;

    EXPECT_EQ(addresses("PROG.C", 55), v{0x14000100E});
    EXPECT_EQ(addresses(".\\prog.c", 55), v{0x14000100E});
    EXPECT_EQ(addresses("./prog.c", 55), v{0x14000100E});
    EXPECT_TRUE(addresses("rog.c", 55).empty());
    EXPECT_TRUE(addresses("lib.c", 55).empty());
    EXPECT_TRUE(addresses("", 55).empty());
}

INSTANTIATE_TEST_SUITE_P(Dwarf, lines_test, ::testing::Values("prog5.exe", "prog4.exe"),
                         [](const ::testing::TestParamInfo<const char *> &p)
                         { return std::string(p.param[4] == '5' ? "Version5" : "Version4"); });

TEST(lines, ReadsADllsLines)
{
    std::vector<uint8_t> data = read_image("lib.dll");
    dbg_info             info{};
    dbg_line             line;

    ASSERT_TRUE(dbg_info_load(&info, data.data(), data.size()));
    ASSERT_TRUE(dbg_line_at(&info, info.image_base + 0x1000, &line));
    EXPECT_STREQ(line.file, "./lib.c");
    EXPECT_EQ(line.line, 27u);
    dbg_info_free(&info);
}

TEST(lines, SurviveDamage)
{
    std::vector<uint8_t> data = read_image("prog5.exe");
    pefile               pe{};

    ASSERT_EQ(pefile_parse(&pe, data.data(), data.size()), PEFILE_OK);

    const pefile_section *s     = pefile_find(&pe, ".debug_line");
    size_t                start = s->raw_offset, size = s->virtual_size;

    pefile_free(&pe);

    for(size_t i = 0; i < size; i++)
        for(uint8_t flip : {0x01, 0x80, 0xFF})
        {
            std::vector<uint8_t> broken = data;
            dbg_info             damaged{};
            dbg_line             line;
            uint64_t             out[4];

            broken[start + i] ^= flip;

            if(!dbg_info_load(&damaged, broken.data(), broken.size())) continue;

            dbg_line_at(&damaged, 0x140001020, &line);
            dbg_line_addresses(&damaged, "prog.c", 65, out, 4, nullptr);
            dbg_info_free(&damaged);
        }
}

}  // namespace
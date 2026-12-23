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
 * @file pefile_tests.cpp
 * @brief Tests of DEBUG's reading of PE32+ files: long section names, the debug directory, exports, debug files.
 */

#include <cstring>

#include <gtest/gtest.h>

#include "images.h"
#include "pefile.h"

namespace
{

struct pe_test : ::testing::Test
{
    std::vector<uint8_t> data;
    pefile               pe{};

    void open(const char *name)
    {
        data = read_image(name);
        ASSERT_FALSE(data.empty()) << name;
        ASSERT_EQ(pefile_parse(&pe, data.data(), data.size()), PEFILE_OK);
    }

    void TearDown() override { pefile_free(&pe); }
};

TEST_F(pe_test, ReadsLongSectionNames)
{
    open("prog5.exe");

    EXPECT_EQ(pe.image_base, 0x140000000u);
    EXPECT_FALSE(pe.dll);
    ASSERT_NE(pefile_find(&pe, ".debug_info"), nullptr);
    ASSERT_NE(pefile_find(&pe, ".debug_str_offsets"), nullptr);
    ASSERT_NE(pefile_find(&pe, ".debug_line_str"), nullptr);
    EXPECT_STREQ(pefile_find(&pe, ".debug_str_offsets")->name, ".debug_str_offsets");
    EXPECT_EQ(pefile_find(&pe, ".debug_loclists"), nullptr);
    EXPECT_NE(pefile_find(&pe, ".text"), nullptr);

    const uint8_t *bytes;
    size_t         size;

    // The section holds its contents, not the file alignment's padding.
    ASSERT_TRUE(pefile_section_bytes(&pe, ".debug_info", &bytes, &size));
    EXPECT_EQ(size, pefile_find(&pe, ".debug_info")->virtual_size);
    EXPECT_EQ(bytes[4], 5);  // DWARF 5's version, after the unit's length.
}

TEST_F(pe_test, FindsSectionsTheLinkerCut)
{
    // .eh_frame is .eh_fram in an image; the reader finds it by either name.
    data = read_image("prog5.exe");
    ASSERT_EQ(pefile_parse(&pe, data.data(), data.size()), PEFILE_OK);

    pefile_section *text = nullptr;

    for(uint16_t i = 0; i < pe.section_count; i++)
        if(!strcmp(pe.sections[i].name, ".text")) text = &pe.sections[i];

    ASSERT_NE(text, nullptr);
    strcpy(text->name, ".eh_fram");
    EXPECT_EQ(pefile_find(&pe, ".eh_frame"), text);
    EXPECT_EQ(pefile_find(&pe, ".eh_fram"), text);
    EXPECT_EQ(pefile_find(&pe, ".eh_framx"), text);
    EXPECT_EQ(pefile_find(&pe, ".eh_fra"), nullptr);
}

TEST_F(pe_test, ReadsTheCodeViewEntry)
{
    open("prog5.exe");

    char key[48];

    ASSERT_TRUE(pe.has_codeview);
    EXPECT_EQ(pe.age, 1u);
    EXPECT_STREQ(pe.pdb_name, "");
    ASSERT_TRUE(pefile_symbol_key(&pe, key, sizeof(key)));
    EXPECT_STREQ(key, "3F51911505EB8B1D4C4C44205044422E1");
}

TEST_F(pe_test, DebugFileMatchesItsImage)
{
    open("progsplit.exe");

    std::vector<uint8_t> split = read_image("progsplit.dbg");
    pefile               debug{};
    char                 image_key[48], debug_key[48];

    ASSERT_EQ(pefile_parse(&debug, split.data(), split.size()), PEFILE_OK);
    ASSERT_TRUE(pefile_symbol_key(&pe, image_key, sizeof(image_key)));
    ASSERT_TRUE(pefile_symbol_key(&debug, debug_key, sizeof(debug_key)));
    EXPECT_STREQ(image_key, debug_key);

    // The image keeps no DWARF; the debug file keeps nothing else.
    EXPECT_EQ(pefile_find(&pe, ".debug_info"), nullptr);

    const uint8_t *bytes;
    size_t         size;

    EXPECT_TRUE(pefile_section_bytes(&debug, ".debug_info", &bytes, &size));
    EXPECT_FALSE(pefile_section_bytes(&debug, ".text", &bytes, &size));
    EXPECT_EQ(debug.image_base, pe.image_base);

    pefile_free(&debug);
}

TEST_F(pe_test, ReadsADllsExports)
{
    open("lib.dll");

    EXPECT_TRUE(pe.dll);
    ASSERT_NE(pe.dll_name, nullptr);
    EXPECT_STREQ(pe.dll_name, "lib.dll");
    ASSERT_EQ(pe.export_count, 2u);

    // Sorted by address: lib_scale comes first in the file.
    EXPECT_STREQ(pe.exports[0].name, "lib_scale");
    EXPECT_EQ(pe.exports[0].rva, 0x1000u);
    EXPECT_EQ(pe.exports[0].ordinal, 2u);
    EXPECT_STREQ(pe.exports[1].name, "lib_negate");
    EXPECT_EQ(pe.exports[1].rva, 0x1030u);
    EXPECT_EQ(pefile_export_at(&pe, 0x1031), &pe.exports[1]);
    EXPECT_EQ(pefile_export_at(&pe, 0x0FFF), nullptr);
}

TEST_F(pe_test, RefusesWhatIsNoPe)
{
    std::vector<uint8_t> junk(512, 0);

    EXPECT_EQ(pefile_parse(&pe, junk.data(), junk.size()), PEFILE_NOT_PE);
    EXPECT_EQ(pefile_parse(&pe, junk.data(), 10), PEFILE_TRUNCATED);

    data = read_image("prog5.exe");

    // Cut inside the section table.
    EXPECT_EQ(pefile_parse(&pe, data.data(), 0x180), PEFILE_TRUNCATED);
    pefile_free(&pe);

    // Every cut of the file parses or fails cleanly.
    for(size_t size = 0; size < data.size(); size += 97)
    {
        pefile cut{};

        pefile_parse(&cut, data.data(), size);
        pefile_free(&cut);
    }
}

}  // namespace
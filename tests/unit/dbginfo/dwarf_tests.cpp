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
 * @file dwarf_tests.cpp
 * @brief Tests of DEBUG's DWARF reader: the primitives, units of DWARF 4 and 5, their strings, addresses, entries,
 * references, ranges and location lists, on images the SDK built.
 */

#include <cstring>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include "dbginfo.h"
#include "images.h"

namespace
{

TEST(dwarf_cursor, ReadsLeb128)
{
    // DWARF 5's examples (7.6): 2, 127, 128, 129, 130, 12857 and -2, -127, -128, -129.
    const uint8_t bytes[] = {0x02, 0x7F, 0x80, 0x01, 0x81, 0x01, 0x82, 0x01, 0xB9,
                             0x64, 0x7E, 0x81, 0x7F, 0x80, 0x7F, 0xFF, 0x7E};
    dw_cursor     c;

    dw_cursor_init(&c, bytes, sizeof(bytes), 0);

    EXPECT_EQ(dw_uleb(&c), 2u);
    EXPECT_EQ(dw_uleb(&c), 127u);
    EXPECT_EQ(dw_uleb(&c), 128u);
    EXPECT_EQ(dw_uleb(&c), 129u);
    EXPECT_EQ(dw_uleb(&c), 130u);
    EXPECT_EQ(dw_uleb(&c), 12857u);
    EXPECT_EQ(dw_sleb(&c), -2);
    EXPECT_EQ(dw_sleb(&c), -127);
    EXPECT_EQ(dw_sleb(&c), -128);
    EXPECT_EQ(dw_sleb(&c), -129);
    EXPECT_FALSE(c.error);
    EXPECT_EQ(dw_left(&c), 0u);

    // Past the end: zeros and an error.
    EXPECT_EQ(dw_u32(&c), 0u);
    EXPECT_TRUE(c.error);
}

TEST(dwarf_cursor, ReadsFixedSizesAndStrings)
{
    const uint8_t bytes[] = {0x34, 0x12, 0x78, 0x56, 0x34, 0x12, 'h', 'i', 0, 0xAA, 0xBB, 0xCC};
    dw_cursor     c;

    dw_cursor_init(&c, bytes, sizeof(bytes), 0);
    EXPECT_EQ(dw_u16(&c), 0x1234u);
    EXPECT_EQ(dw_u32(&c), 0x12345678u);
    EXPECT_STREQ(dw_cstr(&c), "hi");
    EXPECT_EQ(dw_uint(&c, 3), 0xCCBBAAu);
    EXPECT_FALSE(c.error);
    EXPECT_STREQ(dw_cstr(&c), "");
    EXPECT_TRUE(c.error);

    // A string that does not end in the data is an error.
    dw_cursor_init(&c, bytes, 8, 6);
    dw_cstr(&c);
    EXPECT_TRUE(c.error);

    dw_cursor_init(&c, bytes, sizeof(bytes), sizeof(bytes) + 1);
    EXPECT_TRUE(c.error);
}

TEST(dwarf_cursor, ReadsInitialLengths)
{
    const uint8_t short_form[] = {4, 0, 0, 0, 1, 2, 3, 4};
    const uint8_t long_form[]  = {0xFF, 0xFF, 0xFF, 0xFF, 2, 0, 0, 0, 0, 0, 0, 0, 9, 9};
    const uint8_t too_long[]   = {9, 0, 0, 0, 1};
    dw_cursor     c;
    bool          is64;

    dw_cursor_init(&c, short_form, sizeof(short_form), 0);
    EXPECT_EQ(dw_initial_length(&c, &is64), 4u);
    EXPECT_FALSE(is64);

    dw_cursor_init(&c, long_form, sizeof(long_form), 0);
    EXPECT_EQ(dw_initial_length(&c, &is64), 2u);
    EXPECT_TRUE(is64);

    dw_cursor_init(&c, too_long, sizeof(too_long), 0);
    EXPECT_EQ(dw_initial_length(&c, &is64), 0u);
    EXPECT_TRUE(c.error);
}

/** An image's model, as DEBUG loads it. */
struct image_test : ::testing::Test
{
    std::vector<uint8_t> data;
    dbg_info             info{};

    void load(const char *name)
    {
        data = read_image(name);
        ASSERT_FALSE(data.empty()) << name;
        ASSERT_TRUE(dbg_info_load(&info, data.data(), data.size()));
    }

    void TearDown() override { dbg_info_free(&info); }

    /** How many entries of each tag the walk gives, and how deep it goes. */
    std::map<uint16_t, int> tags(int *deepest = nullptr)
    {
        std::map<uint16_t, int> counts;
        dw_walk                 walk;
        dw_die                  die;
        int                     depth;

        if(deepest) *deepest = 0;

        for(size_t u = 0; u < info.dw.unit_count; u++)
        {
            dwarf_walk_start(&walk, &info.dw, &info.dw.units[u]);

            while(dwarf_walk_next(&walk, &die, &depth))
            {
                counts[die.tag]++;
                if(deepest && depth > *deepest) *deepest = depth;
            }
        }

        return counts;
    }

    /** The first entry of @p tag named @p name. */
    bool find(uint16_t tag, const char *name, dw_die *found)
    {
        dw_walk walk;
        int     depth;

        for(size_t u = 0; u < info.dw.unit_count; u++)
        {
            dwarf_walk_start(&walk, &info.dw, &info.dw.units[u]);

            while(dwarf_walk_next(&walk, found, &depth))
            {
                const char *n = dwarf_attr_string(&info.dw, found, DW_AT_name);

                if(found->tag == tag && n && !strcmp(n, name)) return true;
            }
        }

        return false;
    }
};

TEST_F(image_test, ReadsADwarf5Unit)
{
    load("prog5.exe");

    ASSERT_TRUE(info.has_dwarf);
    ASSERT_EQ(info.dw.unit_count, 1u);

    const dw_unit *u = &info.dw.units[0];

    EXPECT_EQ(u->version, 5);
    EXPECT_EQ(u->type, DW_UT_compile);
    EXPECT_EQ(u->address_size, 8);
    EXPECT_FALSE(u->is64);
    EXPECT_EQ(u->str_offsets_base, 8u);
    EXPECT_EQ(u->addr_base, 8u);
    EXPECT_STREQ(u->name, "prog.c");
    EXPECT_STREQ(u->comp_dir, ".");
    EXPECT_STREQ(u->producer, "clang version 23.1.8");
    EXPECT_EQ(u->language, DW_LANG_C11);
    EXPECT_EQ(u->base_address, 0x140001000u);
    EXPECT_TRUE(u->has_lines);
    EXPECT_EQ(u->stmt_list, 0u);

    ASSERT_EQ(info.unit_count, 1u);
    ASSERT_EQ(info.units[0].range_count, 1u);
    EXPECT_EQ(info.ranges[info.units[0].first_range].low, 0x140001000u);
    EXPECT_EQ(info.ranges[info.units[0].first_range].high, 0x14000110Cu);
}

TEST_F(image_test, ReadsADwarf4Unit)
{
    load("prog4.exe");

    ASSERT_TRUE(info.has_dwarf);
    ASSERT_EQ(info.dw.unit_count, 1u);

    const dw_unit *u = &info.dw.units[0];

    EXPECT_EQ(u->version, 4);
    EXPECT_STREQ(u->name, "prog.c");
    EXPECT_STREQ(u->producer, "clang version 23.1.8");
    EXPECT_EQ(u->base_address, 0x140001000u);
}

TEST_F(image_test, WalksEveryEntry)
{
    // As llvm-dwarfdump counts them.
    load("prog5.exe");

    int  deepest;
    auto counts = tags(&deepest);

    EXPECT_EQ(counts[DW_TAG_compile_unit], 1);
    EXPECT_EQ(counts[DW_TAG_subprogram], 4);
    EXPECT_EQ(counts[DW_TAG_variable], 10);
    EXPECT_EQ(counts[DW_TAG_formal_parameter], 5);
    EXPECT_EQ(counts[DW_TAG_inlined_subroutine], 1);
    EXPECT_EQ(counts[DW_TAG_lexical_block], 2);
    EXPECT_EQ(counts[DW_TAG_member], 4);
    EXPECT_EQ(counts[DW_TAG_enumerator], 3);
    EXPECT_EQ(counts[DW_TAG_base_type], 6);
    EXPECT_EQ(deepest, 4);

    int total = 0;

    for(auto &entry : counts) total += entry.second;

    EXPECT_EQ(total, 45);

    // DWARF 4's tree is the same.
    dbg_info_free(&info);
    load("prog4.exe");
    EXPECT_EQ(tags(), counts);
}

TEST_F(image_test, StepsOverChildrenToSiblings)
{
    load("prog5.exe");

    dw_die unit, die;
    int    count = 0;

    ASSERT_TRUE(dwarf_unit_die(&info.dw, &info.dw.units[0], &unit));
    ASSERT_TRUE(unit.children);
    ASSERT_TRUE(dwarf_die_at(&info.dw, unit.unit, unit.next, &die));

    while(die.tag)
    {
        count++;
        ASSERT_TRUE(dwarf_sibling(&info.dw, &die, &die));
    }

    EXPECT_EQ(count, 23);
}

TEST_F(image_test, ReadsStringsAddressesAndReferences)
{
    for(const char *name : {"prog5.exe", "prog4.exe"})
    {
        SCOPED_TRACE(name);
        load(name);

        dw_die   counter, type, add;
        dw_value location;

        ASSERT_TRUE(find(DW_TAG_variable, "counter", &counter));
        EXPECT_EQ(dwarf_attr_uint(&info.dw, &counter, DW_AT_decl_line, 0), 45u);
        EXPECT_EQ(dwarf_attr_uint(&info.dw, &counter, DW_AT_external, 0), 1u);
        ASSERT_TRUE(dwarf_attr_die(&info.dw, &counter, DW_AT_type, &type));
        EXPECT_EQ(type.tag, DW_TAG_base_type);
        EXPECT_STREQ(dwarf_attr_string(&info.dw, &type, DW_AT_name), "int");
        EXPECT_EQ(dwarf_attr_uint(&info.dw, &type, DW_AT_byte_size, 0), 4u);

        // Its location: DW_OP_addrx in DWARF 5, DW_OP_addr in DWARF 4.
        ASSERT_TRUE(dwarf_attr(&info.dw, &counter, DW_AT_location, &location));
        ASSERT_EQ(location.cls, DW_CLASS_BLOCK);
        EXPECT_EQ(location.block[0], info.dw.units[0].version >= 5 ? 0xA1 : 0x03);

        dw_range ranges[4];

        ASSERT_TRUE(find(DW_TAG_subprogram, "add_points", &add));
        ASSERT_EQ(dwarf_ranges(&info.dw, &add, ranges, 4), 1u);
        EXPECT_EQ(ranges[0].low, 0x140001000u);
        EXPECT_EQ(ranges[0].high, 0x14000104Bu);

        dbg_info_free(&info);
    }
}

TEST_F(image_test, ReadsLocationLists)
{
    // count_down's argument n moves at -O2: RCX, then its entry value.
    load("progopt.exe");

    dw_die         n;
    dw_walk        walk;
    int            depth;
    bool           found = false;
    dw_value       location;
    const uint8_t *expression;
    size_t         size;

    dwarf_walk_start(&walk, &info.dw, &info.dw.units[0]);

    while(!found && dwarf_walk_next(&walk, &n, &depth))
    {
        const char *name = dwarf_attr_string(&info.dw, &n, DW_AT_name);

        found = n.tag == DW_TAG_formal_parameter && name && !strcmp(name, "n") &&
                dwarf_attr(&info.dw, &n, DW_AT_location, &location) && location.cls == DW_CLASS_OFFSET;
    }

    ASSERT_TRUE(found);
    EXPECT_EQ(location.u, 0x18u);

    ASSERT_TRUE(dwarf_location_at(&info.dw, n.unit, location.u, 0x140001070, &expression, &size));
    ASSERT_EQ(size, 1u);
    EXPECT_EQ(expression[0], 0x52);  // DW_OP_reg2

    ASSERT_TRUE(dwarf_location_at(&info.dw, n.unit, location.u, 0x1400010B1, &expression, &size));
    EXPECT_EQ(expression[0], 0xA3);  // DW_OP_entry_value

    ASSERT_TRUE(dwarf_location_at(&info.dw, n.unit, location.u, 0x1400010C1, &expression, &size));
    EXPECT_EQ(expression[0], 0x52);

    EXPECT_FALSE(dwarf_location_at(&info.dw, n.unit, location.u, 0x1400010C2, &expression, &size));
    EXPECT_FALSE(dwarf_location_at(&info.dw, n.unit, location.u, 0x140001000, &expression, &size));
}

TEST_F(image_test, ReadsADebugFile)
{
    // The DWARF of progsplit.exe is in progsplit.dbg, and the image has its exports alone (none).
    load("progsplit.dbg");
    EXPECT_TRUE(info.has_dwarf);
    EXPECT_EQ(tags()[DW_TAG_subprogram], 4);
    dbg_info_free(&info);

    load("progsplit.exe");
    EXPECT_FALSE(info.has_dwarf);
}

TEST_F(image_test, ReadsADllsUnitAndExports)
{
    load("lib.dll");

    ASSERT_TRUE(info.has_dwarf);
    ASSERT_EQ(info.dw.unit_count, 1u);
    EXPECT_STREQ(info.dw.units[0].name, "lib.c");
    EXPECT_EQ(tags()[DW_TAG_subprogram], 3);

    // Its exports are symbols too, each reaching the next symbol.
    std::vector<const dbg_symbol *> exports;

    for(size_t i = 0; i < info.symbol_count; i++)
        if(info.symbols[i].kind == DBG_SYMBOL_EXPORT) exports.push_back(&info.symbols[i]);

    ASSERT_EQ(exports.size(), 2u);
    EXPECT_STREQ(exports[0]->name, "lib_scale");
    EXPECT_EQ(exports[0]->address, info.image_base + 0x1000);
    EXPECT_EQ(exports[0]->size, 0x30u);
    EXPECT_STREQ(exports[1]->name, "lib_negate");
    EXPECT_EQ(exports[1]->ordinal, 1u);

    const dbg_symbol *at = dbg_symbol_at(&info, info.image_base + 0x1010);

    ASSERT_NE(at, nullptr);
    EXPECT_STREQ(at->name, "lib_scale");
    EXPECT_EQ(dbg_symbol_at(&info, info.image_base + 0xFFF), nullptr);
}

TEST_F(image_test, ReadsCxxUnits)
{
    load("cxx.exe");

    ASSERT_EQ(info.dw.unit_count, 1u);
    EXPECT_EQ(info.dw.units[0].language, DW_LANG_C_plus_plus_14);

    auto counts = tags();

    EXPECT_GT(counts[DW_TAG_class_type], 1);
    EXPECT_EQ(counts[DW_TAG_namespace], 1);
    EXPECT_GE(counts[DW_TAG_inheritance], 1);
    EXPECT_GE(counts[DW_TAG_template_type_param], 1);
    EXPECT_GE(counts[DW_TAG_template_value_param], 1);
}

TEST_F(image_test, SurvivesDamage)
{
    // Every byte of .debug_info changed in turn: the walk ends, and nothing reads outside the image.
    data = read_image("prog5.exe");

    pefile pe{};

    ASSERT_EQ(pefile_parse(&pe, data.data(), data.size()), PEFILE_OK);

    const pefile_section *s = pefile_find(&pe, ".debug_info");

    ASSERT_NE(s, nullptr);

    size_t start = s->raw_offset, size = s->virtual_size;

    pefile_free(&pe);

    for(size_t i = 0; i < size; i++)
    {
        std::vector<uint8_t> broken = data;
        dbg_info             damaged{};

        broken[start + i] ^= 0xFF;

        if(!dbg_info_load(&damaged, broken.data(), broken.size())) continue;

        dw_walk walk;
        dw_die  die;
        int     depth;

        for(size_t u = 0; u < damaged.dw.unit_count; u++)
        {
            dwarf_walk_start(&walk, &damaged.dw, &damaged.dw.units[u]);

            for(int n = 0; n < 1000 && dwarf_walk_next(&walk, &die, &depth); n++)
            {
                dw_range ranges[4];

                dwarf_attr_string(&damaged.dw, &die, DW_AT_name);
                dwarf_ranges(&damaged.dw, &die, ranges, 4);
            }
        }

        dbg_info_free(&damaged);
    }
}

}  // namespace
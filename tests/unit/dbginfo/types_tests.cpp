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
 * @file types_tests.cpp
 * @brief Tests of DEBUG's types: base types, typedefs, qualifiers, pointers, arrays, enumerations, structures with bit
 * fields, C++ classes with bases, members and templates, the types of variables and functions, and types written as C
 * and C++ write them, on images the SDK built.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "dbginfo.h"
#include "images.h"

namespace
{

struct types_test : ::testing::Test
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

    std::string text(uint32_t type, const char *name = nullptr)
    {
        char out[256];

        dbg_type_text(&info, type, name, out, sizeof(out));
        return out;
    }

    std::string of_variable(const char *name)
    {
        const dbg_variable *v = dbg_variable_named(&info, name);

        return v ? text(v->type, name) : "(none)";
    }

    const dbg_member *member(uint32_t type, const char *name)
    {
        const dbg_type *t = &info.types[type];

        for(uint32_t i = 0; i < t->member_count; i++)
        {
            const dbg_member *m = &info.members[t->first_member + i];

            if(m->name && !strcmp(m->name, name)) return m;
        }

        return nullptr;
    }
};

TEST_F(types_test, WritesCTypes)
{
    for(const char *name : {"prog5.exe", "prog4.exe"})
    {
        SCOPED_TRACE(name);
        load(name);

        EXPECT_EQ(of_variable("counter"), "int counter");
        EXPECT_EQ(of_variable("greeting"), "const char greeting[6]");
        EXPECT_EQ(of_variable("ratio"), "volatile double ratio");
        EXPECT_EQ(of_variable("paint"), "enum colour paint");
        EXPECT_EQ(of_variable("origin"), "point_t origin");

        const dbg_function *add = dbg_function_named(&info, "add_points");

        ASSERT_NE(add, nullptr);
        EXPECT_EQ(text(add->type), "int");

        uint32_t add_index = dbg_function_index(&info, add);

        for(size_t i = 0; i < info.variable_count; i++)
            if(info.variables[i].function == add_index && !strcmp(info.variables[i].name, "a"))
                EXPECT_EQ(text(info.variables[i].type, "a"), "const point_t *a");

        dbg_info_free(&info);
    }
}

TEST_F(types_test, ReadsStructuresAndBitFields)
{
    load("prog5.exe");

    uint32_t point = dbg_type_named(&info, "point");
    uint32_t alias = dbg_type_named(&info, "point_t");

    ASSERT_NE(point, DBG_NONE);
    ASSERT_NE(alias, DBG_NONE);
    EXPECT_EQ(info.types[point].kind, DBG_TYPE_STRUCTURE);
    EXPECT_EQ(info.types[point].size, 12u);
    EXPECT_FALSE(info.types[point].cxx);
    EXPECT_EQ(info.types[alias].kind, DBG_TYPE_TYPEDEF);
    EXPECT_EQ(info.types[alias].target, point);
    EXPECT_EQ(dbg_type_strip(&info, alias), point);
    EXPECT_EQ(text(point), "struct point");
    ASSERT_EQ(info.types[point].member_count, 4u);

    const dbg_member *y = member(point, "y"), *flags = member(point, "flags"), *kind = member(point, "kind");

    ASSERT_NE(y, nullptr);
    EXPECT_EQ(y->offset, 4u);
    EXPECT_EQ(y->bit_size, 0);
    EXPECT_EQ(text(y->type), "int");
    ASSERT_NE(flags, nullptr);
    EXPECT_EQ(flags->bit_offset, 64u);
    EXPECT_EQ(flags->bit_size, 3);
    EXPECT_EQ(flags->offset, 8u);
    EXPECT_EQ(text(flags->type), "unsigned char");
    ASSERT_NE(kind, nullptr);
    EXPECT_EQ(kind->bit_offset, 67u);
    EXPECT_EQ(kind->bit_size, 5);
}

TEST_F(types_test, ReadsEnumerationsAndArrays)
{
    load("prog5.exe");

    uint32_t colour = dbg_type_named(&info, "colour");

    ASSERT_NE(colour, DBG_NONE);
    EXPECT_EQ(info.types[colour].kind, DBG_TYPE_ENUMERATION);
    EXPECT_EQ(info.types[colour].size, 4u);
    ASSERT_EQ(info.types[colour].member_count, 3u);
    EXPECT_STREQ(info.members[info.types[colour].first_member].name, "COLOUR_RED");
    EXPECT_EQ(member(colour, "COLOUR_RED")->value, 1);
    EXPECT_EQ(member(colour, "COLOUR_BLUE")->value, 4);
    EXPECT_EQ(member(colour, "COLOUR_BLUE")->kind, DBG_MEMBER_ENUMERATOR);

    const dbg_variable *greeting = dbg_variable_named(&info, "greeting");

    ASSERT_NE(greeting, nullptr);

    const dbg_type *array = &info.types[dbg_type_strip(&info, greeting->type)];

    ASSERT_EQ(array->kind, DBG_TYPE_ARRAY);
    ASSERT_EQ(array->member_count, 1u);
    EXPECT_EQ(info.members[array->first_member].kind, DBG_MEMBER_DIMENSION);
    EXPECT_EQ(info.members[array->first_member].value, 6);
    EXPECT_EQ(text(array->target), "const char");

    uint32_t base = dbg_type_strip(&info, info.types[array->target].target);

    EXPECT_EQ(info.types[base].kind, DBG_TYPE_BASE);
    EXPECT_EQ(info.types[base].encoding, DW_ATE_signed_char);
    EXPECT_EQ(info.types[base].size, 1u);
}

TEST_F(types_test, ReadsCxxClasses)
{
    load("cxx.exe");

    uint32_t rectangle = dbg_type_named(&info, "shapes::rectangle");
    uint32_t shape     = dbg_type_named(&info, "shape");

    ASSERT_NE(rectangle, DBG_NONE);
    ASSERT_NE(shape, DBG_NONE);
    EXPECT_EQ(info.types[rectangle].kind, DBG_TYPE_CLASS);
    EXPECT_STREQ(info.types[rectangle].name, "rectangle");
    EXPECT_STREQ(info.types[rectangle].qualified_name, "shapes::rectangle");
    EXPECT_EQ(info.types[rectangle].size, 0x18u);
    EXPECT_EQ(text(rectangle), "shapes::rectangle");

    // Its base, then its fields.
    const dbg_member *first = &info.members[info.types[rectangle].first_member];

    EXPECT_EQ(first->kind, DBG_MEMBER_BASE);
    EXPECT_EQ(first->type, shape);
    EXPECT_EQ(first->offset, 0u);
    EXPECT_FALSE(first->is_virtual);
    ASSERT_NE(member(rectangle, "height"), nullptr);
    EXPECT_EQ(member(rectangle, "height")->offset, 0x10u);

    // The base's vtable pointer, made by the compiler.
    const dbg_member *vptr = member(shape, "_vptr$shape");

    ASSERT_NE(vptr, nullptr);
    EXPECT_TRUE(vptr->artificial);
    EXPECT_EQ(text(vptr->type), "int (**)()");
    EXPECT_EQ(member(shape, "id")->offset, 8u);
}

TEST_F(types_test, ReadsTemplates)
{
    load("cxx.exe");

    uint32_t buffer = dbg_type_named(&info, "shapes::buffer<long, 4>");

    ASSERT_NE(buffer, DBG_NONE);
    EXPECT_EQ(info.types[buffer].kind, DBG_TYPE_STRUCTURE);
    EXPECT_EQ(info.types[buffer].size, 16u);

    const dbg_member *t = member(buffer, "T"), *n = member(buffer, "N"), *items = member(buffer, "items");

    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->kind, DBG_MEMBER_TEMPLATE_TYPE);
    EXPECT_EQ(text(t->type), "long");
    ASSERT_NE(n, nullptr);
    EXPECT_EQ(n->kind, DBG_MEMBER_TEMPLATE_VALUE);
    EXPECT_EQ(n->value, 4);
    ASSERT_NE(items, nullptr);
    EXPECT_EQ(text(items->type, "items"), "long items[4]");

    EXPECT_EQ(of_variable("numbers"), "shapes::buffer<long, 4> numbers");

    const dbg_function *sum = dbg_function_named(&info, "shapes::buffer<long, 4>::sum");

    ASSERT_NE(sum, nullptr);
    EXPECT_EQ(text(sum->type), "long");
}

TEST_F(types_test, WritesDeclarators)
{
    // Pointers to functions and arrays, qualified pointers, references: each as C and C++ write them.
    load("cxx.exe");

    uint32_t vptr = member(dbg_type_named(&info, "shape"), "_vptr$shape")->type;
    uint32_t fn   = info.types[info.types[vptr].target].target;

    EXPECT_EQ(info.types[fn].kind, DBG_TYPE_FUNCTION);
    EXPECT_EQ(text(fn), "int ()");
    EXPECT_EQ(text(fn, "f"), "int f()");
    EXPECT_EQ(text(info.types[vptr].target, "p"), "int (*p)()");

    const dbg_function *plus = dbg_function_named(&info, "_ZNK6shapes9rectangleplERKS0_");

    ASSERT_NE(plus, nullptr);
    EXPECT_EQ(text(plus->type), "shapes::rectangle");

    // A reference parameter: measure(const shapes::shape &s).
    const dbg_function *measure = dbg_function_named(&info, "measure");

    ASSERT_NE(measure, nullptr);

    uint32_t index = dbg_function_index(&info, measure);

    for(size_t i = 0; i < info.variable_count; i++)
        if(info.variables[i].function == index) EXPECT_EQ(text(info.variables[i].type, "s"), "const shapes::shape &s");

    // A text cut short still says how long it would be.
    char   small[8];
    size_t needed = dbg_type_text(&info, dbg_type_named(&info, "shapes::buffer<long, 4>"), nullptr, small, 8);

    EXPECT_EQ(needed, strlen("shapes::buffer<long, 4>"));
    EXPECT_STREQ(small, "shapes:");
}

}  // namespace
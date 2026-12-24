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
 * @file pdb_tests.cpp
 * @brief Tests of DEBUG's reader of CodeView in PDB files (pdb.c), on the PDB files lld-link wrote for images the SDK
 * built: their units, lines, functions, inlined calls, scopes, variables with their locations, and types, in the same
 * model as DWARF's.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "dbginfo.h"
#include "dwexpr.h"
#include "images.h"

namespace
{

constexpr uint64_t text = 0x140001000;  ///< Where .text is in every image.

struct pdb_test : ::testing::Test
{
    std::vector<uint8_t> image;
    dbg_info             info{};

    void load(const char *exe, const char *pdb)
    {
        image = read_image(exe);
        ASSERT_FALSE(image.empty()) << exe;
        ASSERT_TRUE(dbg_info_load(&info, image.data(), image.size()));
        ASSERT_FALSE(info.has_dwarf);
        ASSERT_TRUE(dbg_pdb_load_file(&info, image_path(pdb).c_str())) << pdb;
        ASSERT_TRUE(info.has_pdb);
    }

    void TearDown() override { dbg_info_free(&info); }

    std::string where(uint64_t address)
    {
        dbg_line line;

        if(!dbg_line_at(&info, address, &line)) return "none";

        return std::string(line.file ? line.file : "?") + ":" + std::to_string(line.line);
    }

    std::string text_of(uint32_t type, const char *name = nullptr)
    {
        char out[256];

        dbg_type_text(&info, type, name, out, sizeof(out));
        return out;
    }

    const dbg_variable *variable(const char *function, const char *name)
    {
        const dbg_function *f = dbg_function_named(&info, function);

        if(!f) return nullptr;

        uint32_t index = dbg_function_index(&info, f);

        for(size_t i = 0; i < info.variable_count; i++)
        {
            const dbg_variable *v = &info.variables[i];

            if(v->name && !strcmp(v->name, name) &&
               (v->function == index || (v->function != DBG_NONE && info.functions[v->function].parent == index)))
                return v;
        }

        return nullptr;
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

/** Registers and memory for the evaluator: RSP is 0x10000, RCX 0x1234, the other registers unknown. */
bool read_register(void *, unsigned reg, void *buffer, size_t size)
{
    uint64_t value;

    if(reg == DW_X86_RSP)
        value = 0x10000;
    else if(reg == DW_X86_RCX)
        value = 0x1234;
    else
        return false;

    memcpy(buffer, &value, size < 8 ? size : 8);
    return true;
}

/** The place of @p v at @p pc: its expression, or its list's entry there. */
dwexpr_status place(const dbg_info &info, const dbg_variable *v, uint64_t pc, dwloc *loc)
{
    dwexpr_context ctx{};

    ctx.address_size  = 8;
    ctx.offset_size   = 4;
    ctx.version       = 5;
    ctx.read_register = read_register;

    const uint8_t *expr = v->location.expression;
    size_t         size = v->location.size;

    if(v->location.kind == DBG_LOCATION_NONE) return DWEXPR_UNAVAILABLE;

    if(v->location.kind == DBG_LOCATION_LIST)
    {
        // Read as a DWARF list is: the unit's numbers, and the model's .debug_loclists.
        const dw_unit    *unit = &info.dw.units[v->location.unit];
        dwloclist_context list{};

        list.data         = info.dw.sections[DW_SECTION_LOCLISTS].data;
        list.size         = info.dw.sections[DW_SECTION_LOCLISTS].size;
        list.version      = (uint8_t)unit->version;
        list.address_size = unit->address_size;
        list.base         = unit->base_address;

        dwexpr_status status = dwloclist_find(&list, v->location.list, pc, &expr, &size);

        if(status != DWEXPR_OK) return status;
    }

    return dwexpr_evaluate(&ctx, expr, size, nullptr, 0, loc);
}

TEST_F(pdb_test, RefusesAnotherBuildsPdb)
{
    image = read_image("progpdb.exe");
    ASSERT_TRUE(dbg_info_load(&info, image.data(), image.size()));

    size_t functions = info.function_count, symbols = info.symbol_count;

    EXPECT_FALSE(dbg_pdb_load_file(&info, image_path("progpdbopt.pdb").c_str()));
    EXPECT_FALSE(dbg_pdb_load_file(&info, image_path("progpdb.exe").c_str()));
    EXPECT_FALSE(dbg_pdb_load_file(&info, image_path("missing.pdb").c_str()));
    EXPECT_FALSE(info.has_pdb);
    EXPECT_EQ(info.function_count, functions);
    EXPECT_EQ(info.symbol_count, symbols);
}

TEST_F(pdb_test, ReadsTheUnitAndItsFiles)
{
    load("progpdb.exe", "progpdb.pdb");

    // The linker's own modules are no units.
    ASSERT_EQ(info.unit_count, 1u);
    EXPECT_STREQ(info.units[0].name, "prog.c");
    EXPECT_STREQ(info.units[0].comp_dir, "/src");
    EXPECT_NE(strstr(info.units[0].producer, "clang"), nullptr);
    EXPECT_EQ(info.units[0].language, DW_LANG_C11);
    ASSERT_EQ(info.units[0].file_count, 1u);
    EXPECT_STREQ(info.files[dbg_unit_file(&info, 0, 0)], "/src/prog.c");
    ASSERT_GE(info.units[0].range_count, 1u);
    EXPECT_EQ(info.ranges[info.units[0].first_range].low, text);

    // Its unit of DWARF 5, for the location lists.
    ASSERT_EQ(info.dw.unit_count, 1u);
    EXPECT_EQ(info.dw.units[0].version, 5);
    EXPECT_EQ(info.dw.units[0].address_size, 8);
}

TEST_F(pdb_test, ReadsTheLines)
{
    load("progpdb.exe", "progpdb.pdb");

    EXPECT_EQ(where(text), "/src/prog.c:54");
    EXPECT_EQ(where(text + 0x20), "/src/prog.c:57");
    EXPECT_EQ(where(text + 0x21), "/src/prog.c:57");
    EXPECT_EQ(where(text + 0x50), "/src/prog.c:76");
    EXPECT_EQ(where(text + 0xD0), "/src/prog.c:65");
    EXPECT_EQ(where(text + 0x4B), "none");

    // The inlined call's own line, from its annotations, and its caller's again after it.
    EXPECT_EQ(where(text + 0x40), "/src/prog.c:51");
    EXPECT_EQ(where(text + 0x46), "/src/prog.c:58");

    uint64_t out[4];
    uint32_t found;

    ASSERT_EQ(dbg_line_addresses(&info, "prog.c", 79, out, 4, &found), 1u);
    EXPECT_EQ(out[0], text + 0x6A);
    EXPECT_EQ(found, 79u);

    // A line of no code: the next one that has.
    ASSERT_EQ(dbg_line_addresses(&info, "PROG.C", 78, out, 4, &found), 1u);
    EXPECT_EQ(found, 79u);

    // Line 65, the loop's, starts twice.
    EXPECT_EQ(dbg_line_addresses(&info, "prog.c", 65, out, 4, &found), 2u);
}

TEST_F(pdb_test, ReadsFunctionsAndSymbols)
{
    load("progpdb.exe", "progpdb.pdb");

    const dbg_function *add = dbg_function_named(&info, "add_points");

    ASSERT_NE(add, nullptr);
    EXPECT_EQ(add->entry, text);
    EXPECT_EQ(info.ranges[add->first_range].high, text + 0x4B);
    EXPECT_TRUE(add->external);
    EXPECT_FALSE(add->inlined);
    EXPECT_STREQ(info.files[add->decl_file], "/src/prog.c");
    EXPECT_EQ(add->decl_line, 54u);
    EXPECT_EQ(text_of(add->type), "int");
    EXPECT_EQ(add->frame_base.kind, DBG_LOCATION_EXPRESSION);

    const dbg_function *count = dbg_function_named(&info, "count_down");

    ASSERT_NE(count, nullptr);
    EXPECT_FALSE(count->external);
    EXPECT_EQ(dbg_function_at(&info, text + 0xD0), count);

    // The body's start, without a mark of the prologue's end: the function's second line.
    EXPECT_EQ(dbg_function_body(&info, count), text + 0xC8);

    const dbg_symbol *s = dbg_symbol_at(&info, text + 0x10);

    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s->name, "add_points");
    EXPECT_EQ(s->kind, DBG_SYMBOL_FUNCTION);

    const dbg_variable *counter = dbg_variable_named(&info, "counter");

    ASSERT_NE(counter, nullptr);
    EXPECT_EQ(counter->kind, DBG_VARIABLE_GLOBAL);
    EXPECT_EQ(counter->address, 0x140004000u);
    ASSERT_EQ(counter->location.kind, DBG_LOCATION_EXPRESSION);
    EXPECT_EQ(counter->location.expression[0], 0x03);  // DW_OP_addr.

    // A file's static is read once, from its module and the globals alike.
    size_t origins = 0;

    for(size_t i = 0; i < info.variable_count; i++)
        if(!strcmp(info.variables[i].name, "origin")) origins++;

    EXPECT_EQ(origins, 1u);
    EXPECT_EQ(dbg_variable_named(&info, "origin")->kind, DBG_VARIABLE_STATIC);
    ASSERT_NE(dbg_symbol_at(&info, 0x140004000), nullptr);
    EXPECT_STREQ(dbg_symbol_at(&info, 0x140004000)->name, "counter");
}

TEST_F(pdb_test, ReadsInlinedCallsAndScopes)
{
    load("progpdb.exe", "progpdb.pdb");

    const dbg_function *call = dbg_function_at(&info, text + 0x42);

    ASSERT_NE(call, nullptr);
    EXPECT_TRUE(call->inlined);
    EXPECT_STREQ(call->name, "twice");
    EXPECT_EQ(call->depth, 1);
    EXPECT_EQ(call->entry, text + 0x40);
    EXPECT_EQ(info.ranges[call->first_range].high, text + 0x46);
    EXPECT_EQ(call->parent, dbg_function_index(&info, dbg_function_named(&info, "add_points")));
    EXPECT_EQ(call->decl_line, 51u);
    EXPECT_EQ(call->call_line, 58u);
    EXPECT_STREQ(info.files[call->call_file], "/src/prog.c");
    EXPECT_EQ(text_of(call->type), "int");
    EXPECT_EQ(dbg_function_named(&info, "twice"), nullptr);

    // count_down's loop and the block inside it.
    uint32_t count  = dbg_function_index(&info, dbg_function_named(&info, "count_down"));
    size_t   scopes = 0;

    for(size_t i = 0; i < info.scope_count; i++)
        if(info.scopes[i].function == count) scopes++;

    EXPECT_EQ(scopes, 2u);

    const dbg_variable *square = variable("count_down", "square");

    ASSERT_NE(square, nullptr);
    ASSERT_NE(square->scope, DBG_NONE);
    EXPECT_NE(info.scopes[square->scope].parent, DBG_NONE);
    EXPECT_EQ(info.ranges[info.scopes[square->scope].first_range].low, text + 0xDF);
}

TEST_F(pdb_test, WritesFrameLocationsAsExpressions)
{
    load("progpdb.exe", "progpdb.pdb");

    // S_DEFRANGE_FRAMEPOINTER_REL on RSP: DW_OP_breg7 16.
    const dbg_variable *a = variable("add_points", "a");

    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->kind, DBG_VARIABLE_ARGUMENT);
    EXPECT_EQ(text_of(a->type, "a"), "const struct point *a");
    ASSERT_EQ(a->location.kind, DBG_LOCATION_EXPRESSION);
    EXPECT_EQ(a->location.expression[0], 0x77);

    dwloc loc;

    ASSERT_EQ(place(info, a, text + 0x20, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_MEMORY);
    EXPECT_EQ(loc.pieces[0].value, 0x10010u);

    const dbg_variable *sum = variable("add_points", "sum");

    ASSERT_NE(sum, nullptr);
    EXPECT_EQ(sum->kind, DBG_VARIABLE_LOCAL);
    ASSERT_EQ(place(info, sum, text + 0x20, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].value, 0x10004u);

    // The inlined call's parameter, held by the call.
    const dbg_variable *value = variable("add_points", "value");

    ASSERT_NE(value, nullptr);
    EXPECT_TRUE(info.functions[value->function].inlined);
    ASSERT_EQ(place(info, value, text + 0x40, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].value, 0x1001Cu);
}

TEST_F(pdb_test, WritesRegisterRangesAsLocationLists)
{
    load("progpdbopt.exe", "progpdbopt.pdb");

    // S_DEFRANGE_REGISTER: n is in ECX, but for a gap of 14 bytes 65 bytes in.
    const dbg_variable *n = variable("count_down", "n");

    ASSERT_NE(n, nullptr);
    ASSERT_EQ(n->location.kind, DBG_LOCATION_LIST);

    uint64_t start = dbg_function_named(&info, "count_down")->entry;
    dwloc    loc;

    ASSERT_EQ(place(info, n, start, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_REGISTER);
    EXPECT_EQ(loc.pieces[0].value, (uint64_t)DW_X86_RCX);
    EXPECT_EQ(place(info, n, start + 65, &loc), DWEXPR_UNAVAILABLE);
    EXPECT_EQ(place(info, n, start + 65 + 14, &loc), DWEXPR_OK);

    // a is in RCX all along add_points: one range, but a register's, still a list.
    const dbg_variable *a = variable("add_points", "a");

    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->location.kind, DBG_LOCATION_LIST);

    // Optimized out.
    const dbg_variable *sum = variable("add_points", "sum");

    ASSERT_NE(sum, nullptr);
    EXPECT_EQ(sum->location.kind, DBG_LOCATION_NONE);
}

TEST_F(pdb_test, ReadsCTypes)
{
    load("progpdb.exe", "progpdb.pdb");

    auto of_variable = [this](const char *name)
    {
        const dbg_variable *v = dbg_variable_named(&info, name);

        return v ? text_of(v->type, name) : std::string("(none)");
    };

    EXPECT_EQ(of_variable("counter"), "int counter");
    EXPECT_EQ(of_variable("greeting"), "const char greeting[6]");
    EXPECT_EQ(of_variable("ratio"), "volatile double ratio");
    EXPECT_EQ(of_variable("paint"), "enum colour paint");
    EXPECT_EQ(of_variable("origin"), "struct point origin");

    uint32_t point = dbg_type_named(&info, "point");
    uint32_t alias = dbg_type_named(&info, "point_t");

    ASSERT_NE(point, DBG_NONE);
    EXPECT_EQ(info.types[point].kind, DBG_TYPE_STRUCTURE);
    EXPECT_FALSE(info.types[point].declaration);
    EXPECT_EQ(info.types[point].size, 12u);
    EXPECT_FALSE(info.types[point].cxx);
    ASSERT_EQ(info.types[point].member_count, 4u);

    // S_UDT's typedef.
    ASSERT_NE(alias, DBG_NONE);
    EXPECT_EQ(info.types[alias].kind, DBG_TYPE_TYPEDEF);
    EXPECT_EQ(info.types[alias].target, point);

    const dbg_member *y = member(point, "y"), *flags = member(point, "flags"), *kind = member(point, "kind");

    ASSERT_NE(y, nullptr);
    EXPECT_EQ(y->offset, 4u);
    EXPECT_EQ(text_of(y->type), "int");
    ASSERT_NE(flags, nullptr);
    EXPECT_EQ(flags->offset, 8u);
    EXPECT_EQ(flags->bit_offset, 64u);
    EXPECT_EQ(flags->bit_size, 3);
    EXPECT_EQ(text_of(flags->type), "unsigned char");
    ASSERT_NE(kind, nullptr);
    EXPECT_EQ(kind->bit_offset, 67u);
    EXPECT_EQ(kind->bit_size, 5);

    uint32_t colour = dbg_type_named(&info, "colour");

    ASSERT_NE(colour, DBG_NONE);
    EXPECT_EQ(info.types[colour].kind, DBG_TYPE_ENUMERATION);
    EXPECT_EQ(info.types[colour].size, 4u);
    ASSERT_EQ(info.types[colour].member_count, 3u);
    EXPECT_EQ(member(colour, "COLOUR_BLUE")->value, 4);
    EXPECT_EQ(member(colour, "COLOUR_BLUE")->kind, DBG_MEMBER_ENUMERATOR);

    const dbg_type *array = &info.types[dbg_type_strip(&info, dbg_variable_named(&info, "greeting")->type)];

    ASSERT_EQ(array->kind, DBG_TYPE_ARRAY);
    ASSERT_EQ(array->member_count, 1u);
    EXPECT_EQ(info.members[array->first_member].kind, DBG_MEMBER_DIMENSION);
    EXPECT_EQ(info.members[array->first_member].value, 6);

    uint32_t base = dbg_type_strip(&info, array->target);

    EXPECT_EQ(info.types[base].kind, DBG_TYPE_BASE);
    EXPECT_EQ(info.types[base].encoding, DW_ATE_signed_char);

    // A procedure's type: what it returns, and its parameters.
    const dbg_function *add = dbg_function_named(&info, "add_points");

    ASSERT_NE(add, nullptr);
    EXPECT_EQ(dbg_type_at_die(&info, 0x1006) != DBG_NONE, true);
    EXPECT_EQ(text_of(dbg_type_at_die(&info, 0x1006)), "int (const struct point *, const struct point *)");
}

TEST_F(pdb_test, KeepsCTypesBesideCxxWithoutDebuggingInformation)
{
    // The C program linked with an object of C++ that has no debugging information, as the C library's are: its
    // module says C++, but has no source in the program, and the types stay C's.
    load("progpdbmix.exe", "progpdbmix.pdb");

    const dbg_variable *origin = dbg_variable_named(&info, "origin");

    ASSERT_NE(origin, nullptr);
    EXPECT_EQ(text_of(origin->type, "origin"), "struct point origin");
    EXPECT_FALSE(info.types[dbg_type_named(&info, "point")].cxx);
}

TEST_F(pdb_test, ReadsCxxClasses)
{
    load("cxxpdb.exe", "cxxpdb.pdb");

    EXPECT_EQ(info.units[0].language, DW_LANG_C_plus_plus_14);

    uint32_t rectangle = dbg_type_named(&info, "shapes::rectangle");
    uint32_t shape     = dbg_type_named(&info, "shape");

    ASSERT_NE(rectangle, DBG_NONE);
    ASSERT_NE(shape, DBG_NONE);
    EXPECT_EQ(info.types[rectangle].kind, DBG_TYPE_CLASS);
    EXPECT_FALSE(info.types[rectangle].declaration);
    EXPECT_STREQ(info.types[rectangle].name, "rectangle");
    EXPECT_STREQ(info.types[rectangle].qualified_name, "shapes::rectangle");
    EXPECT_EQ(info.types[rectangle].size, 0x18u);
    EXPECT_TRUE(info.types[rectangle].cxx);
    EXPECT_EQ(text_of(rectangle), "shapes::rectangle");

    const dbg_member *first = &info.members[info.types[rectangle].first_member];

    EXPECT_EQ(first->kind, DBG_MEMBER_BASE);
    EXPECT_EQ(first->type, shape);
    EXPECT_EQ(first->offset, 0u);
    ASSERT_NE(member(rectangle, "height"), nullptr);
    EXPECT_EQ(member(rectangle, "height")->offset, 0x10u);

    const dbg_member *vptr = member(shape, "_vptr$shape");

    ASSERT_NE(vptr, nullptr);
    EXPECT_TRUE(vptr->artificial);
    EXPECT_EQ(member(shape, "id")->offset, 8u);

    uint32_t buffer = dbg_type_named(&info, "shapes::buffer<long,4>");

    ASSERT_NE(buffer, DBG_NONE);
    EXPECT_EQ(info.types[buffer].size, 16u);
    EXPECT_EQ(text_of(member(buffer, "items")->type, "items"), "long items[4]");

    // Names as the publics give them, demangled.
    const dbg_function *sum = dbg_function_named(&info, "shapes::buffer<long, 4>::sum");

    ASSERT_NE(sum, nullptr);
    EXPECT_STREQ(sum->display_name, "shapes::buffer<long, 4>::sum() const");
    EXPECT_STREQ(sum->linkage_name, "_ZNK6shapes6bufferIlLi4EE3sumEv");
    EXPECT_EQ(text_of(sum->type), "long");

    const dbg_function *plus = dbg_function_named(&info, "_ZNK6shapes9rectangleplERKS0_");

    ASSERT_NE(plus, nullptr);
    EXPECT_EQ(text_of(plus->type), "shapes::rectangle");

    // A reference parameter.
    const dbg_variable *s = variable("measure", "s");

    ASSERT_NE(s, nullptr);
    EXPECT_EQ(text_of(s->type, "s"), "const shapes::shape &s");
}

TEST_F(pdb_test, FindsTheBodyOfAFunctionOnOneLine)
{
    load("cxxpdb.exe", "cxxpdb.pdb");

    // area() and measure() are each written on one line: CodeView gives them one row and no end of their prologue.
    // Their bodies start where this and s are in place, after the prologue that stores them.
    const dbg_function *area    = dbg_function_named(&info, "shapes::rectangle::area");
    const dbg_function *measure = dbg_function_named(&info, "measure");

    ASSERT_NE(area, nullptr);
    ASSERT_NE(measure, nullptr);
    EXPECT_EQ(area->entry, text + 0x220);
    EXPECT_EQ(dbg_function_body(&info, area), text + 0x229);
    EXPECT_EQ(measure->entry, text + 0x70);
    EXPECT_EQ(dbg_function_body(&info, measure), text + 0x79);

    // A function of several lines still starts at its second.
    const dbg_function *sum = dbg_function_named(&info, "shapes::buffer<long, 4>::sum");

    ASSERT_NE(sum, nullptr);
    EXPECT_NE(dbg_function_body(&info, sum), sum->entry);
}

}  // namespace
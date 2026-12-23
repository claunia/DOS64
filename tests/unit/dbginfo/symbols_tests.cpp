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
 * @file symbols_tests.cpp
 * @brief Tests of DEBUG's symbols: functions and variables with their ranges and locations from DWARF, inlined calls,
 * scopes, the exports, and C++ names demangled by LLVM's Itanium demangler, on images the SDK built.
 */

#include <cstdlib>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "dbginfo.h"
#include "demangle.h"
#include "images.h"

namespace
{

std::string demangled(const char *mangled)
{
    char *text = dbg_demangle(mangled);

    if(!text) return "(none)";

    std::string out(text);

    free(text);

    return out;
}

TEST(demangle, DemanglesItaniumNames)
{
    // As llvm-cxxfilt gives them.
    EXPECT_EQ(demangled("_ZN6shapes9rectangleC2Eii"), "shapes::rectangle::rectangle(int, int)");
    EXPECT_EQ(demangled("_ZNK6shapes6bufferIlLi4EE3sumEv"), "shapes::buffer<long, 4>::sum() const");
    EXPECT_EQ(demangled("_ZdlPvy"), "operator delete(void*, unsigned long long)");
    EXPECT_EQ(demangled("_ZL7measureRKN6shapes5shapeE"), "measure(shapes::shape const&)");
    EXPECT_EQ(demangled("_ZNK6shapes9rectangleplERKS0_"),
              "shapes::rectangle::operator+(shapes::rectangle const&) const");
    EXPECT_EQ(demangled("_ZNSt3__16vectorIiNS_9allocatorIiEEE9push_backEOi"),
              "std::__1::vector<int, std::__1::allocator<int>>::push_back(int&&)");
    EXPECT_EQ(demangled("_ZZ4mainE5count"), "main::count");
}

TEST(demangle, RefusesWhatIsNotMangled)
{
    EXPECT_EQ(demangled("main"), "(none)");
    EXPECT_EQ(demangled(""), "(none)");
    EXPECT_EQ(demangled("_Z"), "(none)");
    EXPECT_EQ(demangled("_Zjunk"), "(none)");
    EXPECT_EQ(demangled("_ZN6shapes"), "(none)");
    EXPECT_EQ(dbg_demangle(nullptr), nullptr);
}

struct symbols_test : ::testing::Test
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

    const dbg_variable *variable(const char *name, uint32_t function)
    {
        for(size_t i = 0; i < info.variable_count; i++)
            if(!strcmp(info.variables[i].name, name) && info.variables[i].function == function)
                return &info.variables[i];

        return nullptr;
    }

    std::string at(uint64_t address)
    {
        const dbg_function *f = dbg_function_at(&info, address);

        return f ? f->display_name : "(none)";
    }
};

TEST_F(symbols_test, ReadsFunctions)
{
    for(const char *name : {"prog5.exe", "prog4.exe"})
    {
        SCOPED_TRACE(name);
        load(name);

        const dbg_function *add = dbg_function_named(&info, "add_points");

        ASSERT_NE(add, nullptr);
        EXPECT_FALSE(add->inlined);
        EXPECT_TRUE(add->external);
        EXPECT_EQ(add->depth, 0);
        ASSERT_EQ(add->range_count, 1u);
        EXPECT_EQ(info.ranges[add->first_range].low, 0x140001000u);
        EXPECT_EQ(info.ranges[add->first_range].high, 0x14000104Bu);
        EXPECT_EQ(add->entry, 0x140001000u);
        EXPECT_EQ(add->decl_line, 53u);
        ASSERT_NE(add->decl_file, DBG_NONE);
        EXPECT_STREQ(info.files[add->decl_file], "./prog.c");
        EXPECT_EQ(add->frame_base.kind, DBG_LOCATION_EXPRESSION);
        EXPECT_EQ(add->frame_base.expression[0], 0x57);  // DW_OP_reg7, RSP
        EXPECT_NE(add->type_die, 0u);

        const dbg_function *down = dbg_function_named(&info, "count_down");

        ASSERT_NE(down, nullptr);
        EXPECT_FALSE(down->external);

        // The body starts after the prologue, where the line table marks it.
        EXPECT_EQ(dbg_function_body(&info, add), 0x14000100Eu);
        EXPECT_EQ(dbg_function_body(&info, down), 0x1400010C8u);

        // twice() was only ever inlined: it is no function of its own.
        EXPECT_EQ(dbg_function_named(&info, "twice"), nullptr);
        EXPECT_EQ(dbg_function_named(&info, "lib_scale"), nullptr);

        dbg_info_free(&info);
    }
}

TEST_F(symbols_test, ReadsInlinedCalls)
{
    for(const char *name : {"prog5.exe", "prog4.exe"})
    {
        SCOPED_TRACE(name);
        load(name);

        const dbg_function *call = dbg_function_at(&info, 0x140001042);

        ASSERT_NE(call, nullptr);
        EXPECT_TRUE(call->inlined);
        EXPECT_STREQ(call->name, "twice");
        EXPECT_EQ(call->depth, 1);
        EXPECT_EQ(call->call_line, 58u);
        EXPECT_EQ(call->call_column, 12u);
        ASSERT_NE(call->call_file, DBG_NONE);
        EXPECT_STREQ(info.files[call->call_file], "./prog.c");
        EXPECT_EQ(call->decl_line, 51u);
        EXPECT_EQ(call->entry, 0x140001040u);
        ASSERT_NE(call->parent, DBG_NONE);
        EXPECT_STREQ(info.functions[call->parent].name, "add_points");

        // It takes its caller's frame base.
        EXPECT_EQ(call->frame_base.kind, DBG_LOCATION_EXPRESSION);

        // Its argument, named by its abstract origin.
        const dbg_variable *value = variable("value", dbg_function_index(&info, call));

        ASSERT_NE(value, nullptr);
        EXPECT_EQ(value->kind, DBG_VARIABLE_ARGUMENT);

        EXPECT_EQ(at(0x140001046), "add_points");
        EXPECT_EQ(at(0x140001050), "dos64_start");
        EXPECT_EQ(at(0x14000110B), "count_down");
        EXPECT_EQ(at(0x14000110C), "(none)");

        dbg_info_free(&info);
    }

    // At -O2 too, where it is two bytes.
    load("progopt.exe");

    const dbg_function *call = dbg_function_at(&info, 0x14000100A);

    ASSERT_NE(call, nullptr);
    EXPECT_TRUE(call->inlined);
    EXPECT_STREQ(call->name, "twice");
}

TEST_F(symbols_test, ReadsVariablesAndScopes)
{
    load("prog5.exe");

    uint32_t add  = dbg_function_index(&info, dbg_function_named(&info, "add_points"));
    uint32_t down = dbg_function_index(&info, dbg_function_named(&info, "count_down"));

    ASSERT_NE(add, DBG_NONE);
    ASSERT_NE(down, DBG_NONE);
    EXPECT_EQ(info.variable_count, 14u);

    const dbg_variable *a = variable("a", add), *sum = variable("sum", add);

    ASSERT_NE(a, nullptr);
    ASSERT_NE(sum, nullptr);
    EXPECT_EQ(a->kind, DBG_VARIABLE_ARGUMENT);
    EXPECT_EQ(sum->kind, DBG_VARIABLE_LOCAL);
    EXPECT_EQ(sum->decl_line, 55u);
    EXPECT_EQ(sum->scope, DBG_NONE);
    ASSERT_EQ(sum->location.kind, DBG_LOCATION_EXPRESSION);
    EXPECT_EQ(sum->location.expression[0], 0x91);  // DW_OP_fbreg

    // The loop's variables, in its scopes.
    const dbg_variable *i = variable("i", down), *square = variable("square", down);

    ASSERT_NE(i, nullptr);
    ASSERT_NE(square, nullptr);
    ASSERT_NE(i->scope, DBG_NONE);
    ASSERT_NE(square->scope, DBG_NONE);
    EXPECT_EQ(info.scopes[square->scope].parent, i->scope);
    EXPECT_EQ(info.scopes[i->scope].function, down);
    EXPECT_EQ(info.scopes[i->scope].parent, DBG_NONE);

    // Globals at their addresses.
    const dbg_variable *counter = dbg_variable_named(&info, "counter");
    const dbg_variable *origin  = dbg_variable_named(&info, "origin");

    ASSERT_NE(counter, nullptr);
    ASSERT_NE(origin, nullptr);
    EXPECT_EQ(counter->kind, DBG_VARIABLE_GLOBAL);
    EXPECT_EQ(counter->address, 0x140004000u);
    EXPECT_EQ(origin->kind, DBG_VARIABLE_STATIC);
    EXPECT_EQ(origin->address, 0x140004010u);
    EXPECT_EQ(dbg_variable_named(&info, "greeting")->address, 0x140002000u);
    EXPECT_EQ(dbg_variable_named(&info, "sum"), nullptr);

    // DWARF 4 gives the same addresses, through DW_OP_addr.
    dbg_info_free(&info);
    load("prog4.exe");
    ASSERT_NE(dbg_variable_named(&info, "ratio"), nullptr);
    EXPECT_EQ(dbg_variable_named(&info, "ratio")->address, 0x140004008u);
}

TEST_F(symbols_test, ListsSymbolsByAddress)
{
    load("prog5.exe");

    const dbg_symbol *s = dbg_symbol_at(&info, 0x140001010);

    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s->name, "add_points");
    EXPECT_EQ(s->kind, DBG_SYMBOL_FUNCTION);
    EXPECT_EQ(s->size, 0x4Bu);

    s = dbg_symbol_at(&info, 0x140004004);
    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s->name, "paint");
    EXPECT_EQ(s->kind, DBG_SYMBOL_DATA);

    for(size_t i = 1; i < info.symbol_count; i++) EXPECT_LE(info.symbols[i - 1].address, info.symbols[i].address);
}

TEST_F(symbols_test, DemanglesCxxFunctions)
{
    load("cxx.exe");

    const dbg_function *sum = dbg_function_named(&info, "shapes::buffer<long, 4>::sum");

    ASSERT_NE(sum, nullptr);
    EXPECT_STREQ(sum->display_name, "shapes::buffer<long, 4>::sum() const");
    EXPECT_STREQ(sum->name, "sum");
    EXPECT_STREQ(sum->linkage_name, "_ZNK6shapes6bufferIlLi4EE3sumEv");
    EXPECT_EQ(info.ranges[sum->first_range].low, 0x140001150u);

    const dbg_function *plus = dbg_function_named(&info, "_ZNK6shapes9rectangleplERKS0_");

    ASSERT_NE(plus, nullptr);
    EXPECT_STREQ(plus->display_name, "shapes::rectangle::operator+(shapes::rectangle const&) const");

    ASSERT_NE(dbg_function_named(&info, "measure"), nullptr);
    EXPECT_STREQ(dbg_function_named(&info, "measure")->display_name, "measure(shapes::shape const&)");
    EXPECT_EQ(at(0x1400010C0), "shapes::rectangle::rectangle(int, int)");
    EXPECT_EQ(at(0x140001000), "dos64_start");

    // A C function keeps its name.
    ASSERT_NE(dbg_function_named(&info, "__cxa_pure_virtual"), nullptr);

    // The global of a class template's type, demangled names aside.
    ASSERT_NE(dbg_variable_named(&info, "numbers"), nullptr);
}

TEST_F(symbols_test, ReadsADllsFunctionsBesideItsExports)
{
    load("lib.dll");

    const dbg_function *negate = dbg_function_named(&info, "lib_negate");

    ASSERT_NE(negate, nullptr);
    EXPECT_EQ(info.ranges[negate->first_range].low, info.image_base + 0x1030);

    // The export and the function at the same address.
    const dbg_symbol *s = dbg_symbol_at(&info, info.image_base + 0x1031);

    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s->name, "lib_negate");
}

}  // namespace
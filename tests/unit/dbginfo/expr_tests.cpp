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
 * @file expr_tests.cpp
 * @brief Tests of DEBUG's expressions (.P, .W): variables, members, indexing, pointers, casts, arithmetic and
 * comparisons, registers, values shown in their types and set, on C and C++ images the SDK built.
 */

#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include "program.h"

namespace
{

constexpr uint64_t vars_base  = 0x140000000;
constexpr uint64_t lib_base   = 0x180000000;
constexpr uint64_t stack_base = 0x10000000;

std::string hex(uint64_t value)
{
    char text[24];

    snprintf(text, sizeof(text), "0x%016llX", (unsigned long long)value);
    return text;
}

/** vars.exe and lib.dll, not running: globals only. */
struct expr_c : ::testing::Test
{
    debugged d;

    void SetUp() override
    {
        d.load("vars.exe", vars_base);
        d.load("lib.dll", lib_base);
    }

    uint64_t address_of(const char *name)
    {
        const dbg_variable *v = dbg_variable_named(&d.session->images[0].info, name);

        return v ? v->address + d.session->images[0].bias : 0;
    }
};

TEST_F(expr_c, ShowsNumbersInTheirTypes)
{
    EXPECT_EQ(d.print("scale"), "(double) 2.5");
    EXPECT_EQ(d.print("ratio"), "(float) -0.25");
    EXPECT_EQ(d.print("small"), "(signed char) -5 '\\373'");
    EXPECT_EQ(d.print("big"), "(unsigned long long) 81985529216486895");
    EXPECT_EQ(d.print("flag"), "(_Bool) true");
    EXPECT_EQ(d.print("hidden"), "(int) 42");
}

TEST_F(expr_c, ShowsEnumerationsByName)
{
    EXPECT_EQ(d.print("shade"), "(enum shade) SHADE_DARK");
    EXPECT_EQ(d.print("shades"), "(enum shade) (SHADE_DARK | SHADE_EDGE)");
    EXPECT_EQ(d.print("mode"), "(mode_t) MODE_ON");
    EXPECT_EQ(d.print("SHADE_LIGHT"), "(enum shade) SHADE_LIGHT");
    EXPECT_EQ(d.print("(enum shade)4"), "(enum shade) SHADE_EDGE");
    EXPECT_EQ(d.print("(enum shade)8"), "(enum shade) 8");
    EXPECT_EQ(d.print("shade == SHADE_DARK"), "(int) 1");
}

TEST_F(expr_c, ShowsStructuresArraysAndStrings)
{
    uint64_t second = address_of("second");

    ASSERT_NE(second, 0u);

    std::string first = d.print("first");

    EXPECT_EQ(first.rfind("(struct node) {value = 1, name = 0x", 0), 0u) << first;
    EXPECT_NE(first.find(" \"first\", next = " + hex(second) + "}"), std::string::npos) << first;
    EXPECT_EQ(d.print("grid"), "(int [2][3]) {{1, 2, 3}, {4, 5, 6}}");
    EXPECT_EQ(d.print("grid[1]"), "(int [3]) {4, 5, 6}");
    EXPECT_EQ(d.print("grid[1][2]"), "(int) 6");
    EXPECT_EQ(d.print("values"), "(short [4]) {-1, 2, -3, 4}");
    EXPECT_EQ(d.print("number"), "(union number) {i = 1065353216, f = 1, bytes = \"\\0\\0\\200?\"}");
    EXPECT_EQ(d.print("number.f"), "(float) 1");

    std::string message = d.print("message");

    EXPECT_EQ(message.rfind("(const char *) 0x", 0), 0u) << message;
    EXPECT_NE(message.find(" \"a message\""), std::string::npos) << message;
}

TEST_F(expr_c, FollowsPointersAndMembers)
{
    uint64_t second = address_of("second");

    EXPECT_EQ(d.print("first.next"), "(struct node *) " + hex(second));
    EXPECT_EQ(d.print("first.next->value"), "(int) 2");
    EXPECT_EQ(d.print("(*first.next).value"), "(int) 2");
    EXPECT_NE(d.print("first.next->name").find("\"second\""), std::string::npos);
    EXPECT_EQ(d.print("*first.next->name"), "(const char) 115 's'");
    EXPECT_EQ(d.print("first.next->name[1]"), "(const char) 101 'e'");
    EXPECT_EQ(d.print("first.next->next"), "(struct node *) 0x0000000000000000");
    EXPECT_EQ(d.print("&second"), "(struct node *) " + hex(second));
    EXPECT_EQ(d.print("&first.next->value == &second.value"), "(int) 1");
    EXPECT_EQ(d.print("*grid[1]"), "(int) 4");
    EXPECT_EQ(d.print("*(values + 3)"), "(short) 4");
    EXPECT_EQ(d.print("&values[3] - &values[1]"), "(long long) 2");
    EXPECT_EQ(d.print("&grid[1][0] - &grid[0][0]"), "(long long) 3");
}

TEST_F(expr_c, Casts)
{
    EXPECT_EQ(d.print("(char)65"), "(char) 65 'A'");
    EXPECT_EQ(d.print("(unsigned char)-1"), "(unsigned char) 255 '\\377'");
    EXPECT_EQ(d.print("(int)scale"), "(int) 2");
    EXPECT_EQ(d.print("(double)7 / 2"), "(double) 3.5");
    EXPECT_EQ(d.print("*(int *)&number"), "(int) 1065353216");
    EXPECT_EQ(d.print("((struct node *)&second)->value"), "(int) 2");
    EXPECT_EQ(d.print("(unsigned long long)-1"), "(unsigned long long) 18446744073709551615");
    EXPECT_EQ(d.print("(long)-1"), "(long) -1");
    EXPECT_EQ(d.print("(_Bool)5"), "(_Bool) true");
}

TEST_F(expr_c, ArithmeticAndComparisons)
{
    EXPECT_EQ(d.print("1 + 2 * 3"), "(int) 7");
    EXPECT_EQ(d.print("(1 + 2) * 3"), "(int) 9");
    EXPECT_EQ(d.print("-7 / 2"), "(int) -3");
    EXPECT_EQ(d.print("-7 % 3"), "(int) -1");
    EXPECT_EQ(d.print("1 << 4 | 0x0F & 3"), "(int) 19");
    EXPECT_EQ(d.print("0x10 ^ 1"), "(int) 17");
    EXPECT_EQ(d.print("~0"), "(int) -1");
    EXPECT_EQ(d.print("!5"), "(int) 0");
    EXPECT_EQ(d.print("10u - 20"), "(unsigned int) 4294967286");
    EXPECT_EQ(d.print("017 + 0x1F"), "(int) 46");
    EXPECT_EQ(d.print("4294967296"), "(long long) 4294967296");
    EXPECT_EQ(d.print("0xFFFFFFFF"), "(unsigned int) 4294967295");
    EXPECT_EQ(d.print("1.5 * 2"), "(double) 3");
    EXPECT_EQ(d.print("'A' + 1"), "(int) 66");
    EXPECT_EQ(d.print("'\\n'"), "(int) 10");
    EXPECT_EQ(d.print("scale * 2 > 4.9 && big != 0"), "(int) 1");
    EXPECT_EQ(d.print("-1 < 0u"), "(int) 0");
    EXPECT_EQ(d.print("values[0] < 0"), "(int) 1");
    EXPECT_EQ(d.print("3 >= 3 || nosuch"), "(int) 1");
    EXPECT_EQ(d.print("0 && *(int *)0"), "(int) 0");
    EXPECT_EQ(d.print("1 == 1"), "(int) 1") << "C's comparisons give int, not bool";
}

TEST_F(expr_c, SetsVariables)
{
    EXPECT_EQ(d.print("scale = 3.25"), "(double) 3.25");
    EXPECT_EQ(d.program.get<double>(address_of("scale")), 3.25);
    EXPECT_EQ(d.print("first.value = 10"), "(int) 10");
    EXPECT_EQ(d.print("first.value + 1"), "(int) 11");
    EXPECT_EQ(d.print("values[1] = -7"), "(short) -7");
    EXPECT_EQ(d.program.get<int16_t>(address_of("values") + 2), -7);
    EXPECT_EQ(d.print("shade = SHADE_LIGHT"), "(enum shade) SHADE_LIGHT");
    EXPECT_EQ(d.print("ratio = 2"), "(float) 2");
    EXPECT_EQ(d.print("flag = 0"), "(_Bool) false");
    EXPECT_EQ(d.print("first.next = 0"), "(struct node *) 0x0000000000000000");
    EXPECT_EQ(d.print("grid[0][1] = grid[1][2] * 7"), "(int) 42");
    EXPECT_EQ(d.print("second = first"),
              "(struct node) {value = 10, name = " + hex(d.program.get<uint64_t>(address_of("first") + 8)) +
                  " \"first\", next = 0x0000000000000000}");
}

TEST_F(expr_c, SaysWhatIsWrong)
{
    EXPECT_EQ(d.print("nosuch"), "No symbol \"nosuch\" in the current context");
    EXPECT_EQ(d.print("first.nope"), "There is no member named nope");
    EXPECT_EQ(d.print("scale.x"), "The expression is not a structure or a union");
    EXPECT_EQ(d.print("1 / 0"), "Division by zero");
    EXPECT_EQ(d.print("1 +"), "The expression ends too early");
    EXPECT_EQ(d.print("1 2"), "Syntax error at \"2\"");
    EXPECT_EQ(d.print("(1 + 2"), "A ) is missing");
    EXPECT_EQ(d.print("*scale"), "Only a pointer can be followed with *");
    EXPECT_EQ(d.print("5 = 3"), "The expression is not an object that can be set");
    EXPECT_EQ(d.print("*(int *)0"), "Cannot read memory at 0x0000000000000000");
    EXPECT_EQ(d.print("$rax"), "Registers need a program");
    EXPECT_EQ(d.run(".P"), "(refused)");
}

TEST_F(expr_c, ConditionsAndNumbers)
{
    dbg_expr_env env;
    bool         truth = false;
    char         error[128];
    uint64_t     number = 0, address = 0, size = 0;

    stk_chosen_env(&d.inspect->stack, &env);
    EXPECT_TRUE(dbg_expr_truth(&env, "hidden == 42 && first.next->value == 2", &truth, error, sizeof(error)));
    EXPECT_TRUE(truth);
    EXPECT_TRUE(dbg_expr_truth(&env, "message[0] != 'a'", &truth, error, sizeof(error)));
    EXPECT_FALSE(truth);
    EXPECT_TRUE(dbg_expr_truth(&env, "0.0", &truth, error, sizeof(error)));
    EXPECT_FALSE(truth);
    EXPECT_FALSE(dbg_expr_truth(&env, "first", &truth, error, sizeof(error)));
    EXPECT_STREQ(error, "The expression is not a number or a pointer");

    // Conditions never set anything.
    EXPECT_FALSE(dbg_expr_truth(&env, "hidden = 1", &truth, error, sizeof(error)));
    EXPECT_EQ(d.print("hidden"), "(int) 42");

    EXPECT_TRUE(dbg_expr_number(&env, "grid[1][0] * 0x10", &number, error, sizeof(error)));
    EXPECT_EQ(number, 0x40u);
    EXPECT_TRUE(dbg_expr_lvalue(&env, "second.next", &address, &size, error, sizeof(error)));
    EXPECT_EQ(address, address_of("second") + 16);
    EXPECT_EQ(size, 8u);
    EXPECT_FALSE(dbg_expr_lvalue(&env, "hidden + 1", &address, &size, error, sizeof(error)));
}

TEST_F(expr_c, FunctionsAndExports)
{
    const dbg_function *walk = dbg_function_named(&d.session->images[0].info, "walk");

    ASSERT_NE(walk, nullptr);
    EXPECT_EQ(d.print("walk"), "(void (*)(void)) " + hex(walk->entry + d.session->images[0].bias) + " <walk>");
    EXPECT_EQ(d.print("lib_negate"), "(void (*)(void)) " + hex(lib_base + 0x1030) + " <lib_negate>");

    std::string scaler = d.print("scaler");

    EXPECT_EQ(scaler.rfind("(int (*)(int, int)) 0x", 0), 0u) << scaler;
}

TEST_F(expr_c, WatchesExpressions)
{
    EXPECT_EQ(d.run(".WL"), "No expressions are watched");
    EXPECT_EQ(d.run(".W hidden"), "");
    EXPECT_EQ(d.run(".W grid[1][1] + 1"), "");
    EXPECT_EQ(d.run(".WL"), "0: hidden = (int) 42\n1: grid[1][1] + 1 = (int) 6");

    // At each stop they are shown, in the stopped frame.
    d.program.stack(stack_base, 0x1000);
    d.program.put64(stack_base + 0x48, 0);
    EXPECT_EQ(d.stop(vars_base + 0x10e7, stack_base), "0: hidden = (int) 42\n1: grid[1][1] + 1 = (int) 6\n");
    EXPECT_EQ(d.run(".WC 0"), "");
    EXPECT_EQ(d.run(".WC 0"), "No expression 0 is watched");
    EXPECT_EQ(d.run(".W local"), "0: local = (int) 0");
    EXPECT_EQ(d.run(".WL"), "0: local = (int) 0\n1: grid[1][1] + 1 = (int) 6");
    EXPECT_EQ(d.run(".WC *"), "");
    EXPECT_EQ(d.run(".WL"), "No expressions are watched");
    EXPECT_EQ(d.run(".WC x"), "(refused)");
}

/** vars.exe stopped in walk, which lib_scale's caller: a block's local hides a global, a unit's static. */
TEST_F(expr_c, LooksUpNamesFromTheFrame)
{
    // walk at its loop's body, inside the block of scale: RSP is its frame's, CFA RSP + 0x50.
    uint64_t rsp = stack_base + 0x100;

    d.program.stack(stack_base, 0x1000);
    d.program.put64(rsp + 0x40, address_of("first"));   // list
    d.program.put32(rsp + 0x3C, 2);                     // limit
    d.program.put32(rsp + 0x38, 10);                    // total
    d.program.put64(rsp + 0x30, address_of("second"));  // n
    d.program.put32(rsp + 0x2C, 20);                    // scale, the block's
    d.program.put64(rsp + 0x48, vars_base + 0x10DF);    // the return address, into dos64_start
    d.program.put64(rsp + 0x50 + 0x48, 0);              // and dos64_start's, the end
    d.stop(vars_base + 0x104F, rsp);

    EXPECT_EQ(d.print("scale"), "(int) 20");
    EXPECT_EQ(d.print("::scale"), "(double) 2.5");
    EXPECT_EQ(d.print("n->name"), d.print("second.name"));
    EXPECT_EQ(d.print("list->next == n"), "(int) 1");
    EXPECT_EQ(d.print("limit + total"), "(int) 12");
    EXPECT_EQ(d.print("hidden"), "(int) 42");
    EXPECT_EQ(d.print("$rsp"), "(void *) " + hex(rsp));
    EXPECT_EQ(d.print("rip"), "(void (*)(void)) " + hex(vars_base + 0x104F) + " <walk+4F>");
    EXPECT_EQ(d.print("$rax"), "The register is not known in this frame");
    EXPECT_EQ(d.print("$rax = 5"), "(long long) 5");
    EXPECT_EQ(d.program.set_register, (uint64_t)DW_X86_RAX);
    EXPECT_EQ(d.program.set_value, 5u);
    EXPECT_EQ(d.print("rax * 2"), "(long long) 10");

    // Setting a local writes it to the frame.
    EXPECT_EQ(d.print("total = total + scale"), "(int) 30");
    EXPECT_EQ(d.program.get<int32_t>(rsp + 0x38), 30);

    // In dos64_start, the caller, which calls walk: its locals, and the global scale again.
    EXPECT_EQ(d.run(".F 1").find(">1 "), 0u);
    EXPECT_EQ(d.print("scale"), "(double) 2.5");
    EXPECT_EQ(d.print("local"), "(int) 0");
    EXPECT_EQ(d.print("total"), "No symbol \"total\" in the current context") << "walk's, not dos64_start's";
}

/** progopt.exe, built with -O2: variables in registers and in location lists, and values that are nowhere. */
TEST(expr_optimized, RegistersAndLocationLists)
{
    debugged d;

    d.load("progopt.exe", vars_base);
    d.load("lib.dll", lib_base);
    d.program.stack(stack_base, 0x1000);
    d.program.put64(stack_base + 0x100, 0);

    // count_down's first instructions: n in RCX, total the constant 0.
    d.stop(vars_base + 0x1072, stack_base + 0x100,
           {
               {DW_X86_RCX, 6}
    });
    EXPECT_EQ(d.print("n"), "(int) 6");
    EXPECT_EQ(d.print("total"), "(int) 0");
    EXPECT_EQ(d.print("total = 1"), "The value cannot be set");
    EXPECT_EQ(d.print("n = 9"), "(int) 9");
    EXPECT_EQ(d.program.set_register, (uint64_t)DW_X86_RCX);
    EXPECT_EQ(d.program.set_value, 9u);
    EXPECT_EQ(d.print("n * 2"), "(int) 18");

    // Further on, total's list has no range there, and n's is an entry value.
    d.stop(vars_base + 0x10A0, stack_base + 0x100,
           {
               {DW_X86_RCX, 6}
    });
    EXPECT_EQ(d.print("total"), "\"total\" is not available here");
    EXPECT_EQ(d.print("n"), "(int) 6");
    d.stop(vars_base + 0x10B4, stack_base + 0x100,
           {
               {DW_X86_RCX, 6}
    });
    EXPECT_EQ(d.print("n"), "\"n\" is not available here");
}

/** varscxx.exe stopped in geo::point::length(), called by use() from dos64_start. */
struct expr_cxx : ::testing::Test
{
    debugged d;
    uint64_t rsp = stack_base + 0x200;
    uint64_t a   = 0;  ///< dos64_start's point a.

    void SetUp() override
    {
        d.load("varscxx.exe", vars_base);
        d.program.stack(stack_base, 0x1000);

        // dos64_start: RSP + 0x40 is its CFA; a at RSP + 40, r at RSP + 36.
        uint64_t start = rsp + 0x10 + 0x40;

        a = start + 40;
        d.program.put32(a, 1);       // id
        d.program.put32(a + 4, 1);   // x
        d.program.put32(a + 8, 2);   // y
        d.program.put32(a + 12, 2);  // along = y
        d.program.put64(start + 0x38, 0);

        // use(p, q): p at RSP + 48, q at RSP + 40; it returns into dos64_start.
        uint64_t use = rsp + 0x10;

        d.program.put64(use + 48, a);
        d.program.put64(use + 40, vars_base + 0x4004);  // numbers
        d.program.put64(use + 0x38, vars_base + 0x102A);

        // length(): this at RSP; it returns into use.
        d.program.put64(rsp, a);
        d.program.put64(rsp + 8, vars_base + 0x1058);
        d.stop(vars_base + 0x10C5, rsp);
    }
};

TEST_F(expr_cxx, MembersOfThis)
{
    EXPECT_EQ(d.print("this"), "(const geo::point *) " + hex(a));
    EXPECT_EQ(d.print("x"), "(int) 1");
    EXPECT_EQ(d.print("this->y"), "(int) 2");
    EXPECT_EQ(d.print("id"), "(int) 1");
    EXPECT_EQ(d.print("along"), "(geo::axis) y");
    EXPECT_EQ(d.print("*this"), "(const geo::point) {<geo::base> = {id = 1}, x = 1, y = 2, along = y}");
    EXPECT_EQ(d.print("x = 7"), "(int) 7");
    EXPECT_EQ(d.program.get<int32_t>(a + 4), 7);
}

TEST_F(expr_cxx, ClassesNamespacesAndTemplates)
{
    EXPECT_EQ(d.print("count"), "(int) 3");
    EXPECT_EQ(d.print("geo::point::count"), "(int) 3");
    EXPECT_EQ(d.print("created"), "(int) 0");
    EXPECT_EQ(d.print("geo::created"), "(int) 0");
    EXPECT_EQ(d.print("geo::axis::x"), "(geo::axis) x");
    EXPECT_EQ(d.print("geo::x"), "No symbol \"geo::x\" in the current context") << "an enum class's";
    EXPECT_EQ(d.print("numbers"), "(geo::pair<int>) {first = 4, second = 5}");
    EXPECT_EQ(d.print("numbers.first * numbers.second"), "(int) 20");
    EXPECT_EQ(d.print("(geo::base *)this"), "(geo::base *) " + hex(a));
    EXPECT_EQ(d.print("((geo::base *)this)->id"), "(int) 1");
}

TEST_F(expr_cxx, ComparisonsAndLogicalOperatorsGiveBool)
{
    EXPECT_EQ(d.print("x == y"), "(bool) false");
    EXPECT_EQ(d.print("x != y"), "(bool) true");
    EXPECT_EQ(d.print("x < y"), "(bool) true");
    EXPECT_EQ(d.print("x >= y"), "(bool) false");
    EXPECT_EQ(d.print("!x"), "(bool) false");
    EXPECT_EQ(d.print("x && y"), "(bool) true");
    EXPECT_EQ(d.print("0 || x == 2"), "(bool) false");
    EXPECT_EQ(d.print("true"), "(bool) true");
    EXPECT_EQ(d.print("(bool)5"), "(bool) true");
    EXPECT_EQ(d.print("(x < y) + 1"), "(int) 2");
}

TEST_F(expr_cxx, ReferencesInTheCallersFrame)
{
    EXPECT_EQ(d.run(".F 1").find(">1 "), 0u);
    EXPECT_EQ(d.print("p"), "(const geo::point &) {<geo::base> = {id = 1}, x = 1, y = 2, along = y}");
    EXPECT_EQ(d.print("p.y"), "(int) 2");
    EXPECT_EQ(d.print("&p"), "(const geo::point *) " + hex(a));
    EXPECT_EQ(d.print("q->second"), "(int) 5");
    EXPECT_EQ(d.print("x"), "No symbol \"x\" in the current context");
    EXPECT_EQ(d.print("$rax = 1"), "The register cannot be set here");
}

}  // namespace
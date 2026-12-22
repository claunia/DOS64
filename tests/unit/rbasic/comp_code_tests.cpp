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
 * @file comp_code_tests.cpp
 * @brief The compiler's code: arithmetic the code does itself checked against the interpreter on many programs made
 *        at random, the code calling the runtime only where it must, the IR read back from a section, and the speed of
 *        a compiled loop.
 */

#include "comp_helpers.h"

#include <gtest/gtest.h>
#include <chrono>
#include <random>
#include <sstream>

/** A program of random arithmetic: every type, operator and conversion, errors taken by a handler that goes on. */
static std::string random_program(std::mt19937 &rng)
{
    static const char *const vars[] = {"a%", "b%", "c&", "d&", "e!", "f!", "g#", "h#"};
    static const char *const ops[]  = {"+",    "-",   "*",    "/",     "\\",   " MOD ", " = ",   " <> ",  " < ",
                                       " <= ", " > ", " >= ", " AND ", " OR ", " XOR ", " EQV ", " IMP ", "^"};
    static const char *const lits[] = {"0",      "1",     "-1",   "2",    "7",      "100",      "32767",
                                       "-32768", "40000", "2.5",  "-0.5", "1E+38",  "1.5D+300", "65535&",
                                       "3.75",   "1E-45", "0.1#", "-7",   "123456", "0.0"};
    auto                     pick   = [&](size_t n) { return std::uniform_int_distribution<size_t>(0, n - 1)(rng); };
    auto                     term   = [&]() -> std::string
    {
        switch(pick(4))
        {
            case 0:
                return lits[pick(sizeof lits / sizeof *lits)];
            case 1:
                return std::string("-") + vars[pick(8)];
            case 2:
                return std::string("NOT ") + vars[pick(4)];
            default:
                return vars[pick(8)];
        }
    };
    std::ostringstream s;
    s << "ON ERROR GOTO handler\n";
    for(int i = 0; i < 8; i++) s << vars[i] << " = " << lits[pick(sizeof lits / sizeof *lits)] << "\n";
    for(int i = 0; i < 40; i++)
    {
        std::string e = term();
        int         n = (int)pick(3);
        for(int k = 0; k < n; k++) e = "(" + e + ")" + ops[pick(sizeof ops / sizeof *ops)] + term();
        s << vars[pick(8)] << " = " << e << "\n";
        if(i % 4 == 3) s << "PRINT a%; b%; c&; d&; e!; f!; g#; h#\n";
    }
    s << "PRINT a%; b%; c&; d&; e!; f!; g#; h#\nEND\nhandler:\nPRINT \"E\"; ERR;\nRESUME NEXT\n";
    return s.str();
}

TEST(CompCode, ArithmeticAsTheInterpreterComputesIt)
{
    std::mt19937 rng(331);
    for(int i = 0; i < 300; i++)
    {
        std::string text        = random_program(rng);
        rbx_options o           = {};
        o.checks                = true;
        std::string interpreted = run_program(text);
        ASSERT_EQ(run_compiled(text, o), interpreted) << text;
    }
}

TEST(CompCode, ArithmeticWithoutChecksWhereNothingOverflows)
{
    // Loops, arrays and procedures without /D give what the interpreter gives when nothing overflows
    const char *text = "DIM a(100) AS INTEGER, b#(5, 5)\n"
                       "FOR i% = 0 TO 100: a(i%) = i% * 3 - 50: NEXT\n"
                       "FOR i% = 0 TO 5: FOR j% = 0 TO 5: b#(i%, j%) = i% / (j% + 1): NEXT: NEXT\n"
                       "s& = 0: FOR i% = 0 TO 100: s& = s& + a(i%) * a(i%) MOD 7: NEXT\n"
                       "PRINT s&, b#(5, 2), b#(3, 4), Total(a())\n"
                       "FUNCTION Total& (x() AS INTEGER)\n"
                       "FOR k% = LBOUND(x) TO UBOUND(x): Total& = Total& + x(k%): NEXT\n"
                       "END FUNCTION\n";
    EXPECT_EQ(run_compiled(text, rbx_options{}), run_program(text));
}

/** How many instructions a program's code leaves to the runtime's EXEC. */
static int runtime_calls(const std::string &text)
{
    rbf_program *p = rbf_program_new();
    rbf_program_load(p, text.data(), text.size());
    rbir_program *ir = nullptr;
    rbc_error     err;
    EXPECT_TRUE(rbc_check(p, &ir, &err));
    std::vector<uint8_t> section = compile_program(ir, p, rbx_options{});
    ExecutableSection    code(section.data(), section.size());
    rbx_image            img;
    EXPECT_TRUE(rbx_image_open(&img, code.p, code.size));
    TestHost h;
    rbi_host host = h.host();
    rbx_host rt   = {};
    char     here;
    rt.stack_limit = reinterpret_cast<uintptr_t>(&here) - (6u << 20);
    rbx_ctx *x     = rbx_new(&img, &host, &rt);
    EXPECT_EQ(rbx_run(x), RBI_END);
    int calls = (int)rbx_calls(x);
    rbx_free(x);
    rbx_image_close(&img);
    rbir_program_free(ir);
    rbf_program_free(p);
    return calls;
}

TEST(CompCode, NumbersArraysAndCallsAreTheCodesOwn)
{
    // A million statements of arithmetic, elements and calls, and only PRINT's three calls of the runtime
    EXPECT_EQ(runtime_calls("DIM v(10) AS LONG\n"
                            "FOR i& = 1 TO 100000\n"
                            "  v(i& MOD 10) = v(i& MOD 10) + i& \\ 3\n"
                            "  x# = x# + SQ(i& / 7)\n"
                            "  IF x# > 1000000 THEN x# = x# / 2 ELSE n% = n% + 1\n"
                            "NEXT\n"
                            "PRINT v(3); x#\n"
                            "FUNCTION SQ# (z#)\n"
                            "  SQ# = z# * z#\n"
                            "END FUNCTION\n"),
              3);
}

TEST(CompCode, IRReadBackFromItsSection)
{
    const std::string text = "TYPE T\n a AS INTEGER\n s AS STRING * 4\nEND TYPE\nDIM r AS T\nDATA 1, \"x\"\n"
                             "READ r.a, q$: PRINT r.a; q$\nSUB S (n): PRINT n: END SUB\n";
    rbf_program      *p    = rbf_program_new();
    rbf_program_load(p, text.data(), text.size());
    rbir_program *ir = nullptr;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err));
    size_t   size = 0;
    uint8_t *data = rbx_ir_save(ir, &size);
    ASSERT_NE(data, nullptr);
    rbir_program *back = rbx_ir_load(data, size);
    ASSERT_NE(back, nullptr);
    std::vector<char> a(1 << 16), b(1 << 16);
    rbir_dump(ir, a.data(), a.size());
    rbir_dump(back, b.data(), b.size());
    EXPECT_STREQ(a.data(), b.data());
    // A damaged one is refused
    EXPECT_EQ(rbx_ir_load(data, size / 2), nullptr);
    free(data);
    rbir_program_free(back);
    rbir_program_free(ir);
    rbf_program_free(p);
}

TEST(CompCode, FasterThanTheInterpreter)
{
    const std::string text = "FOR i& = 1 TO 500000\n  x# = x# + i& * 2\n  IF i& MOD 3 = 0 THEN n& = n& + 1\nNEXT\n"
                             "PRINT x#; n&\n";
    auto              t0   = std::chrono::steady_clock::now();
    std::string       interpreted = run_program(text);
    auto              t1          = std::chrono::steady_clock::now();
    std::string       compiled    = run_compiled(text, rbx_options{});
    auto              t2          = std::chrono::steady_clock::now();
    EXPECT_EQ(compiled, interpreted);
    double ti = std::chrono::duration<double>(t1 - t0).count(), tc = std::chrono::duration<double>(t2 - t1).count();
    RecordProperty("interpreted_ms", (int)(ti * 1000));
    RecordProperty("compiled_ms", (int)(tc * 1000));
    printf("Interpreted in %.3f s, compiled in %.3f s\n", ti, tc);
    EXPECT_LT(tc * 5, ti);
}

/* Ctrl+C or Ctrl+Break while a compiled program reads a line ends it, as Ctrl+Break does anywhere in it. */
TEST(Compiler, BreakInInputEndsTheProgram)
{
    for(const char *text : {"INPUT x\nPRINT \"after\"\n", "LINE INPUT l$\nPRINT \"after\"\n"})
    {
        TestHost h;
        h.keys = {'1', '2', 3};
        EXPECT_EQ(trim_output(run_compiled(text, rbx_options{}, {}, &h)), text[0] == 'I' ? "? 12" : "12") << text;
    }
}
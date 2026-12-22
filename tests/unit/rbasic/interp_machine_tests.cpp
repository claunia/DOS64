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
 * @file interp_machine_tests.cpp
 * @brief The checker's IR and the interpreter's machine as the debugger and the compiler use them: statements,
 *        steps, the hook, STOP, the error's place, and the IR's text.
 */

#include "interp_helpers.h"

#include <gtest/gtest.h>
#include <vector>

/** A checked program and a machine on a buffer console. */
struct Machine
{
    rbf_program  *prog = nullptr;
    rbir_program *ir   = nullptr;
    rbi_machine  *m    = nullptr;
    TestHost      h;
    rbi_host      host;

    explicit Machine(const std::string &text)
    {
        prog = rbf_program_new();
        rbf_program_load(prog, text.data(), text.size());
        rbc_error err;
        EXPECT_TRUE(rbc_check(prog, &ir, &err)) << err.text;
        host = h.host();
        if(ir) m = rbi_new(ir, &host, 0);
    }

    ~Machine()
    {
        rbi_free(m);
        rbir_program_free(ir);
        rbf_program_free(prog);
    }

    /** What the screen shows. */
    std::string text() const { return screen_text(m); }

    /** The line of the statement the machine is at, as listed. */
    std::string line() const
    {
        const rbir_stmt *s = &ir->stmts[rbi_stmt(m)];
        return listed_line(prog, s->proc, s->line);
    }
};

TEST(Machine, RunsStatementByStatement)
{
    Machine    x("FOR i = 1 TO 2\nPRINT i\nNEXT\n");
    int        steps = 0;
    rbi_status st;
    while((st = rbi_run(x.m, 1)) == RBI_STEPS) steps++;
    EXPECT_EQ(st, RBI_END);
    // FOR, then PRINT and NEXT twice: each call runs one, the last one on to the end
    EXPECT_EQ(steps, 4);
    EXPECT_EQ(trim_output(x.text()), " 1\n 2");
}

static bool break_at_print(void *ctx, uint32_t stmt)
{
    auto *calls = static_cast<std::vector<uint32_t> *>(ctx);
    calls->push_back(stmt);
    return calls->size() == 2;
}

TEST(Machine, HookBreaksBeforeAStatementAndRunsOnFromIt)
{
    Machine               x("a = 1\nPRINT a\nPRINT a + 1\n");
    std::vector<uint32_t> calls;
    rbi_set_hook(x.m, break_at_print, &calls);
    EXPECT_EQ(rbi_run(x.m, 0), RBI_BREAK);
    EXPECT_EQ(x.line(), "PRINT a");
    EXPECT_EQ(x.text(), "");
    EXPECT_EQ(rbi_run(x.m, 0), RBI_END);
    // The statement it broke at is not offered to the hook again
    EXPECT_EQ(calls.size(), 3u);
    EXPECT_EQ(trim_output(x.text()), " 1\n 2");
}

TEST(Machine, StopsAndContinues)
{
    Machine x("PRINT 1\nSTOP\nPRINT 2\n");
    EXPECT_EQ(rbi_run(x.m, 0), RBI_STOP);
    EXPECT_EQ(x.line(), "STOP");
    EXPECT_EQ(rbi_run(x.m, 0), RBI_END);
    EXPECT_EQ(trim_output(x.text()), " 1\n 2");
}

TEST(Machine, ErrorKeepsItsStatementAndDepth)
{
    Machine x("CALL s(5)\nSUB s (n)\n    PRINT 1 / (n - 5)\nEND SUB\n");
    EXPECT_EQ(rbi_run(x.m, 0), RBI_ERROR);
    EXPECT_EQ(rbi_error(x.m), RB_ERR_DIVISION_BY_ZERO);
    EXPECT_EQ(x.line(), "PRINT 1 / (n - 5)");
    EXPECT_EQ(rbi_depth(x.m), 1u);
}

TEST(Machine, StatementTableHasLinesColumnsAndErl)
{
    Machine x("10 a = 1: b = 2\nc = 3\n");
    ASSERT_EQ(x.ir->nstmts, 3u);
    EXPECT_EQ(x.ir->stmts[0].line, 0u);
    EXPECT_EQ(x.ir->stmts[1].line, 0u);
    EXPECT_EQ(x.ir->stmts[1].col, 10u);
    EXPECT_EQ(x.ir->stmts[2].erl, 10);
}

TEST(Check, ReportsTheTokenQBasicHighlights)
{
    rbf_program *p = rbf_program_new();
    std::string  t = "x = \"a\" + 1\n";
    rbf_program_load(p, t.data(), t.size());
    rbir_program *ir;
    rbc_error     err;
    ASSERT_FALSE(rbc_check(p, &ir, &err));
    EXPECT_EQ(err.msg, RBC_MSG_TYPE_MISMATCH);
    EXPECT_EQ(err.col, 10u);
    rbf_program_free(p);
}

TEST(Check, ReportsASyntaxErrorWhenRun)
{
    rbf_program *p = rbf_program_new();
    std::string  t = "PRINT 1\nx = (1\n";
    rbf_program_load(p, t.data(), t.size());
    rbir_program *ir;
    rbc_error     err;
    ASSERT_FALSE(rbc_check(p, &ir, &err));
    EXPECT_EQ(err.msg, RBC_MSG_NONE);
    EXPECT_STREQ(err.text, "Expected: )");
    EXPECT_EQ(err.line, 1u);
    rbf_program_free(p);
}

TEST(Check, WritesTheIrAsText)
{
    rbf_program *p = rbf_program_new();
    std::string  t = "x% = 1 + y%\nIF x% THEN PRINT \"a\"; x%\n";
    rbf_program_load(p, t.data(), t.size());
    rbir_program *ir;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err));
    std::string dump(rbir_dump(ir, nullptr, 0), '\0');
    rbir_dump(ir, dump.data(), dump.size() + 1);
    EXPECT_EQ(dump, "global g0 i16 0\n"
                    "global g1 i16 0\n"
                    "proc p0 kind 0 params 0\n"
                    "  slot s0 i16 0\n"
                    "  slot s1 i16 0\n"
                    "  slot s2 str 0\n"
                    "  0: stmt 0\n"
                    "  1: ldk.i16 s0 1\n"
                    "  2: bin.0.i16.i16 s1 s0 g0\n"
                    "  3: mov.i16.i16 g1 s1\n"
                    "  4: stmt 1\n"
                    "  5: jz.i16 g1 @13\n"
                    "  6: stmt 2\n"
                    "  7: ldk.str s2 \"a\"\n"
                    "  8: rt.void print_str - 1\n"
                    "  9: arg.str s2\n"
                    "  10: rt.void print_num - 1\n"
                    "  11: arg.i16 g1\n"
                    "  12: rt.void print_end - 0\n"
                    "  13: end 3\n");
    rbir_program_free(ir);
    rbf_program_free(p);
}

/*
 * Ctrl+Break and Ctrl+C while a line is read, as QBasic 1.1 stops in its IDE: INPUT breaks before its own statement,
 * its variable unchanged, and asks again at the cursor, after what was typed, when the program goes on.
 */
TEST(Machine, BreakInInputStopsAtTheInput)
{
    for(int key : {RBS_KEY_BREAK, 3})
    {
        Machine x("x = 7\nINPUT \"x\"; x\nPRINT \"x=\"; x\n");
        for(char c : std::string("123")) x.h.keys.push_back(c);
        x.h.keys.push_back(key);
        EXPECT_EQ(rbi_run(x.m, 0), RBI_BREAK);
        EXPECT_EQ(x.line(), "INPUT \"x\"; x");
        EXPECT_EQ(trim_output(x.text()), "x? 123");
        x.h.type("5");
        EXPECT_EQ(rbi_run(x.m, 0), RBI_END);
        EXPECT_EQ(trim_output(x.text()), "x? 123x? 5\nx= 5");
    }
}

/* LINE INPUT and RANDOMIZE's question break before the next statement, nothing read (measured). */
TEST(Machine, BreakInLineInputStopsAfterIt)
{
    for(int key : {RBS_KEY_BREAK, 3})
    {
        Machine x("l$ = \"old\"\nLINE INPUT \"l\"; l$\nPRINT \"d[\"; l$; \"]\"\n");
        for(char c : std::string("new")) x.h.keys.push_back(c);
        x.h.keys.push_back(key);
        EXPECT_EQ(rbi_run(x.m, 0), RBI_BREAK);
        EXPECT_EQ(x.line(), "PRINT \"d[\"; l$; \"]\"");
        EXPECT_EQ(rbi_run(x.m, 0), RBI_END);
        EXPECT_EQ(trim_output(x.text()), "lnewd[old]");
    }
    Machine x("RANDOMIZE\nPRINT \"r\"\n");
    x.h.keys = {'1', '2', RBS_KEY_BREAK};
    EXPECT_EQ(rbi_run(x.m, 0), RBI_BREAK);
    EXPECT_EQ(x.line(), "PRINT \"r\"");
    EXPECT_EQ(rbi_run(x.m, 0), RBI_END);
    EXPECT_EQ(trim_output(x.text()), "Random-number seed (-32768 to 32767)? 12r");
}

/* INPUT$ waits on through Ctrl+Break, which never reaches the program's keys. */
TEST(Machine, BreakIsNotAKeyOfInputChars)
{
    Machine x("a$ = INPUT$(1)\nPRINT ASC(a$)\nPRINT INKEY$ = \"\"\n");
    x.h.keys = {RBS_KEY_BREAK, 'z', RBS_KEY_BREAK};
    EXPECT_EQ(rbi_run(x.m, 0), RBI_END);
    EXPECT_EQ(trim_output(x.text()), " 122\n-1");
}
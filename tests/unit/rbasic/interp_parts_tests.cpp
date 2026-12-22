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
 * @file interp_parts_tests.cpp
 * @brief The interpreter joined to the runtime's parts: ON KEY's keys, SLEEP woken by events, ON COM and ON STRIG,
 *        LPRINT, FIELD's variables, Ctrl+Break, and RESUME NEXT's place in the statement table (D326).
 *
 * What a real keyboard, serial port or joystick does over time is played by the test's host: keys typed before the
 * program runs, or while it sleeps.
 */

#include "interp_helpers.h"

#include <gtest/gtest.h>

/** Runs a program on a host the test prepared, and returns what its screen shows. */
static std::string run_on(TestHost &h, const std::string &text) { return trim_output(run_program(text, {}, &h)); }

TEST(Events, OnKeyTakesItsKeysBeforeInkey)
{
    TestHost h;
    // F1 and A are trapped; B, Shift+A, Ctrl+A and Alt+A come to INKEY$, as QBasic gave them
    h.on_sleep = [](TestHost &t)
    {
        if(t.sleeps.size() == 1)
            for(int k : {RBS_KEY_F1, (int)'a', (int)'b', (int)'A', 1, RBS_KEY_EXT | 30}) t.keys.push_back(k);
    };
    std::string out = run_on(h, "KEY 15, CHR$(0) + CHR$(30)\n"
                                "ON KEY(15) GOSUB k15\n"
                                "ON KEY(1) GOSUB f1\n"
                                "KEY(15) ON: KEY(1) ON\n"
                                "SLEEP 1\n"
                                "FOR i = 1 TO 50\n"
                                "k$ = INKEY$: IF k$ <> \"\" THEN PRINT \"inkey\"; ASC(k$); LEN(k$)\n"
                                "NEXT\n"
                                "END\n"
                                "k15: PRINT \"k15\": RETURN\n"
                                "f1: PRINT \"f1\": RETURN\n");
    // F1's handler is taken first, and A's, another trap's, at its first statement
    EXPECT_EQ(out, "k15\nf1\ninkey 98  1\ninkey 65  1\ninkey 1  1\ninkey 0  2");
}

TEST(Events, KeyStopHoldsTheEventUntilOn)
{
    TestHost h;
    h.keys.push_back(RBS_KEY_F1);
    std::string out = run_on(h, "ON KEY(1) GOSUB f1\n"
                                "KEY(1) STOP\n"
                                "FOR i = 1 TO 10: NEXT\n"
                                "PRINT \"stop\"\n"
                                "KEY(1) ON\n"
                                "PRINT \"on\"\n"
                                "KEY(1) OFF\n"
                                "END\n"
                                "f1: PRINT \"f1\": RETURN\n");
    EXPECT_EQ(out, "stop\nf1\non");
}

TEST(Events, SleepIsWokenByATrappedKey)
{
    TestHost h;
    h.on_sleep = [](TestHost &t)
    {
        if(t.sleeps.size() == 3) t.keys.push_back(RBS_KEY_F1);
    };
    std::string out = run_on(h, "ON KEY(1) GOSUB f1: KEY(1) ON\n"
                                "SLEEP 100\n"
                                "PRINT \"woke\"\n"
                                "END\n"
                                "f1: PRINT \"f1\": RETURN\n");
    EXPECT_EQ(out, "f1\nwoke");
    EXPECT_EQ(h.sleeps.size(), 3u);
}

TEST(Events, SleepIsWokenByAKeyNotTrapped)
{
    TestHost h;
    h.on_sleep = [](TestHost &t)
    {
        if(t.sleeps.size() == 2) t.keys.push_back('x');
    };
    std::string out = run_on(h, "ON KEY(1) GOSUB f1: KEY(1) ON\n"
                                "SLEEP 100\n"
                                "PRINT \"woke \"; INKEY$\n"
                                "END\n"
                                "f1: PRINT \"f1\": RETURN\n");
    EXPECT_EQ(out, "woke x");
}

TEST(Events, OnComComesWithBytesThatArrive)
{
    TestHost h;
    h.on_sleep      = [](TestHost &t) { t.files->com_in.push_back('z'); };
    std::string out = run_on(h, "OPEN \"COM1:9600,N,8,1\" FOR RANDOM AS #1\n"
                                "ON COM(1) GOSUB c\n"
                                "COM(1) ON\n"
                                "SLEEP 1\n"
                                "PRINT \"after\"\n"
                                "END\n"
                                "c: PRINT \"com\"; LOC(1): RETURN\n");
    EXPECT_EQ(out, "com 1\nafter");
}

TEST(Events, OnStrigAndOnPenComeFromTheHost)
{
    TestHost h;
    h.device_events = {
        {RBI_DEVICE_STRIG, 2},
        {  RBI_DEVICE_PEN, 0}
    };
    std::string out = run_on(h, "ON STRIG(2) GOSUB s: STRIG(2) ON\n"
                                "ON PEN GOSUB p: PEN ON\n"
                                "PRINT \"x\"\n"
                                "PRINT \"y\"\n"
                                "END\n"
                                "s: PRINT \"strig\": RETURN\n"
                                "p: PRINT \"pen\": RETURN\n");
    EXPECT_EQ(out, "strig\npen\nx\ny");
}

TEST(Events, AnEventInASubRunsTheModulesHandlerAndComesBack)
{
    TestHost h;
    h.keys.push_back(RBS_KEY_F1 + 1);
    std::string out = run_on(h, "DECLARE SUB s ()\n"
                                "ON KEY(2) GOSUB f2: KEY(2) ON\n"
                                "CALL s\n"
                                "END\n"
                                "f2: PRINT \"f2\"; x: RETURN\n"
                                "SUB s\n"
                                "x = 5\n"
                                "PRINT \"in s\"; x\n"
                                "END SUB\n");
    EXPECT_EQ(out, "f2 0\nin s 5");
}

TEST(Parts, LprintFormatsItsItemsForThePrinter)
{
    TestHost    h;
    std::string out = run_on(h, "LPRINT \"a\"; 1, \"b\"; TAB(20); \"c\"\n"
                                "LPRINT USING \"##.#\"; 1.25\n"
                                "LPRINT \"x\";\n"
                                "PRINT LPOS(0)\n");
    EXPECT_EQ(h.files->printer, "a 1           b    c\r\n 1.3\r\nx");
    EXPECT_EQ(out, " 2");
}

TEST(Parts, FieldVariablesOfASubAreForgottenWhenItReturns)
{
    TestHost    h;
    std::string out = run_on(h, "DECLARE SUB s ()\n"
                                "OPEN \"F.DAT\" FOR RANDOM AS #1 LEN = 8\n"
                                "CALL s\n"
                                "PUT #1, 1\n"
                                "CLOSE #1\n"
                                "OPEN \"F.DAT\" FOR BINARY AS #1\n"
                                "a$ = SPACE$(8): GET #1, 1, a$: PRINT \"[\"; a$; \"]\"\n"
                                "SUB s\n"
                                "FIELD #1, 8 AS f$\n"
                                "LSET f$ = \"x\"\n"
                                "END SUB\n");
    EXPECT_EQ(out, "[x       ]");
}

TEST(Parts, FilesListsTheDirectoryOnTheScreen)
{
    TestHost h;
    h.files->write_file("A.TXT", "abc");
    std::string out = run_on(h, "FILES \"*.TXT\"\n");
    EXPECT_NE(out.find("A       .TXT"), std::string::npos) << out;
    EXPECT_NE(out.find("Bytes free"), std::string::npos) << out;
}

TEST(Parts, ScreenStatementsChangeTheConsole)
{
    TestHost    h;
    std::string out = run_on(h, "SCREEN 13\n"
                                "PSET (5, 5), 9\n"
                                "c = POINT(5, 5)\n"
                                "SCREEN 0\n"
                                "PRINT c; CSRLIN\n");
    EXPECT_EQ(out, " 9  1");
}

static bool never(void *, uint32_t) { return false; }

TEST(Machine, BreakStopsAtTheNextStatement)
{
    TestHost     h;
    rbf_program *p = rbf_program_new();
    std::string  t = "PRINT 1\nPRINT 2\n";
    rbf_program_load(p, t.data(), t.size());
    rbir_program *ir;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err));
    rbi_host     host = h.host();
    rbi_machine *m    = rbi_new(ir, &host, 0);
    rbi_set_hook(m, never, nullptr);
    EXPECT_EQ(rbi_run(m, 1), RBI_STEPS);
    rbi_break(m);
    EXPECT_EQ(rbi_run(m, 0), RBI_BREAK);
    EXPECT_EQ(trim_output(screen_text(m)), " 1");
    EXPECT_EQ(rbi_run(m, 0), RBI_END);
    EXPECT_EQ(trim_output(screen_text(m)), " 1\n 2");
    EXPECT_FALSE(rbi_system(m));
    rbi_free(m);
    rbir_program_free(ir);
    rbf_program_free(p);
}

TEST(Check, ResumeNextGoesOnAfterTheStatement)
{
    rbf_program *p = rbf_program_new();
    std::string  t = "IF a THEN b = 1 ELSE c = 2\nSELECT CASE a\nCASE 1\nEND SELECT\nd = 3\n";
    rbf_program_load(p, t.data(), t.size());
    rbir_program *ir;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err));
    const rbir_proc *main = ir->procs[0];
    // The IF's condition goes on with THEN's statement, its jump left behind
    EXPECT_EQ(main->code[ir->stmts[0].next - 1].op, RBIR_JZ);
    EXPECT_EQ(main->code[ir->stmts[0].next].op, RBIR_STMT);
    // SELECT's expression goes past END SELECT: to the next statement's mark
    const rbir_stmt *last = &ir->stmts[ir->nstmts - 1];
    EXPECT_EQ(ir->stmts[3].next, last->insn);
    rbir_program_free(ir);
    rbf_program_free(p);
}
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
 * @file edit_cont_tests.cpp
 * @brief Edit and continue: the edits a stopped program goes on after, and those it must start again for, as QBasic
 *        1.1 did on the programs measured (D340).
 */

#include <gtest/gtest.h>

#include <string>

#include "interp_helpers.h"

extern "C"
{
#include "edit/cont.h"
#include "edit/edit.h"
}

namespace
{
/** A program run to a STOP, edited, and moved to the program checked again. */
struct Stopped
{
    TestHost      h;
    rbi_host      host;
    rbf_program  *prog = nullptr;
    rbir_program *ir   = nullptr;
    rbi_machine  *m    = nullptr;
    rbe_snapshot  snap = {};

    explicit Stopped(const char *text)
    {
        prog = rbf_program_new();
        rbf_program_load(prog, text, strlen(text));
        rbc_error err;
        EXPECT_TRUE(rbc_check(prog, &ir, &err)) << err.text;
        EXPECT_TRUE(rbe_snapshot_take(&snap, prog));
        host = h.host();
        m    = rbi_new(ir, &host, 0);
    }

    ~Stopped()
    {
        rbi_free(m);
        rbir_program_free(ir);
        rbf_program_free(prog);
        rbe_snapshot_free(&snap);
    }

    void replace(uint32_t proc, uint32_t line, const char *text)
    { ASSERT_NE(rbf_program_replace_line(prog, prog->procs[proc], line, text, strlen(text)), nullptr); }

    void insert(uint32_t proc, uint32_t line, const char *text)
    { ASSERT_NE(rbf_program_insert_line(prog, prog->procs[proc], line, text, strlen(text)), nullptr); }

    void remove(uint32_t proc, uint32_t line) { rbf_program_delete_line(prog->procs[proc], line); }

    /** Checks the edited program and plans: OK, RESTART, or -1 when the machine cannot follow the plan. */
    int keep()
    {
        rbir_program *next = nullptr;
        rbc_error     err;
        EXPECT_TRUE(rbc_check(prog, &next, &err)) << err.text;
        if(!next) return RBE_CONT_NO_MEMORY;
        rbe_plan        plan;
        rbe_cont_status st = rbe_cont_plan(&plan, &snap, ir, prog, next);
        if(st != RBE_CONT_OK)
        {
            rbir_program_free(next);
            return st;
        }
        int r = rbi_remap_program(m, next, &plan.remap);
        rbe_plan_free(&plan);
        if(r != RB_OK)
        {
            rbir_program_free(next);
            return r;
        }
        rbir_program_free(ir);
        ir = next;
        EXPECT_TRUE(rbe_snapshot_take(&snap, prog));
        return RBE_CONT_OK;
    }

    std::string out() const { return trim_output(screen_text(m)); }
};

/** M.BAS of the measures. */
const char *const kLoop = "x = 5\n"
                          "FOR i = 1 TO 2\n"
                          "PRINT \"A\"; i; x\n"
                          "STOP\n"
                          "PRINT \"B\"; i; x\n"
                          "NEXT i\n"
                          "PRINT \"END\"; x\n"
                          "DATA 1,2,3\n";

/** SS.BAS: stopped in a SUB called from a GOSUB's routine. */
const char *const kGosub = "DECLARE SUB S (a%)\n"
                           "x = 5\n"
                           "GOSUB G\n"
                           "PRINT \"after\"; x\n"
                           "END\n"
                           "G:\n"
                           "CALL S(3)\n"
                           "PRINT \"back\"; x\n"
                           "RETURN\n"
                           "\n"
                           "SUB S (a%)\n"
                           "b = a% * 2\n"
                           "STOP\n"
                           "PRINT \"in S\"; a%; b\n"
                           "END SUB\n";

/** MS.BAS: stopped in the module of a program with a SUB. */
const char *const kModule = "DECLARE SUB S (a%)\n"
                            "x = 5\n"
                            "CALL S(1)\n"
                            "STOP\n"
                            "PRINT \"B\"; x\n"
                            "CALL S(2)\n"
                            "END\n"
                            "\n"
                            "SUB S (a%)\n"
                            "b = a% * 2\n"
                            "PRINT \"S\"; a%; b\n"
                            "END SUB\n";
}  // namespace

TEST(EditCont, AnExpressionChangedGoesOn)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.replace(0, 4, "PRINT \"B\"; i; x * 2");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), "A 1  5\nB 1  10\nA 2  5\nB 2  10\nEND 5") << "as QBasic 1.1 went on";
}

TEST(EditCont, LinesPutBeforeAndAfterGoOn)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.insert(0, 3, "PRINT \"M\"; i");
    s.insert(0, 5, "z = 3: PRINT \"Z\"; z; x");
    ASSERT_EQ(s.keep(), RBE_CONT_OK) << "a new variable too";
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    EXPECT_EQ(s.out(), "A 1  5\nZ 3  5\nB 1  5\nA 2  5\nM 2");
}

TEST(EditCont, TheCurrentStatementTakenAwayGoesOnAfterIt)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.remove(0, 3);
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), "A 1  5\nB 1  5\nA 2  5\nB 2  5\nEND 5");
}

TEST(EditCont, TheCurrentLineChangedGoesOnFromItsStart)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.replace(0, 3, "PRINT \"N\"; i: STOP");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    EXPECT_EQ(s.out(), "A 1  5\nN 1") << "QBasic ran the line put in the STOP's place";
}

TEST(EditCont, AForLoopKeepsTheLimitItHad)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.replace(0, 1, "FOR i = 1 TO 3");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), "A 1  5\nB 1  5\nA 2  5\nB 2  5\nEND 5") << "QBasic 1.1 still stopped at 2";
}

TEST(EditCont, NextChangedGoesOn)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.replace(0, 5, "NEXT");
    EXPECT_EQ(s.keep(), RBE_CONT_OK);
}

TEST(EditCont, DeclarationsAskForARestart)
{
    struct Edit
    {
        const char *what;
        int         line;  ///< Replaced, or -1 - n: put in before line n
        const char *text;
    } edits[] = {
        {        "DATA changed",      7,           "DATA 1,2,3,4"},
        {        "CONST put in", -1 - 4,            "CONST c = 3"},
        {       "DEF FN put in", -1 - 4,    "DEF FNf (q) = q * 2"},
        {       "DEFINT put in", -1 - 0,             "DEFINT A-Z"},
        {       "DIM AS put in", -1 - 4,       "DIM y AS INTEGER"},
        {"DIM AS STRING put in", -1 - 4, "DIM r(3) AS STRING * 4"},
    };

    for(const Edit &e : edits)
    {
        Stopped s(kLoop);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        if(e.line >= 0)
            s.replace(0, (uint32_t)e.line, e.text);
        else
            s.insert(0, (uint32_t)(-1 - e.line), e.text);
        EXPECT_EQ(s.keep(), RBE_CONT_RESTART) << e.what;
    }
}

TEST(EditCont, ADimChangedOrTakenAwayAsksButOnePutInDoesNot)
{
    const char *const text = "DIM a(10)\na(1) = 7\nx = 5\nSTOP\nPRINT a(1); x; UBOUND(a)\n";
    {
        Stopped s(text);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        s.replace(0, 0, "DIM a(20)");
        EXPECT_EQ(s.keep(), RBE_CONT_RESTART);
    }
    {
        Stopped s(text);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        s.insert(0, 4, "DIM b(5)");
        s.insert(0, 5, "s$ = \"hi\"");
        ASSERT_EQ(s.keep(), RBE_CONT_OK) << "a DIM put in without AS, and a new string";
        ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
        EXPECT_EQ(s.out(), " 7  5  10");
    }
    {
        Stopped s("DIM a(10)\nDIM b(5)\nSTOP\n");
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        s.remove(0, 1);
        EXPECT_EQ(s.keep(), RBE_CONT_RESTART) << "a DIM taken away";
    }
}

TEST(EditCont, LabelsGoOn)
{
    Stopped s(kLoop);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.insert(0, 4, "here:");
    EXPECT_EQ(s.keep(), RBE_CONT_OK);
    s.remove(0, 4);
    EXPECT_EQ(s.keep(), RBE_CONT_OK);
}

TEST(EditCont, InTheStoppedSubAndOnTheWayBack)
{
    Stopped s(kGosub);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    // In the SUB that runs: an expression and a new variable; on the way back: the GOSUB routine's next line
    s.replace(1, 3, "c = 7: PRINT c: PRINT \"in S\"; a%; b * 10");
    s.insert(1, 2, "STATIC k");
    s.insert(1, 3, "SHARED x");
    s.replace(0, 7, "PRINT \"back\"; x + 1");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), " 7\nin S 3  60\nback 6\nafter 5") << "as QBasic 1.1 printed";
}

TEST(EditCont, TheLinesTheProgramComesBackToAskForARestart)
{
    {
        Stopped s(kGosub);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        s.replace(0, 6, "CALL S(3): PRINT \"R\"");
        EXPECT_EQ(s.keep(), -1) << "the CALL being run";
        ASSERT_EQ(rbi_run(s.m, 0), RBI_END) << "the machine is as it was";
        EXPECT_EQ(s.out(), "in S 3  6\nback 5\nafter 5");
    }
    {
        Stopped s(kGosub);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        s.replace(0, 2, "GOSUB G: PRINT \"R\"");
        EXPECT_EQ(s.keep(), -1) << "the GOSUB being run";
    }
}

TEST(EditCont, SubsChangedOrMadeAskForARestart)
{
    {
        Stopped s(kModule);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        s.replace(1, 0, "SUB S (a%, q%)");
        s.replace(0, 0, "DECLARE SUB S (a%, q%)");
        s.replace(0, 2, "CALL S(1, 0)");
        s.replace(0, 5, "CALL S(2, 0)");
        EXPECT_EQ(s.keep(), RBE_CONT_RESTART) << "its parameters";
    }
    {
        Stopped s(kModule);
        ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
        rbf_proc *t = rbf_program_add_proc(s.prog, RBF_KW_SUB, s.prog->procs[1]->name + 1000);
        ASSERT_NE(t, nullptr);
        EXPECT_EQ(s.keep(), RBE_CONT_RESTART) << "a new SUB";
    }
}

TEST(EditCont, ANewModuleVariableBesideSubsGoesOn)
{
    Stopped s(kModule);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.replace(0, 4, "y = 1: PRINT \"B\"; x");
    s.replace(1, 1, "c = 1: b = a% * 3");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), "S 1  2\nB 5\nS 2  6");
}

TEST(EditCont, StringsArraysAndReferencesMoveWithTheirVariables)
{
    Stopped s("DECLARE SUB S (n%, t$)\n"
              "DIM a(3)\n"
              "a(2) = 9: w$ = \"word\": n% = 4\n"
              "CALL S(n%, w$)\n"
              "PRINT n%; w$; a(2)\n"
              "\n"
              "SUB S (n%, t$)\n"
              "STOP\n"
              "n% = n% + 1: t$ = t$ + \"s\"\n"
              "END SUB\n");
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    // New variables first in the module and in the SUB move every slot after them.
    s.replace(0, 2, "q = 1: a(2) = 9: w$ = \"word\": n% = 4");
    s.replace(1, 2, "r$ = \"x\": n% = n% + 1: t$ = t$ + \"s\"");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), " 5 words 9");
}

TEST(EditCont, AFunctionsResultGoesWhereItWentAfterSlotsMoved)
{
    Stopped s("DECLARE FUNCTION F% (n%)\n"
              "y% = F%(2) + 1\n"
              "PRINT y%\n"
              "\n"
              "FUNCTION F% (n%)\n"
              "STOP\n"
              "F% = n% * 10\n"
              "END FUNCTION\n");
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    s.insert(0, 1, "a = 1: b$ = \"x\"");
    s.replace(1, 2, "k = 3: F% = n% * 10 + k");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), " 24");
}

TEST(EditCont, GosubsAndOnErrorFollowTheirLines)
{
    Stopped s("ON ERROR GOTO h\n"
              "GOSUB g\n"
              "PRINT \"back\"\n"
              "ERROR 5\n"
              "PRINT \"next\"\n"
              "END\n"
              "g:\n"
              "STOP\n"
              "RETURN\n"
              "h:\n"
              "PRINT \"err\"; ERR\n"
              "RESUME NEXT\n");
    ASSERT_EQ(rbi_run(s.m, 0), RBI_STOP);
    // Lines put before the GOSUB, the routine and the handler move their code
    s.insert(0, 0, "PRINT \"one\"");
    s.insert(0, 7, "PRINT \"two\"");
    s.insert(0, 12, "PRINT \"three\"");
    ASSERT_EQ(s.keep(), RBE_CONT_OK);
    ASSERT_EQ(rbi_run(s.m, 0), RBI_END);
    EXPECT_EQ(s.out(), "back\nthree\nerr 5\nnext");
}
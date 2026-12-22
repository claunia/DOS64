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
 * @file edit_debug_tests.cpp
 * @brief The debugger: Step, Procedure Step, breakpoints, Set Next Statement and the Immediate window in a stopped
 *        program, on the program QBasic 1.1 was measured with (D336).
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "interp_helpers.h"

extern "C"
{
#include "edit/debug.h"
}

namespace
{
/** QBasic 1.1 was stepped through this program (T2.BAS). */
const char *const kProgram = "DECLARE SUB Hello (n%)\n"
                             "CLS\n"
                             "FOR i% = 1 TO 3\n"
                             "  PRINT \"Line\"; i%\n"
                             "  CALL Hello(i%)\n"
                             "NEXT i%\n"
                             "x = 5\n"
                             "PRINT x\n"
                             "END\n"
                             "\n"
                             "SUB Hello (n%)\n"
                             "  PRINT \"Hello\"; n%\n"
                             "  y = n% * 2\n"
                             "  PRINT y\n"
                             "END SUB\n";

/** A program loaded, checked and on a machine, with the debugger's hook. */
struct Debugged
{
    TestHost      h;
    rbi_host      host;
    rbf_program  *prog = nullptr;
    rbir_program *ir   = nullptr;
    rbi_machine  *m    = nullptr;
    rbe_debug     d;

    explicit Debugged(const char *text)
    {
        rbe_debug_init(&d);
        prog = rbf_program_new();
        rbf_program_load(prog, text, strlen(text));
        rbc_error err;
        EXPECT_TRUE(rbc_check(prog, &ir, &err)) << err.text;
        host = h.host();
        m    = rbi_new(ir, &host, 0);
        rbi_set_hook(m, hook, this);
    }

    ~Debugged()
    {
        rbi_free(m);
        rbir_program_free(ir);
        rbf_program_free(prog);
        rbe_debug_free(&d);
    }

    static bool hook(void *ctx, uint32_t stmt)
    {
        auto *self = static_cast<Debugged *>(ctx);
        return rbe_debug_stop(&self->d, rbe_debug_line(self->prog, self->ir, stmt), rbi_depth(self->m));
    }

    const rbf_line *line(uint32_t proc, uint32_t l) const { return prog->procs[proc]->lines[l]; }

    /** Where the machine stopped: "proc:line" of the program. */
    std::string at() const
    {
        const rbir_stmt *s = &ir->stmts[rbi_stmt(m)];
        return std::to_string(s->proc) + ":" + std::to_string(s->line);
    }

    rbi_status go(rbe_run_mode mode)
    {
        rbe_debug_go(&d, mode, rbe_debug_line(prog, ir, rbi_stmt(m)), rbi_depth(m));
        return rbi_run(m, 0);
    }

    /** The Immediate window's line in the stopped program. */
    rbi_status immediate(const std::string &text)
    {
        const rbir_stmt *s     = &ir->stmts[rbi_stmt(m)];
        rbir_program    *p     = nullptr;
        uint32_t         first = 0, last = 0;
        rbc_error        err;
        rbe_imm_status   st =
            rbe_debug_immediate(prog, ir, s->proc, s->irproc, text.data(), text.size(), &p, &first, &last, &err);
        EXPECT_EQ(st, RBE_IMM_OK) << text;
        if(st != RBE_IMM_OK) return RBI_ERROR;
        rbi_status r = rbi_immediate(m, p, first, last);
        rbir_program_free(p);
        return r;
    }
};

/** Steps once at a time, giving where each step stopped. */
std::vector<std::string> steps(Debugged &g, rbe_run_mode mode, int n)
{
    std::vector<std::string> out;
    for(int i = 0; i < n && g.go(mode) == RBI_BREAK; i++) out.push_back(g.at());
    return out;
}
}  // namespace

TEST(EditDebug, StepGoesIntoProcedures)
{
    Debugged g(kProgram);
    rbe_debug_go(&g.d, RBE_STEP, nullptr, 0);
    ASSERT_EQ(rbi_run(g.m, 0), RBI_BREAK);
    EXPECT_EQ(g.at(), "0:1") << "before CLS, as QBasic's first F8";
    // As QBasic 1.1 stepped: FOR, PRINT, CALL, the SUB's PRINT, its assignment, its PRINT, END SUB.
    std::vector<std::string> want = {"0:2", "0:3", "0:4", "1:1", "1:2", "1:3", "1:4"};
    EXPECT_EQ(steps(g, RBE_STEP, 7), want);
    EXPECT_EQ(steps(g, RBE_STEP, 1), std::vector<std::string>{"0:5"}) << "NEXT, back in the module";
}

TEST(EditDebug, ProcedureStepRunsCallsWhole)
{
    Debugged g(kProgram);
    rbe_debug_go(&g.d, RBE_STEP, nullptr, 0);
    rbi_run(g.m, 0);
    std::vector<std::string> want = {"0:2", "0:3", "0:4", "0:5", "0:3"};
    EXPECT_EQ(steps(g, RBE_PROCEDURE_STEP, 5), want);
    EXPECT_EQ(screen_text(g.m), "Line 1\nHello 1\n 2") << "stopped before the second PRINT";
}

TEST(EditDebug, BreakpointsStopARunningProgram)
{
    Debugged g(kProgram);
    EXPECT_TRUE(rbe_debug_toggle(&g.d, g.line(1, 3)));
    EXPECT_TRUE(rbe_debug_has(&g.d, g.line(1, 3)));
    rbe_debug_go(&g.d, RBE_GO, nullptr, 0);
    ASSERT_EQ(rbi_run(g.m, 0), RBI_BREAK);
    EXPECT_EQ(g.at(), "1:3");
    EXPECT_EQ(screen_text(g.m), "Line 1\nHello 1");
    ASSERT_EQ(g.go(RBE_GO), RBI_BREAK) << "Continue: the same breakpoint, at the next call";
    EXPECT_EQ(g.at(), "1:3");
    EXPECT_FALSE(rbe_debug_toggle(&g.d, g.line(1, 3))) << "F9 again clears it";
    EXPECT_EQ(g.go(RBE_GO), RBI_END);

    rbe_debug_toggle(&g.d, g.line(0, 6));
    rbe_debug_toggle(&g.d, g.line(0, 7));
    rbe_debug_clear(&g.d);
    EXPECT_FALSE(rbe_debug_has(&g.d, g.line(0, 6)));
}

TEST(EditDebug, ABreakpointOnALineOfALoopStopsOnceAPass)
{
    Debugged g("FOR i = 1 TO 3: PRINT i: NEXT\nFOR j = 1 TO 2\n  PRINT j: PRINT -j\nNEXT\n");
    rbe_debug_toggle(&g.d, g.line(0, 0));
    rbe_debug_toggle(&g.d, g.line(0, 2));
    rbe_debug_go(&g.d, RBE_GO, nullptr, 0);
    ASSERT_EQ(rbi_run(g.m, 0), RBI_BREAK);
    EXPECT_EQ(g.at(), "0:0");
    ASSERT_EQ(g.go(RBE_GO), RBI_BREAK) << "the loop within one line runs on";
    EXPECT_EQ(g.at(), "0:2");
    ASSERT_EQ(g.go(RBE_GO), RBI_BREAK) << "once each time the line is come to";
    EXPECT_EQ(g.at(), "0:2");
    EXPECT_EQ(g.go(RBE_GO), RBI_END);
}

TEST(EditDebug, PruneForgetsLinesGone)
{
    Debugged g(kProgram);
    rbe_debug_toggle(&g.d, g.line(0, 6));
    rbf_program_delete_line(g.prog->procs[0], 6);
    rbe_debug_prune(&g.d, g.prog);
    EXPECT_EQ(g.d.count, 0u);
}

TEST(EditDebug, SetNextStatement)
{
    Debugged g(kProgram);
    rbe_debug_go(&g.d, RBE_STEP, nullptr, 0);
    rbi_run(g.m, 0);
    // To "x = 5", past the loop, as QBasic's Set Next Statement on it.
    uint32_t target = UINT32_MAX;
    for(uint32_t i = 0; i < g.ir->nstmts; i++)
        if(g.ir->stmts[i].proc == 0 && g.ir->stmts[i].line == 6) target = i;
    ASSERT_NE(target, UINT32_MAX);
    ASSERT_TRUE(rbi_set_stmt(g.m, target));
    EXPECT_EQ(g.at(), "0:6");
    EXPECT_EQ(steps(g, RBE_STEP, 1), std::vector<std::string>{"0:7"});
    uint32_t in_sub = 0;
    for(uint32_t i = 0; i < g.ir->nstmts; i++)
        if(g.ir->stmts[i].proc == 1) in_sub = i;
    EXPECT_FALSE(rbi_set_stmt(g.m, in_sub)) << "not in another procedure";
    EXPECT_EQ(g.go(RBE_GO), RBI_END);
    EXPECT_EQ(screen_text(g.m), " 5");
}

TEST(EditDebug, TheImmediateWindowInTheModule)
{
    Debugged g(kProgram);
    rbe_debug_toggle(&g.d, g.line(0, 5));
    rbe_debug_go(&g.d, RBE_GO, nullptr, 0);
    ASSERT_EQ(rbi_run(g.m, 0), RBI_BREAK);
    EXPECT_EQ(g.at(), "0:5");
    // Measured on QBasic 1.1 at NEXT after the first pass: i% is 1, x is 0.
    EXPECT_EQ(g.immediate("PRINT i%; x"), RBI_BREAK);
    EXPECT_EQ(screen_text(g.m), "Line 1\nHello 1\n 2\n 1  0");
    // A variable changed there is the program's: the loop goes on from 3.
    EXPECT_EQ(g.immediate("i% = 2"), RBI_BREAK);
    EXPECT_EQ(g.at(), "0:5") << "the program is where it stopped";
    rbe_debug_clear(&g.d);
    EXPECT_EQ(g.go(RBE_GO), RBI_END);
    EXPECT_EQ(screen_text(g.m), "Line 1\nHello 1\n 2\n 1  0\nLine 3\nHello 3\n 6\n 5");
}

TEST(EditDebug, TheImmediateWindowInAProcedure)
{
    Debugged g(kProgram);
    rbe_debug_toggle(&g.d, g.line(1, 1));
    rbe_debug_go(&g.d, RBE_GO, nullptr, 0);
    ASSERT_EQ(rbi_run(g.m, 0), RBI_BREAK);
    EXPECT_EQ(g.at(), "1:1");
    // The procedure's own variables: n% the argument, x and i% its own, as QBasic 1.1 showed them.
    EXPECT_EQ(g.immediate("n% = 9: y = 7"), RBI_BREAK);
    EXPECT_EQ(g.immediate("PRINT n%; y; x; i%"), RBI_BREAK);
    EXPECT_EQ(screen_text(g.m), "Line 1\n 9  7  0  0");
    rbe_debug_clear(&g.d);
    EXPECT_EQ(g.go(RBE_GO), RBI_END);
    // n% is i% by reference: the loop's counter became 9, and the loop ended.
    EXPECT_EQ(screen_text(g.m), "Line 1\n 9  7  0  0\nHello 9\n 18\n 5");
}

TEST(EditDebug, TheImmediateWindowsErrorsLeaveTheProgramStopped)
{
    Debugged g(kProgram);
    rbe_debug_toggle(&g.d, g.line(0, 6));
    rbe_debug_go(&g.d, RBE_GO, nullptr, 0);
    ASSERT_EQ(rbi_run(g.m, 0), RBI_BREAK);
    EXPECT_EQ(g.immediate("PRINT 1 / 0"), RBI_ERROR);
    EXPECT_EQ(rbi_error(g.m), 11);
    EXPECT_EQ(g.immediate("a$ = \"abc\" + STR$(i%): PRINT a$; LEN(a$)"), RBI_BREAK);
    EXPECT_EQ(g.immediate("CALL Hello(4)"), RBI_BREAK) << "a call runs whole";
    rbe_debug_clear(&g.d);
    EXPECT_EQ(g.go(RBE_GO), RBI_END);
    std::string out = screen_text(g.m);
    EXPECT_NE(out.find("abc 4 5"), std::string::npos) << out;
    EXPECT_NE(out.find("Hello 4\n 8\n 5"), std::string::npos) << out;

    uint32_t       lines = g.prog->procs[0]->nlines;
    rbir_program  *p     = nullptr;
    uint32_t       first, last;
    rbc_error      err;
    rbe_imm_status st = rbe_debug_immediate(g.prog, g.ir, 0, 0, "PRINT (", 7, &p, &first, &last, &err);
    EXPECT_EQ(st, RBE_IMM_ERROR);
    EXPECT_EQ(rbe_debug_immediate(g.prog, g.ir, 0, 0, "' a remark", 10, &p, &first, &last, &err), RBE_IMM_EMPTY);
    EXPECT_EQ(g.prog->procs[0]->nlines, lines) << "the program is given back as it was";
}
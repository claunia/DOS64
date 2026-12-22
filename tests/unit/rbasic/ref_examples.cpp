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
 * @file ref_examples.cpp
 * @brief The language reference made from its source, and every example of it run in RBASIC (D333).
 *
 * The generator must accept the topics (every keyword has one, every link and error is right, the manual's AsciiDoc
 * is current), and each example must load, check and run in the interpreter without an error, its screen at the end
 * what its .output says, so that the help and the manual never show a program that does not work. RBREF_ONLY, when
 * set, runs only the examples whose names start with it.
 */

#include <gtest/gtest.h>

#include "interp_helpers.h"
#include "ref_helpers.h"

using rbref_test::generated;
using rbref_test::read_file;
using rbref_test::fs::path;

TEST(RefSource, Generates)
{
    const auto &g = generated();
    EXPECT_EQ(g.status, 0) << g.messages;
}

namespace
{
/** Runs a program as RBASIC would, with a host in memory: its screen, then the error or the stop it ended with. */
std::string run_example(const std::string &text, const std::string &input)
{
    rbf_program *p = rbf_program_new();
    rbf_program_load(p, text.data(), text.size());
    rbir_program *ir = nullptr;
    rbc_error     err;
    std::string   out;
    if(!rbc_check(p, &ir, &err))
    {
        out = std::string("ERROR: ") + err.text + "\nAT: " + listed_line(p, err.proc, err.line) + "\n";
        rbf_program_free(p);
        return out;
    }
    TestHost    h;
    std::string line;
    for(char c : input)
        if(c == '\n')
        {
            h.type(line);
            line.clear();
        }
        else
            line += c;
    rbi_host     host = h.host();
    rbi_machine *m    = rbi_new(ir, &host, 0);
    rbi_status   st   = rbi_run(m, 20000000);
    out               = screen_text(m);
    if(st == RBI_ERROR)
    {
        const rbir_stmt *s = &rbi_program(m)->stmts[rbi_stmt(m)];
        out += std::string("\nERROR: ") + rbi_error_text(rbi_error(m)) +
               "\nAT: " + listed_line(h.source_of(rbi_program(m), p), s->proc, s->line);
    }
    if(st == RBI_STEPS) out += "\nTIMEOUT";
    if(st == RBI_STOP) out += "\nSTOP";
    rbi_free(m);
    rbir_program_free(ir);
    rbf_program_free(p);
    return out;
}
}  // namespace

TEST(RefExamples, EveryExampleRuns)
{
    const auto &g = generated();
    ASSERT_EQ(g.status, 0) << g.messages;
    std::istringstream list(read_file(g.examples() / "EXAMPLES.LST"));
    const char        *only = std::getenv("RBREF_ONLY");
    std::string        entry;
    int                ran = 0;
    while(std::getline(list, entry))
    {
        std::string name  = entry.substr(0, entry.find(' '));
        std::string where = entry.substr(entry.find(' ') + 1);
        if(only && name.rfind(only, 0) != 0) continue;
        path        base = g.examples() / name;
        std::string text = read_file(base.string() + ".BAS");
        std::string in   = std::filesystem::exists(base.string() + ".IN") ? read_file(base.string() + ".IN") : "";
        std::string got  = trim_output(run_example(text, in));
        ran++;
        if(std::filesystem::exists(base.string() + ".PEND"))
        {
            std::string pend = read_file(base.string() + ".PEND");
            std::string want = std::string("ERROR: ") + rbi_error_text(std::stoi(pend));
            EXPECT_NE(got.find(want), std::string::npos) << "the example at " << where << " is marked .pending " << pend
                                                         << ", but runs now: take the .pending away. It ended so:\n"
                                                         << got;
            continue;
        }
        if(std::filesystem::exists(base.string() + ".OUT"))
            EXPECT_EQ(got, trim_output(read_file(base.string() + ".OUT"))) << "the example at " << where;
        else
            EXPECT_TRUE(got.find("\nERROR: ") == std::string::npos && got.rfind("ERROR: ", 0) != 0 &&
                        got.find("\nTIMEOUT") == std::string::npos)
                << "the example at " << where << " ended so:\n"
                << got;
    }
    EXPECT_GT(ran, 0);
}
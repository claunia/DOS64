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
 * @file interp_helpers.h
 * @brief What the checker's and the interpreter's tests share: a console in memory, and a program run on it.
 *
 * The console is QBasic's screen without its height: 80 columns, text wrapping to the next line past the 80th, and
 * a CHR$(0) shown as a blank. INPUT reads the lines given to it, echoing them as the screen does.
 */

#ifndef RBASIC_TESTS_INTERP_HELPERS_H
#define RBASIC_TESTS_INTERP_HELPERS_H

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <string>
#include <vector>

extern "C"
{
#include "check/check.h"
#include "common/errors.h"
#include "front/program.h"
#include "interp/interp.h"
}

/** A screen in memory: what was printed, and the lines INPUT will read. */
struct BufferConsole
{
    std::string             text;
    int                     col = 1;
    std::deque<std::string> input;

    static void write(void *ctx, const uint8_t *t, size_t n)
    {
        auto *c = static_cast<BufferConsole *>(ctx);
        for(size_t i = 0; i < n; i++)
        {
            if(c->col > 80)
            {
                c->text += '\n';
                c->col = 1;
            }
            c->text += t[i] ? static_cast<char>(t[i]) : ' ';
            c->col++;
        }
    }

    static void newline(void *ctx)
    {
        auto *c = static_cast<BufferConsole *>(ctx);
        c->text += '\n';
        c->col = 1;
    }

    static int column(void *ctx) { return static_cast<BufferConsole *>(ctx)->col; }

    static bool read_line(void *ctx, uint8_t *buf, size_t cap, size_t *len, bool stay)
    {
        auto *c = static_cast<BufferConsole *>(ctx);
        if(c->input.empty()) return false;
        std::string line = c->input.front();
        c->input.pop_front();
        *len = std::min(line.size(), cap);
        std::copy(line.begin(), line.begin() + static_cast<long>(*len), buf);
        write(ctx, buf, *len);
        if(!stay) newline(ctx);
        return true;
    }

    rbi_console console()
    {
        rbi_console con = {};
        con.ctx         = this;
        con.write       = write;
        con.newline     = newline;
        con.column      = column;
        con.read_line   = read_line;
        return con;
    }
};

/** A line of a program as QBasic lists it, without its indentation. */
static inline std::string listed_line(const rbf_program *p, uint32_t proc, uint32_t line)
{
    char       *s = rbf_line_list_alloc(p->procs[proc]->lines[line], p->names);
    std::string r(s);
    free(s);
    return r.substr(std::min(r.find_first_not_of(' '), r.size()));
}

/**
 * Checks and runs a program's text, typing @p input to its INPUTs. Returns what it printed, then, if it would not
 * run or stopped with an error, `ERROR: message` and `AT: the line`, as QBasic shows them.
 */
static inline std::string run_program(const std::string &text, std::deque<std::string> input = {})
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
    BufferConsole con;
    con.input       = std::move(input);
    rbi_console  c  = con.console();
    rbi_machine *m  = rbi_new(ir, &c, 0);
    rbi_status   st = rbi_run(m, 100000000);
    out             = con.text;
    if(!out.empty() && out.back() != '\n') out += '\n';
    if(st == RBI_ERROR)
    {
        const rbir_stmt *s = &ir->stmts[rbi_stmt(m)];
        out +=
            std::string("ERROR: ") + rbi_error_text(rbi_error(m)) + "\nAT: " + listed_line(p, s->proc, s->line) + "\n";
    }
    if(st == RBI_STEPS) out += "TIMEOUT\n";
    if(st == RBI_STOP) out += "STOP\n";
    rbi_free(m);
    rbir_program_free(ir);
    rbf_program_free(p);
    return out;
}

/** Output as a screen shows it: no blanks at the ends of lines, no empty lines at the end, LF line ends. */
static inline std::string trim_output(const std::string &s)
{
    std::string out, line;
    for(size_t i = 0; i <= s.size(); i++)
    {
        if(i == s.size() || s[i] == '\n')
        {
            while(!line.empty() && (line.back() == ' ' || line.back() == '\r')) line.pop_back();
            out += line + '\n';
            line.clear();
        }
        else
            line += s[i];
    }
    while(!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

#endif
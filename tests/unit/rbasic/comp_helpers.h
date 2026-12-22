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
 * @file comp_helpers.h
 * @brief What the compiler's tests share: a program compiled, its section put in executable memory and run on the
 *        interpreter's test host, as RBRT.OVL runs it.
 */

#ifndef RBASIC_TESTS_COMP_HELPERS_H
#define RBASIC_TESTS_COMP_HELPERS_H

#include "interp_helpers.h"

#include <sys/mman.h>
#include <cstring>

extern "C"
{
#include "comp/comp.h"
#include "comp/crt.h"
}

/** A program section in executable memory, as the loader maps RBRT.OVL's. */
struct ExecutableSection
{
    uint8_t *p    = nullptr;
    size_t   size = 0;

    explicit ExecutableSection(const uint8_t *data, size_t n) : size(n)
    {
        void *m = mmap(nullptr, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if(m == MAP_FAILED) return;
        p = static_cast<uint8_t *>(m);
        memcpy(p, data, n);
    }

    ~ExecutableSection()
    {
        if(p) munmap(p, size);
    }
};

/** Compiles a checked program; empty if the compiler failed. */
static inline std::vector<uint8_t> compile_program(const rbir_program *ir, const rbf_program *p, const rbx_options &o)
{
    uint8_t *section = nullptr;
    size_t   size    = 0;
    if(!rbx_compile(ir, p, "TEST.BAS", &o, &section, &size)) return {};
    std::vector<uint8_t> v(section, section + size);
    free(section);
    return v;
}

/** Runs a compiled section on a test host: what its screen shows, and its error as run_program() gives it. */
static inline std::string run_section(const std::vector<uint8_t> &section, const rbf_program *p, TestHost &h,
                                      bool count)
{
    ExecutableSection code(section.data(), section.size());
    rbx_image         img;
    if(!code.p || !rbx_image_open(&img, code.p, code.size)) return "NO IMAGE\n";
    rbi_host host = h.host();
    rbx_host rt   = {};
    char     here;
    rt.stack_limit  = reinterpret_cast<uintptr_t>(&here) - (6u << 20);
    rt.steps        = count ? 100000000 : 0;
    rbx_ctx    *x   = rbx_new(&img, &host, &rt);
    rbi_status  st  = rbx_run(x);
    std::string out = screen_text(rbx_machine(x));
    if(!out.empty()) out += '\n';
    if(st == RBI_ERROR)
    {
        const rbir_stmt *s = &img.ir->stmts[rbx_stmt(x)];
        out +=
            std::string("ERROR: ") + rbi_error_text(rbx_error(x)) + "\nAT: " + listed_line(p, s->proc, s->line) + "\n";
    }
    if(st == RBI_STEPS) out += "TIMEOUT\n";
    if(st == RBI_STOP) out += "STOP\n";
    rbx_free(x);
    rbx_image_close(&img);
    return out;
}

/** Checks, compiles and runs a program's text, as run_program() runs it in the interpreter. */
static inline std::string run_compiled(const std::string &text, const rbx_options &o,
                                       std::deque<std::string> input = {}, TestHost *given = nullptr)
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
    std::vector<uint8_t> section = compile_program(ir, p, o);
    if(section.empty())
        out = "NOT COMPILED\n";
    else
    {
        TestHost  own;
        TestHost &h = given ? *given : own;
        for(const auto &line : input) h.type(line);
        out = run_section(section, p, h, o.count);
    }
    rbir_program_free(ir);
    rbf_program_free(p);
    return out;
}

#endif
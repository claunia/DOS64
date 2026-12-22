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
 * @file io_helpers.h
 * @brief What the tests of RBASIC's files share: a fixture on the host's drive and the statements as one-line calls.
 *
 * The expected values were measured on QBasic 1.1 in MS-DOS 6.22: programs ran each statement under ON ERROR and
 * wrote ERR, the results and LOC, SEEK, LOF and EOF to a file, and the files they wrote were read back byte for byte.
 */

#ifndef RBASIC_TESTS_IO_HELPERS_H
#define RBASIC_TESTS_IO_HELPERS_H

#include <gtest/gtest.h>

#include <string>

#include "io_host.h"

class RbasicIo : public ::testing::Test
{
protected:
    rbio_test::Host h;
    rbrt_str        var = {nullptr, 0};  ///< A string variable of the program.

    void TearDown() override { rbrt_str_free(&h.heap, &var); }

    int open(const std::string &name, rbio_mode mode, int n, int len = RBIO_NONE, unsigned access = RBIO_ACCESS_DEFAULT)
    {
        rbrt_str s = h.str(name);
        return rbio_open(&h.io, &s, mode, access, RBIO_SHARE_COMPAT, n, len);
    }

    int print(int n, const std::string &s) { return rbio_print_string(&h.io, n, (const uint8_t *)s.data(), s.size()); }

    /** PRINT #n, s: the string and the end of the line. */
    int println(int n, const std::string &s)
    {
        int err = print(n, s);
        return err ? err : rbio_print_newline(&h.io, n);
    }

    /** INPUT #n, A$: the string, or "E" and the error. */
    std::string input(int n)
    {
        int err = rbio_input_string(&h.io, n, &var);
        return err ? "E" + std::to_string(err) : rbio_test::Host::text(var);
    }

    /** INPUT #n, of a numeric variable: STR$ of what it holds, or "E" and the error. */
    std::string input_number(int n, rb_type type = RB_DOUBLE)
    {
        rbrt_num v;
        int      err = rbio_input_number(&h.io, n, type, &v);
        return err ? "E" + std::to_string(err) : str(v);
    }

    std::string line_input(int n)
    {
        int err = rbio_line_input(&h.io, n, &var);
        return err ? "E" + std::to_string(err) : rbio_test::Host::text(var);
    }

    std::string input_chars(int n, int count)
    {
        int err = rbio_input_chars(&h.io, n, count, &var);
        return err ? "E" + std::to_string(err) : rbio_test::Host::text(var);
    }

    /** LOC, SEEK, LOF and EOF of a file, as "LOC SEEK LOF EOF", each "E" and its error when it fails. */
    std::string where(int n)
    {
        rb_long     v;
        rb_integer  e;
        int         err;
        std::string out;
        err = rbio_loc(&h.io, n, &v);
        out += err ? "E" + std::to_string(err) : std::to_string(v);
        err = rbio_seek_pos(&h.io, n, &v);
        out += " " + (err ? "E" + std::to_string(err) : std::to_string(v));
        err = rbio_lof(&h.io, n, &v);
        out += " " + (err ? "E" + std::to_string(err) : std::to_string(v));
        err = rbio_eof(&h.io, n, &e);
        out += " " + (err ? "E" + std::to_string(err) : std::to_string(e));
        return out;
    }
};

#endif
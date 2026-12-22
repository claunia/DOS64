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
 * @file runtime_helpers.h
 * @brief What the runtime's tests share: QBasic's constants by type, and results as QBasic's STR$ shows them.
 *
 * The expected values of the tests were measured on QBasic 1.1 (MS-DOS 6.22): programs computed each case, caught
 * errors with ON ERROR, and wrote STR$ of the result, or the bytes of MKS$ and MKD$, to a file.
 */

#ifndef RBASIC_TESTS_RUNTIME_HELPERS_H
#define RBASIC_TESTS_RUNTIME_HELPERS_H

#include <cstdio>
#include <cstring>
#include <string>

extern "C"
{
#include "common/errors.h"
#include "runtime/format.h"
#include "runtime/number.h"
}

/* Constants as QBasic types them: 2 is an INTEGER, 40000 a LONG, 2.5 a SINGLE, 2.5# or 1D5 a DOUBLE. */
static inline rbrt_num I(int v) { return rbrt_integer((rb_integer)v); }

static inline rbrt_num L(long v) { return rbrt_long((rb_long)v); }

static inline rbrt_num S(float v) { return rbrt_single(v); }

static inline rbrt_num D(double v) { return rbrt_double(v); }

/** A SINGLE expression's value, which keeps more precision than a SINGLE until it is stored. */
static inline rbrt_num S1(double v) { return rbrt_single(v); }

/** What STR$ shows for a number, or "E" and the error number. */
static inline std::string str(rbrt_num n)
{
    char   text[RBRT_NUMBER_TEXT_MAX];
    size_t len;
    int    err = rbrt_number_text(n, text, &len);
    if(err) return "E" + std::to_string(err);
    return std::string(text, len);
}

/** STR$ of a result, or the error that computing it gave. */
static inline std::string str(int err, rbrt_num n) { return err ? "E" + std::to_string(err) : str(n); }

static inline std::string hex_bytes(const void *p, size_t n)
{
    std::string out;
    char        b[3];
    for(size_t i = 0; i < n; i++)
    {
        snprintf(b, sizeof(b), "%02X", ((const unsigned char *)p)[i]);
        out += b;
    }
    return out;
}

/** MKS$'s bytes in hexadecimal, as the QBasic programs wrote them, or the error rounding to SINGLE gives. */
static inline std::string mks(rbrt_num n)
{
    rb_single s;
    int       err = rbrt_to_single(rbrt_value(n), &s);
    if(err) return "E" + std::to_string(err);
    return hex_bytes(&s, sizeof(s));
}

/** MKD$'s bytes in hexadecimal. */
static inline std::string mkd(rbrt_num n)
{
    rb_double d = rbrt_value(n);
    return hex_bytes(&d, sizeof(d));
}

#endif
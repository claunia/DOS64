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
 * @file rbasic.h
 * @brief What Claunia's Rapid BASIC's parts share: QBasic's types of values and their limits (D319).
 *
 * RBASIC's sources are in parts, each a directory of apps/rbasic: common, the lines and their parsing (front), the
 * checking and the IR, the interpreter, the runtime (runtime), graphics (graphics), the compiler, the IDE. All but the
 * IDE and the program's entry are plain C17 without DOS64's calls, unit tested on the host.
 */

#ifndef RBASIC_COMMON_RBASIC_H
#define RBASIC_COMMON_RBASIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** QBasic's types of values, as their suffixes (%, &, !, #, $) and DEFtype statements name them. */
    typedef enum
    {
        RB_TYPE_NONE,     ///< Not a value: a statement, a procedure without a result.
        RB_INTEGER,       ///< 16 bits, signed: %, DEFINT.
        RB_LONG,          ///< 32 bits, signed: &, DEFLNG.
        RB_SINGLE,        ///< IEEE 754 single: !, DEFSNG, the default.
        RB_DOUBLE,        ///< IEEE 754 double: #, DEFDBL.
        RB_STRING,        ///< Variable length: $, DEFSTR.
        RB_FIXED_STRING,  ///< STRING * n.
        RB_USER,          ///< A TYPE's record.
    } rb_type;

    typedef int16_t rb_integer;
    typedef int32_t rb_long;
    typedef float   rb_single;
    typedef double  rb_double;

#define RB_STRING_MAX 32767  ///< The longest string, in bytes, as in QBasic.
#define RB_LINE_MAX   255    ///< The longest line of a program, in characters, as QBasic's editor takes it.

#ifdef __cplusplus
}
#endif

#endif
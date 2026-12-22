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
 * @file format.h
 * @brief Numbers as text and text as numbers, as QBasic shows and reads them: STR$, PRINT, VAL, INPUT, HEX$, OCT$
 *        and PRINT USING (D321).
 *
 * What QBasic 1.1 was measured to do, and these functions do:
 *
 * - STR$ and PRINT show a number with a space before it, or its minus sign, as few digits as it needs and no zeros
 *   at the end: SINGLE to 7 significant digits, DOUBLE to 16. A number is shown without an exponent when its digits,
 *   with the zeros between the point and them, fit in those 7 or 16 (9999999, .0000001), and with one otherwise, E
 *   for SINGLE and D for DOUBLE, of two digits at least (1E+07, 1E-08, 1D+16, 1D-100). A value below 1 has no 0
 *   before the point (.5). PRINT puts a space after a number too, which its caller adds.
 * - VAL skips spaces, tabs, line feeds and carriage returns before and inside a number (" 1 2" is 12), and stops at
 *   the first character that cannot continue it (VAL("12abc") is 12, VAL("1,000") is 1). An exponent letter (E or
 *   D) without digits makes the whole value 0 (VAL("1.5E") is 0). &H and &O (or & alone) read hexadecimal and octal,
 *   with a sign after the prefix and no spaces, as an INTEGER up to &HFFFF and a LONG above; a sign before the &
 *   and a % suffix on a LONG are Type mismatch, and a value beyond 32 bits keeps QBasic's peculiar result. A value
 *   too large for a DOUBLE is Overflow.
 * - INPUT reads a number as VAL does, but asks again ("Redo from start") when anything but spaces follows it, and
 *   says Overflow and asks again when it does not fit.
 * - PRINT USING rounds the 16 significant digits of a value (half away from zero), pads and signs fields as QBasic
 *   does, puts % before a number wider than its field, and turns a number far wider than its field (by more than 4
 *   characters) into its exponent form, as QBasic does.
 */

#ifndef RBASIC_RUNTIME_FORMAT_H
#define RBASIC_RUNTIME_FORMAT_H

#include "runtime/number.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** The room the text of any number takes with STR$, with its terminating NUL. */
#define RBRT_NUMBER_TEXT_MAX 32

    /**
     * STR$'s text of a number (a space or a minus sign, then the number), NUL-terminated, and its length; a SINGLE is
     * rounded to SINGLE first, Overflow when it does not fit. PRINT shows the same text and a space after it.
     */
    int rbrt_number_text(rbrt_num n, char *text, size_t *len);

    /** VAL: the DOUBLE value of a string's leading number (0 when there is none). */
    int rbrt_val(const uint8_t *s, size_t len, rb_double *out);

/** rbrt_input_number's answer when INPUT must say "Redo from start". */
#define RBRT_REDO (-1)

    /**
     * Reads one number typed for INPUT into a variable of a numeric type: RB_OK, RB_ERR_OVERFLOW when it does not fit
     * (INPUT says "Overflow", then "Redo from start") or RBRT_REDO when it is not a number.
     */
    int rbrt_input_number(const uint8_t *s, size_t len, rb_type type, rbrt_num *out);

    /** HEX$ and OCT$: 16 bits for an INTEGER, 32 for any other number, which is rounded to a LONG. */
    int rbrt_hex(rbrt_num n, char *text);
    int rbrt_oct(rbrt_num n, char *text);

    /** Where text goes: the screen, a file, a string. */
    typedef struct
    {
        void (*write)(void *context, const uint8_t *data, size_t len);
        void *context;
    } rbrt_sink;

    /** PRINT USING's progress through its format string. */
    typedef struct
    {
        const uint8_t *format;
        size_t         len;
        size_t         pos;        ///< Where the next field is looked for.
        bool           has_field;  ///< Whether the format has any field at all.
    } rbrt_using;

    /** Starts PRINT USING with its format: an empty format is Illegal function call. */
    int  rbrt_using_begin(rbrt_using *u, const uint8_t *format, size_t len);
    /**
     * Writes the format's text up to its next field, starting again from its beginning when it runs out, then the
     * number in that field. A format without a field is Illegal function call after its text, a string field Type
     * mismatch.
     */
    int  rbrt_using_number(rbrt_using *u, rbrt_num n, const rbrt_sink *out);
    /** The same for a string: a numeric field is Type mismatch. */
    int  rbrt_using_string(rbrt_using *u, const uint8_t *s, size_t len, const rbrt_sink *out);
    /** Ends PRINT USING's list: writes the format's text up to its next field or its end. */
    void rbrt_using_end(rbrt_using *u, const rbrt_sink *out);

#ifdef __cplusplus
}
#endif

#endif
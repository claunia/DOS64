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
 * @brief Freestanding printf-style formatting.
 *
 * Supports the C conversions d, i, u, o, x, X, c, s, p and %, with flags, field width, precision (including *)
 * and the length modifiers hh, h, l, ll, j, z and t. Floating point conversions are not supported, since kernel code
 * does not use SIMD or x87 registers. %p prints 0x followed by the address in lower case hex, and a NULL %s prints
 * (null).
 */

#ifndef DOS64_BASE_FORMAT_H
#define DOS64_BASE_FORMAT_H

#include <stdarg.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Receives each character produced by base_vformat(). */
    typedef void (*base_format_sink)(void *context, char c);

    /**
     * Formats a string, passing each resulting character to @p sink.
     * @return The number of characters produced.
     */
    int base_vformat(base_format_sink sink, void *context, const char *format, va_list args);

    /** Same as base_vformat(), with variable arguments. */
    int base_format(base_format_sink sink, void *context, const char *format, ...)
        __attribute__((format(printf, 3, 4)));

    /**
     * Formats a string into @p buffer, truncating it to @p size bytes including the terminator. The result is always
     * terminated when @p size is not zero.
     * @return The length the formatted string would have had without truncation.
     */
    int base_vsnprintf(char *buffer, size_t size, const char *format, va_list args);

    /** Same as base_vsnprintf(), with variable arguments. */
    int base_snprintf(char *buffer, size_t size, const char *format, ...) __attribute__((format(printf, 3, 4)));

#ifdef __cplusplus
}
#endif

#endif  // DOS64_BASE_FORMAT_H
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
 * @file string.h
 * @brief Freestanding memory and string functions.
 *
 * Every function behaves like its C standard library counterpart without the base_ prefix. The prefix keeps them
 * from clashing with the host C library when lib/base is built for the host. Target builds additionally export
 * memcpy, memmove, memset and memcmp, which the compiler may call implicitly.
 */

#ifndef DOS64_BASE_STRING_H
#define DOS64_BASE_STRING_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    void  *base_memcpy(void *__restrict dst, const void *__restrict src, size_t n);
    void  *base_memmove(void *dst, const void *src, size_t n);
    void  *base_memset(void *dst, int c, size_t n);
    int    base_memcmp(const void *a, const void *b, size_t n);
    void  *base_memchr(const void *s, int c, size_t n);
    size_t base_strlen(const char *s);
    size_t base_strnlen(const char *s, size_t max);
    int    base_strcmp(const char *a, const char *b);
    int    base_strncmp(const char *a, const char *b, size_t n);
    char  *base_strchr(const char *s, int c);
    char  *base_strrchr(const char *s, int c);

    /**
     * Compares two strings ignoring ASCII case.
     * @return Negative, zero or positive, as base_strcmp() after folding both strings to lower case.
     */
    int base_strcasecmp(const char *a, const char *b);

    /** Compares at most @p n characters of two strings ignoring ASCII case. */
    int base_strncasecmp(const char *a, const char *b, size_t n);

    /**
     * Copies @p src into @p dst, truncating it to fit and always terminating it when @p size is not zero.
     * @return The length of @p src, so truncation happened when the result is @p size or more.
     */
    size_t base_strlcpy(char *__restrict dst, const char *__restrict src, size_t size);

    /**
     * Appends @p src to the string in @p dst, truncating it to fit in @p size bytes in total.
     * @return The length the combined string would have had without truncation.
     */
    size_t base_strlcat(char *__restrict dst, const char *__restrict src, size_t size);

    /** Converts an ASCII letter to upper case. Other values are returned unchanged. */
    static inline int base_toupper(int c) { return c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c; }

    /** Converts an ASCII letter to lower case. Other values are returned unchanged. */
    static inline int base_tolower(int c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_BASE_STRING_H
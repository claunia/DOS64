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
 * @file dos64.h
 * @brief Syscall wrappers for the runtime test programs, until the SDK's libdos64 (M7).
 */

#ifndef DOS64_TESTS_PROGRAMS_DOS64_H
#define DOS64_TESTS_PROGRAMS_DOS64_H

#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

static inline int64_t dos64_call(uint64_t number, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e,
                                 uint64_t f)
{
    register uint64_t r10 __asm__("r10") = d;
    register uint64_t r8 __asm__("r8")   = e;
    register uint64_t r9 __asm__("r9")   = f;
    int64_t           result;

    __asm__ volatile("syscall"
                     : "=a"(result), "+D"(a), "+S"(b), "+d"(c), "+r"(r10), "+r"(r8), "+r"(r9)
                     : "a"(number)
                     : "rcx", "r11", "memory");

    return result;
}

#define DOS64_CALL0(n)             dos64_call((n), 0, 0, 0, 0, 0, 0)
#define DOS64_CALL1(n, a)          dos64_call((n), (uint64_t)(a), 0, 0, 0, 0, 0)
#define DOS64_CALL2(n, a, b)       dos64_call((n), (uint64_t)(a), (uint64_t)(b), 0, 0, 0, 0)
#define DOS64_CALL3(n, a, b, c)    dos64_call((n), (uint64_t)(a), (uint64_t)(b), (uint64_t)(c), 0, 0, 0)
#define DOS64_CALL4(n, a, b, c, d) dos64_call((n), (uint64_t)(a), (uint64_t)(b), (uint64_t)(c), (uint64_t)(d), 0, 0)

static inline _Noreturn void dos64_exit(int code)
{
    DOS64_CALL1(DOS64_SYS_EXIT, code);
    __builtin_unreachable();
}

static inline size_t test_strlen(const char *s)
{
    size_t n = 0;

    while(s[n]) n++;

    return n;
}

static inline int test_strcmp(const char *a, const char *b)
{
    while(*a && *a == *b)
    {
        a++;
        b++;
    }

    return (unsigned char)*a - (unsigned char)*b;
}

static inline int test_ends_with(const char *s, const char *end)
{
    size_t a = test_strlen(s), b = test_strlen(end);

    return a >= b && !test_strcmp(s + a - b, end);
}

/** The value of an environment variable, or NULL. */
static inline const char *test_getenv(const dos64_pib *pib, const char *name)
{
    size_t length = test_strlen(name);

    for(const char *e = pib->environment; *e; e += test_strlen(e) + 1)
    {
        size_t i = 0;

        while(i < length && e[i] == name[i]) i++;

        if(i == length && e[i] == '=') return e + i + 1;
    }

    return NULL;
}

static inline int64_t test_write(int64_t handle, const char *text)
{ return DOS64_CALL3(DOS64_SYS_WRITE, handle, text, test_strlen(text)); }

/** Writes "NAME: all passed" or "NAME: failed <bits in hex>" to AUX, and gives back @p failed. */
static inline int test_report(const char *name, int failed)
{
    char hex[11] = "0x";

    for(int i = 0; i < 8; i++) hex[2 + i] = "0123456789abcdef"[(failed >> (28 - 4 * i)) & 0xF];

    hex[10] = '\0';
    test_write(DOS64_STDAUX, name);
    test_write(DOS64_STDAUX, failed ? ": failed " : ": all passed");

    if(failed) test_write(DOS64_STDAUX, hex);

    test_write(DOS64_STDAUX, "\r\n");

    return failed;
}

/** The program's entry point calls this. */
int main(dos64_pib *pib);

#endif  // DOS64_TESTS_PROGRAMS_DOS64_H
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
 * @file string.c
 * @brief Freestanding memory and string functions.
 */

#include <stdint.h>

#include <base/string.h>

#if defined(__x86_64__)

/*
 * The processor's string instructions move eight bytes at a time, then the bytes left, at the speed of its microcode
 * whatever the compiler's optimisation level and without SIMD registers, which the kernel does not use: a loop of
 * single bytes copied a disk's megabyte far slower than the disk gave it. The direction flag is clear, as the ABI
 * says and the kernel's entry points make it.
 */

static inline void copy_forward(void *dst, const void *src, size_t n)
{
    size_t words = n / 8, bytes = n % 8;

    __asm__ volatile("rep movsq" : "+D"(dst), "+S"(src), "+c"(words) : : "memory");
    __asm__ volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(bytes) : : "memory");
}

static inline void fill(void *dst, int c, size_t n)
{
    size_t   words = n / 8, bytes = n % 8;
    uint64_t value = (unsigned char)c * 0x0101010101010101ULL;

    __asm__ volatile("rep stosq" : "+D"(dst), "+c"(words) : "a"(value) : "memory");
    __asm__ volatile("rep stosb" : "+D"(dst), "+c"(bytes) : "a"(value) : "memory");
}

#else

static inline void copy_forward(void *dst, const void *src, size_t n)
{
    unsigned char       *d = dst;
    const unsigned char *s = src;

    while(n--) *d++ = *s++;
}

static inline void fill(void *dst, int c, size_t n)
{
    unsigned char *d = dst;

    while(n--) *d++ = (unsigned char)c;
}

#endif

void *base_memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    copy_forward(dst, src, n);

    return dst;
}

void *base_memmove(void *dst, const void *src, size_t n)
{
    unsigned char       *d = dst;
    const unsigned char *s = src;

    if(d == s || n == 0) return dst;

    // Forward when the destination starts before the source or past its end; else from the end, so that no byte is
    // written over before it is read.
    if((uintptr_t)d < (uintptr_t)s || (uintptr_t)d - (uintptr_t)s >= n)
        copy_forward(dst, src, n);
    else
    {
        d += n;
        s += n;

        while(n--) *--d = *--s;
    }

    return dst;
}

void *base_memset(void *dst, int c, size_t n)
{
    fill(dst, c, n);

    return dst;
}

int base_memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a;
    const unsigned char *y = b;

    for(; n; n--, x++, y++)
        if(*x != *y) return *x - *y;

    return 0;
}

void *base_memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;

    for(; n; n--, p++)
        if(*p == (unsigned char)c) return (void *)p;

    return NULL;
}

size_t base_strlen(const char *s)
{
    const char *p = s;

    while(*p) p++;

    return (size_t)(p - s);
}

size_t base_strnlen(const char *s, size_t max)
{
    size_t n = 0;

    while(n < max && s[n]) n++;

    return n;
}

int base_strcmp(const char *a, const char *b)
{
    while(*a && *a == *b)
    {
        a++;
        b++;
    }

    return (unsigned char)*a - (unsigned char)*b;
}

int base_strncmp(const char *a, const char *b, size_t n)
{
    for(; n; n--, a++, b++)
        if(*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;

    return 0;
}

char *base_strchr(const char *s, int c)
{
    for(;; s++)
    {
        if(*s == (char)c) return (char *)s;
        if(!*s) return NULL;
    }
}

char *base_strrchr(const char *s, int c)
{
    const char *found = NULL;

    for(;; s++)
    {
        if(*s == (char)c) found = s;
        if(!*s) return (char *)found;
    }
}

int base_strcasecmp(const char *a, const char *b)
{
    int x, y;

    do
    {
        x = base_tolower((unsigned char)*a++);
        y = base_tolower((unsigned char)*b++);
    } while(x && x == y);

    return x - y;
}

int base_strncasecmp(const char *a, const char *b, size_t n)
{
    int x = 0, y = 0;

    while(n--)
    {
        x = base_tolower((unsigned char)*a++);
        y = base_tolower((unsigned char)*b++);

        if(!x || x != y) break;
    }

    return x - y;
}

size_t base_strlcpy(char *restrict dst, const char *restrict src, size_t size)
{
    size_t len = base_strlen(src);

    if(size)
    {
        size_t copy = len < size - 1 ? len : size - 1;

        base_memcpy(dst, src, copy);
        dst[copy] = '\0';
    }

    return len;
}

size_t base_strlcat(char *restrict dst, const char *restrict src, size_t size)
{
    size_t used = base_strnlen(dst, size);

    if(used == size) return size + base_strlen(src);

    return used + base_strlcpy(dst + used, src, size - used);
}
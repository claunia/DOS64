// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file format.c
 * @brief snprintf for libmbedtls_driver: the kernel has no variant that takes a va_list, so mbedTLS gets its own.
 *
 * What mbedTLS's text needs (X.509 names and serial numbers, OIDs, errors): %d, %i, %u, %x, %X, %c, %s and %%, with
 * the flags 0 and -, a width, a precision for strings, and the l, ll, z and h modifiers.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    char  *buffer;
    size_t size, length;
} output;

static void put(output *o, char c)
{
    if(o->length + 1 < o->size) o->buffer[o->length] = c;

    o->length++;
}

static void put_padded(output *o, const char *text, size_t n, int width, bool left, char pad)
{
    int fill = width > (int)n ? width - (int)n : 0;

    if(!left)
        while(fill-- > 0) put(o, pad);

    for(size_t i = 0; i < n; i++) put(o, text[i]);

    if(left)
        while(fill-- > 0) put(o, ' ');
}

int dos64_mbedtls_vsnprintf(char *buffer, size_t size, const char *format, va_list args)
{
    output o = {buffer, size, 0};

    for(const char *f = format; *f; f++)
    {
        if(*f != '%')
        {
            put(&o, *f);
            continue;
        }

        bool left = false, zero = false;

        for(f++;; f++)
            if(*f == '-')
                left = true;
            else if(*f == '0')
                zero = true;
            else
                break;

        int width = 0, precision = -1;

        if(*f == '*')
        {
            width = va_arg(args, int);
            f++;
        }
        else
            while(*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');

        if(*f == '.')
        {
            precision = 0;
            f++;

            if(*f == '*')
            {
                precision = va_arg(args, int);
                f++;
            }
            else
                while(*f >= '0' && *f <= '9') precision = precision * 10 + (*f++ - '0');
        }

        int length = 0;  // 1 long, 2 long long, 3 size_t, -1 short, -2 char.

        if(*f == 'l')
            length = *++f == 'l' ? (f++, 2) : 1;
        else if(*f == 'z')
            length = 3, f++;
        else if(*f == 'h')
            length = *++f == 'h' ? (f++, -2) : -1;

        char     digits[24];
        size_t   n = 0;
        uint64_t v;
        bool     negative = false;

        switch(*f)
        {
            case 'd':
            case 'i':
            {
                int64_t s = length == 2   ? va_arg(args, long long)
                            : length == 1 ? va_arg(args, long)
                            : length == 3 ? (int64_t)va_arg(args, size_t)
                                          : va_arg(args, int);

                negative = s < 0;
                v        = negative ? (uint64_t)0 - (uint64_t)s : (uint64_t)s;
                goto number;
            }
            case 'u':
            case 'x':
            case 'X':
            {
                v = length == 2   ? va_arg(args, unsigned long long)
                    : length == 1 ? va_arg(args, unsigned long)
                    : length == 3 ? va_arg(args, size_t)
                                  : va_arg(args, unsigned int);

                if(length == -1) v = (unsigned short)v;

                if(length == -2) v = (unsigned char)v;
            number:;
                unsigned    base = *f == 'x' || *f == 'X' ? 16 : 10;
                const char *set  = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";

                do digits[sizeof(digits) - 1 - n++] = set[v % base];
                while(v /= base);

                if(negative) digits[sizeof(digits) - 1 - n++] = '-';

                // A zero pad goes after the sign.
                if(negative && zero && !left)
                {
                    put(&o, '-');
                    put_padded(&o, digits + sizeof(digits) - n + 1, n - 1, width - 1, false, '0');
                }
                else
                    put_padded(&o, digits + sizeof(digits) - n, n, width, left, zero && !left ? '0' : ' ');

                break;
            }
            case 'c':
            {
                char c = (char)va_arg(args, int);

                put_padded(&o, &c, 1, width, left, ' ');
                break;
            }
            case 's':
            {
                const char *s = va_arg(args, const char *);

                if(!s) s = "(null)";

                while(s[n] && (precision < 0 || (int)n < precision)) n++;

                put_padded(&o, s, n, width, left, ' ');
                break;
            }
            case '%':
                put(&o, '%');
                break;
            default:
                // An unknown conversion is written as it is.
                put(&o, '%');

                if(*f) put(&o, *f);

                if(!*f) f--;

                break;
        }
    }

    if(size) buffer[o.length < size ? o.length : size - 1] = 0;

    return (int)o.length;
}

int dos64_mbedtls_snprintf(char *buffer, size_t size, const char *format, ...)
{
    va_list args;

    va_start(args, format);

    int n = dos64_mbedtls_vsnprintf(buffer, size, format, args);

    va_end(args);
    return n;
}
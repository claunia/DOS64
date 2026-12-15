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
 * @file format.c
 * @brief Freestanding printf-style formatting.
 */

#include <stdbool.h>
#include <stdint.h>

#include <base/format.h>
#include <base/string.h>

/** Output state shared by the conversion helpers. */
typedef struct
{
    base_format_sink sink;
    void            *context;
    int              count;
} output;

/** One parsed conversion specification. */
typedef struct
{
    bool left;       ///< '-' flag: pad on the right.
    bool plus;       ///< '+' flag: always print a sign.
    bool space;      ///< ' ' flag: print a space instead of a plus sign.
    bool alternate;  ///< '#' flag: 0x prefix for hex, leading zero for octal.
    bool zero;       ///< '0' flag: pad numbers with zeros.
    int  width;      ///< Minimum field width, 0 when not given.
    int  precision;  ///< Precision, negative when not given.
} spec;

static void emit(output *out, char c)
{
    out->sink(out->context, c);
    out->count++;
}

static void emit_repeated(output *out, char c, int n)
{
    while(n-- > 0) emit(out, c);
}

static void format_string(output *out, const char *s, const spec *sp)
{
    if(!s) s = "(null)";

    int len = (int)base_strnlen(s, sp->precision < 0 ? SIZE_MAX : (size_t)sp->precision);

    if(!sp->left) emit_repeated(out, ' ', sp->width - len);

    for(int i = 0; i < len; i++) emit(out, s[i]);

    if(sp->left) emit_repeated(out, ' ', sp->width - len);
}

static void format_integer(output *out, unsigned long long value, bool negative, unsigned base, bool upper,
                           const spec *sp)
{
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char        digits[32];
    int         ndigits = 0;
    char        prefix[2];
    int         nprefix   = 0;
    int         precision = sp->precision;

    if(value != 0 || precision != 0) do
        {
            digits[ndigits++] = set[value % base];
            value /= base;
        } while(value);

    if(negative)
        prefix[nprefix++] = '-';
    else if(sp->plus)
        prefix[nprefix++] = '+';
    else if(sp->space)
        prefix[nprefix++] = ' ';

    if(sp->alternate && base == 16 && ndigits > 0 && !(ndigits == 1 && digits[0] == '0'))
    {
        prefix[nprefix++] = '0';
        prefix[nprefix++] = upper ? 'X' : 'x';
    }

    // The '#' flag on octal raises the precision so the first digit is a zero.
    if(sp->alternate && base == 8 && (ndigits == 0 || digits[ndigits - 1] != '0') && precision <= ndigits)
        precision = ndigits + 1;

    int zeros = precision > ndigits ? precision - ndigits : 0;
    int total = nprefix + zeros + ndigits;

    if(sp->zero && !sp->left && sp->precision < 0 && sp->width > total)
    {
        zeros += sp->width - total;
        total = sp->width;
    }

    if(!sp->left) emit_repeated(out, ' ', sp->width - total);

    for(int i = 0; i < nprefix; i++) emit(out, prefix[i]);

    emit_repeated(out, '0', zeros);

    while(ndigits) emit(out, digits[--ndigits]);

    if(sp->left) emit_repeated(out, ' ', sp->width - total);
}

/** Length modifiers. */
typedef enum
{
    LENGTH_INT,
    LENGTH_CHAR,
    LENGTH_SHORT,
    LENGTH_LONG,
    LENGTH_LONG_LONG,
    LENGTH_INTMAX,
    LENGTH_SIZE,
    LENGTH_PTRDIFF
} length;

static long long fetch_signed(va_list *args, length len)
{
    switch(len)
    {
        case LENGTH_CHAR:
            return (signed char)va_arg(*args, int);
        case LENGTH_SHORT:
            return (short)va_arg(*args, int);
        case LENGTH_LONG:
            return va_arg(*args, long);
        case LENGTH_LONG_LONG:
            return va_arg(*args, long long);
        case LENGTH_INTMAX:
            return va_arg(*args, intmax_t);
        case LENGTH_SIZE:
        case LENGTH_PTRDIFF:
            return va_arg(*args, ptrdiff_t);
        default:
            return va_arg(*args, int);
    }
}

static unsigned long long fetch_unsigned(va_list *args, length len)
{
    switch(len)
    {
        case LENGTH_CHAR:
            return (unsigned char)va_arg(*args, unsigned);
        case LENGTH_SHORT:
            return (unsigned short)va_arg(*args, unsigned);
        case LENGTH_LONG:
            return va_arg(*args, unsigned long);
        case LENGTH_LONG_LONG:
            return va_arg(*args, unsigned long long);
        case LENGTH_INTMAX:
            return va_arg(*args, uintmax_t);
        case LENGTH_SIZE:
        case LENGTH_PTRDIFF:
            return va_arg(*args, size_t);
        default:
            return va_arg(*args, unsigned);
    }
}

int base_vformat(base_format_sink sink, void *context, const char *format, va_list args)
{
    output  out = {sink, context, 0};
    va_list ap;

    va_copy(ap, args);

    while(*format)
    {
        if(*format != '%')
        {
            emit(&out, *format++);
            continue;
        }

        const char *start = format++;
        spec        sp    = {.precision = -1};

        for(;; format++)
        {
            if(*format == '-')
                sp.left = true;
            else if(*format == '+')
                sp.plus = true;
            else if(*format == ' ')
                sp.space = true;
            else if(*format == '#')
                sp.alternate = true;
            else if(*format == '0')
                sp.zero = true;
            else
                break;
        }

        if(*format == '*')
        {
            sp.width = va_arg(ap, int);
            format++;

            if(sp.width < 0)
            {
                sp.left  = true;
                sp.width = -sp.width;
            }
        }
        else
            while(*format >= '0' && *format <= '9') sp.width = sp.width * 10 + (*format++ - '0');

        if(*format == '.')
        {
            format++;
            sp.precision = 0;

            if(*format == '*')
            {
                sp.precision = va_arg(ap, int);
                format++;

                if(sp.precision < 0) sp.precision = -1;
            }
            else
                while(*format >= '0' && *format <= '9') sp.precision = sp.precision * 10 + (*format++ - '0');
        }

        length len = LENGTH_INT;

        switch(*format)
        {
            case 'h':
                format++;
                len = LENGTH_SHORT;

                if(*format == 'h')
                {
                    format++;
                    len = LENGTH_CHAR;
                }

                break;
            case 'l':
                format++;
                len = LENGTH_LONG;

                if(*format == 'l')
                {
                    format++;
                    len = LENGTH_LONG_LONG;
                }

                break;
            case 'j':
                format++;
                len = LENGTH_INTMAX;
                break;
            case 'z':
                format++;
                len = LENGTH_SIZE;
                break;
            case 't':
                format++;
                len = LENGTH_PTRDIFF;
                break;
            default:
                break;
        }

        char conversion = *format;

        if(conversion) format++;

        switch(conversion)
        {
            case 'd':
            case 'i':
            {
                long long value = fetch_signed(&ap, len);
                bool      neg   = value < 0;

                format_integer(&out, neg ? 0ULL - (unsigned long long)value : (unsigned long long)value, neg, 10, false,
                               &sp);
                break;
            }
            case 'u':
                format_integer(&out, fetch_unsigned(&ap, len), false, 10, false, &sp);
                break;
            case 'o':
                format_integer(&out, fetch_unsigned(&ap, len), false, 8, false, &sp);
                break;
            case 'x':
            case 'X':
                format_integer(&out, fetch_unsigned(&ap, len), false, 16, conversion == 'X', &sp);
                break;
            case 'p':
            {
                // "0x" followed by the address in hex, padded as a whole like a string.
                char      text[2 + 16 + 1];
                uintptr_t value = (uintptr_t)va_arg(ap, void *);
                int       n     = 2 + 1;

                for(uintptr_t v = value >> 4; v; v >>= 4) n++;

                text[0] = '0';
                text[1] = 'x';
                text[n] = '\0';

                for(int i = n - 1; i >= 2; i--, value >>= 4) text[i] = "0123456789abcdef"[value & 0xF];

                spec as_string      = sp;
                as_string.precision = -1;
                format_string(&out, text, &as_string);
                break;
            }
            case 'c':
                if(!sp.left) emit_repeated(&out, ' ', sp.width - 1);

                emit(&out, (char)va_arg(ap, int));

                if(sp.left) emit_repeated(&out, ' ', sp.width - 1);

                break;
            case 's':
                format_string(&out, va_arg(ap, const char *), &sp);
                break;
            case '%':
                emit(&out, '%');
                break;
            default:
                // Unknown or incomplete conversion: print it unchanged.
                while(start < format) emit(&out, *start++);

                break;
        }
    }

    va_end(ap);

    return out.count;
}

int base_format(base_format_sink sink, void *context, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    int n = base_vformat(sink, context, format, args);
    va_end(args);

    return n;
}

/** Destination of base_vsnprintf(). */
typedef struct
{
    char  *buffer;
    size_t size;
    size_t used;
} buffer_sink;

static void buffer_put(void *context, char c)
{
    buffer_sink *b = context;

    if(b->used + 1 < b->size) b->buffer[b->used] = c;

    b->used++;
}

int base_vsnprintf(char *buffer, size_t size, const char *format, va_list args)
{
    buffer_sink b = {buffer, size, 0};
    int         n = base_vformat(buffer_put, &b, format, args);

    if(size) buffer[b.used < size ? b.used : size - 1] = '\0';

    return n;
}

int base_snprintf(char *buffer, size_t size, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    int n = base_vsnprintf(buffer, size, format, args);
    va_end(args);

    return n;
}
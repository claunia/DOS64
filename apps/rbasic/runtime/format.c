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
 * @brief Numbers as text and text as numbers, as QBasic shows and reads them (D321).
 *
 * Decimal digits come from the C library's correctly rounded conversion (%e), which gives the digits QBasic shows.
 */

#include "runtime/format.h"

#include "common/errors.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Decimal digits */

#define DIGITS_MAX 24

/** A number's decimal digits: |v| = 0.d1d2...dn * 10^dp, or zero. */
typedef struct
{
    char digits[DIGITS_MAX];
    int  n;    ///< How many digits; 0 for zero.
    int  dp;   ///< Where the decimal point is, counted from the first digit.
    bool neg;  ///< Whether the number is negative.
} decimal;

/** |v|'s first prec significant digits, correctly rounded; v is finite. */
static void float_digits(double v, int prec, decimal *d)
{
    d->neg = v < 0;
    d->n   = 0;
    d->dp  = 0;
    if(v == 0) return;
    char text[64];
    snprintf(text, sizeof(text), "%.*e", prec - 1, fabs(v));
    char *p = text;
    for(; *p != 'e'; p++)
        if(*p >= '0' && *p <= '9') d->digits[d->n++] = *p;
    d->dp = atoi(p + 1) + 1;
}

static void integer_digits(long v, decimal *d)
{
    d->neg = v < 0;
    d->n   = 0;
    d->dp  = 0;
    if(v == 0) return;
    char text[24];
    int  len = snprintf(text, sizeof(text), "%lu", v < 0 ? 0UL - (unsigned long)v : (unsigned long)v);
    memcpy(d->digits, text, (size_t)len);
    d->n  = len;
    d->dp = len;
}

static void strip_zeros(decimal *d)
{
    while(d->n > 0 && d->digits[d->n - 1] == '0') d->n--;
}

/** The digit at a position, counted from the first, 0 beyond the digits and before them. */
static char digit_at(const decimal *d, int i) { return i >= 0 && i < d->n ? d->digits[i] : '0'; }

/** Rounds to the first keep digits, half away from zero, as PRINT USING does. */
static void round_digits(decimal *d, int keep)
{
    if(keep >= d->n) return;
    if(keep < 0)
    {
        d->n = 0;
        return;
    }
    bool up = d->digits[keep] >= '5';
    d->n    = keep;
    if(!up)
    {
        strip_zeros(d);
        return;
    }
    int i = keep - 1;
    while(i >= 0 && d->digits[i] == '9') i--;
    if(i < 0)
    {
        d->digits[0] = '1';
        d->n         = 1;
        d->dp++;
        return;
    }
    d->digits[i]++;
    d->n = i + 1;
}

/* STR$ */

static size_t special_text(double v, char *text)
{
    const char *name;
    if(isinf(v))
        name = "1.#INF";
    else
    {
        uint64_t bits;
        memcpy(&bits, &v, sizeof(bits));
        name = signbit(v) && (bits & 0xFFFFFFFFFFFFFULL) == 0x8000000000000ULL ? "1.#IND" : "1.#NAN";
    }
    return (size_t)snprintf(text, RBRT_NUMBER_TEXT_MAX, "%c%s", signbit(v) ? '-' : ' ', name);
}

/** A number's value as it is shown: a SINGLE rounded to SINGLE. */
static int shown_value(rbrt_num n, double *v)
{
    *v = rbrt_value(n);
    if(n.type != RB_SINGLE || !isfinite(*v)) return RB_OK;
    rb_single s;
    int       err = rbrt_to_single(*v, &s);
    *v            = s;
    return err;
}

static size_t number_text(rbrt_num n, double v, char *text);

int rbrt_number_text(rbrt_num n, char *text, size_t *len)
{
    double v;
    int    err = shown_value(n, &v);
    if(err) return err;
    *len = number_text(n, v, text);
    return RB_OK;
}

static size_t number_text(rbrt_num n, double v, char *text)
{
    if(n.type == RB_INTEGER || n.type == RB_LONG) return (size_t)snprintf(text, RBRT_NUMBER_TEXT_MAX, "% ld", (long)v);
    if(!isfinite(v)) return special_text(v, text);
    size_t pos  = 0;
    text[pos++] = v < 0 ? '-' : ' ';
    if(v == 0)
    {
        text[pos++] = '0';
        text[pos]   = 0;
        return pos;
    }
    int     prec = n.type == RB_SINGLE ? 7 : 16;
    decimal d;
    float_digits(v, prec, &d);
    strip_zeros(&d);
    if((d.dp > 0 && d.dp <= prec) || (d.dp <= 0 && d.n - d.dp <= prec))
    {
        if(d.dp > 0)
        {
            for(int i = 0; i < d.dp; i++) text[pos++] = digit_at(&d, i);
            if(d.n > d.dp) text[pos++] = '.';
            for(int i = d.dp; i < d.n; i++) text[pos++] = d.digits[i];
        }
        else
        {
            text[pos++] = '.';
            for(int i = d.dp; i < d.n; i++) text[pos++] = digit_at(&d, i);
        }
        text[pos] = 0;
        return pos;
    }
    text[pos++] = d.digits[0];
    if(d.n > 1) text[pos++] = '.';
    for(int i = 1; i < d.n; i++) text[pos++] = d.digits[i];
    int e = d.dp - 1;
    pos += (size_t)snprintf(text + pos, RBRT_NUMBER_TEXT_MAX - pos, "%c%c%02d", n.type == RB_SINGLE ? 'E' : 'D',
                            e < 0 ? '-' : '+', abs(e));
    return pos;
}

/* VAL and INPUT */

static bool is_blank(uint8_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

/** A digit's value in base 2^bits (8 or 16), or -1. */
static int radix_digit(uint8_t c, unsigned bits)
{
    int digit;
    if(c >= '0' && c <= '9')
        digit = c - '0';
    else if(c >= 'A' && c <= 'F')
        digit = c - 'A' + 10;
    else if(c >= 'a' && c <= 'f')
        digit = c - 'a' + 10;
    else
        return -1;
    return digit < (1 << bits) ? digit : -1;
}

/** &H and &O numbers, from the character after the &. */
static int parse_radix(const uint8_t *s, size_t len, size_t i, rb_double *out, size_t *end)
{
    unsigned bits;
    if(i < len && (s[i] == 'H' || s[i] == 'h'))
    {
        bits = 4;
        i++;
    }
    else if(i < len && (s[i] == 'O' || s[i] == 'o'))
    {
        bits = 3;
        i++;
    }
    else if(i < len && s[i] >= '0' && s[i] <= '7')
        bits = 3;
    else
    {
        *out = 0;
        *end = i;
        return RB_OK;
    }
    bool neg = false;
    if(i < len && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
    uint32_t value = 0;
    while(i < len)
    {
        int digit = radix_digit(s[i], bits);
        if(digit < 0) break;
        i++;
        if((value >> (32 - bits)) != 0)
        {
            // QBasic's result when a digit does not fit in 32 bits: the low 16 bits are shifted, the high 16 kept,
            // and the digit and those after it are dropped.
            value = (value & 0xFFFF0000u) | ((value << bits) & 0xFFFFu);
            while(i < len && radix_digit(s[i], bits) >= 0) i++;
            break;
        }
        value = (value << bits) | (uint32_t)digit;
    }
    double result;
    if(i < len && s[i] == '&')
    {
        result = (int32_t)value;
        i++;
    }
    else if(i < len && s[i] == '%')
    {
        if(value > 0xFFFFu) return RB_ERR_TYPE_MISMATCH;
        result = (int16_t)value;
        i++;
    }
    else
        result = value <= 0xFFFFu ? (double)(int16_t)value : (double)(int32_t)value;
    *out = neg ? -result : result;
    *end = i;
    return RB_OK;
}

/** Reads a number as VAL does; end is where it stopped. */
static int parse_number(const uint8_t *s, size_t len, rb_double *out, size_t *end)
{
    size_t i = 0;
    while(i < len && is_blank(s[i])) i++;
    if(i < len && s[i] == '&') return parse_radix(s, len, i + 1, out, end);

    char   text[400];
    size_t t = 0;
    if(i < len && (s[i] == '-' || s[i] == '+'))
    {
        text[t++] = (char)s[i++];
        while(i < len && is_blank(s[i])) i++;
        if(i < len && s[i] == '&') return RB_ERR_TYPE_MISMATCH;
    }
    bool mantissa = false, point = false;
    for(; i < len; i++)
    {
        uint8_t c = s[i];
        if(is_blank(c)) continue;
        if(c >= '0' && c <= '9')
        {
            if(t < 300) text[t++] = (char)c;
            mantissa = true;
        }
        else if(c == '.' && !point)
        {
            if(t < 300) text[t++] = '.';
            point = true;
        }
        else
            break;
    }
    bool zero = !mantissa;
    if(i < len && strchr("EeDd", s[i]) != NULL && s[i] != 0)
    {
        i++;
        text[t++] = 'e';
        while(i < len && is_blank(s[i])) i++;
        if(i < len && (s[i] == '-' || s[i] == '+')) text[t++] = (char)s[i++];
        bool exponent = false;
        for(; i < len; i++)
        {
            uint8_t c = s[i];
            if(is_blank(c)) continue;
            if(c < '0' || c > '9') break;
            if(t < sizeof(text) - 1) text[t++] = (char)c;
            exponent = true;
        }
        if(!exponent) zero = true;
    }
    *end = i;
    if(zero)
    {
        *out = 0;
        return RB_OK;
    }
    text[t]  = 0;
    double v = strtod(text, NULL);
    if(isinf(v)) return RB_ERR_OVERFLOW;
    *out = v == 0 ? 0.0 : v;
    return RB_OK;
}

int rbrt_val(const uint8_t *s, size_t len, rb_double *out)
{
    size_t end;
    return parse_number(s, len, out, &end);
}

int rbrt_input_number(const uint8_t *s, size_t len, rb_type type, rbrt_num *out)
{
    rb_double v;
    size_t    end;
    int       err = parse_number(s, len, &v, &end);
    if(err == RB_ERR_TYPE_MISMATCH) return RBRT_REDO;
    if(err) return err;
    while(end < len && is_blank(s[end])) end++;
    if(end < len) return RBRT_REDO;
    return rbrt_convert(rbrt_double(v), type, out);
}

/* HEX$ and OCT$ */

static int radix_text(rbrt_num n, const char *format, char *text)
{
    unsigned long value;
    if(n.type == RB_INTEGER)
        value = (uint16_t)n.i;
    else
    {
        rbrt_num l;
        int      err = rbrt_convert(n, RB_LONG, &l);
        if(err) return err;
        value = (uint32_t)l.l;
    }
    snprintf(text, RBRT_NUMBER_TEXT_MAX, format, value);
    return RB_OK;
}

int rbrt_hex(rbrt_num n, char *text) { return radix_text(n, "%lX", text); }

int rbrt_oct(rbrt_num n, char *text) { return radix_text(n, "%lo", text); }

/* PRINT USING */

/** Collects characters and hands them to a sink in pieces. */
typedef struct
{
    const rbrt_sink *sink;
    uint8_t          buffer[128];
    size_t           n;
} emitter;

static void flush(emitter *e)
{
    if(e->n > 0) e->sink->write(e->sink->context, e->buffer, e->n);
    e->n = 0;
}

static void put(emitter *e, uint8_t c)
{
    if(e->n == sizeof(e->buffer)) flush(e);
    e->buffer[e->n++] = c;
}

static void put_many(emitter *e, uint8_t c, int count)
{
    for(int i = 0; i < count; i++) put(e, c);
}

static void put_text(emitter *e, const uint8_t *s, size_t len)
{
    for(size_t i = 0; i < len; i++) put(e, s[i]);
}

typedef enum
{
    FIELD_FIRST,   ///< !: a string's first character.
    FIELD_ALL,     ///< &: a whole string.
    FIELD_FIXED,   ///< \  \: a string in a fixed width.
    FIELD_NUMBER,  ///< A number's field.
} field_kind;

typedef struct
{
    field_kind kind;
    size_t     end;       ///< Where the field ends in the format.
    int        width;     ///< A fixed string field's width.
    int        places;    ///< Digits before the point, with the commas' places and the extra ones of ** and $$.
    int        decimals;  ///< Digits after the point.
    int        exponent;  ///< 0, or the number of ^: 4 or 5.
    bool       point;     ///< Whether the field has a decimal point.
    bool       comma;     ///< Whether thousands are separated by commas.
    bool       dollar;    ///< $$ or **$: a dollar sign before the number.
    bool       star;      ///< ** or **$: leading places filled with *.
    bool       plus;      ///< A leading +: the sign is always shown, before the number.
    char       trail;     ///< '-' or '+' after the field, the sign shown there; 0 for none.
} field;

static uint8_t at(const rbrt_using *u, size_t i) { return i < u->len ? u->format[i] : 0; }

static bool starts_number(const rbrt_using *u, size_t i)
{
    uint8_t c = at(u, i), next = at(u, i + 1);
    return c == '#' || (c == '.' && next == '#') || (c == '$' && next == '$') || (c == '*' && next == '*');
}

static bool parse_field(const rbrt_using *u, size_t p, field *f)
{
    memset(f, 0, sizeof(*f));
    uint8_t c = at(u, p);
    if(c == '!' || c == '&')
    {
        f->kind = c == '!' ? FIELD_FIRST : FIELD_ALL;
        f->end  = p + 1;
        return true;
    }
    if(c == '\\')
    {
        size_t q = p + 1;
        while(at(u, q) == ' ') q++;
        if(at(u, q) != '\\') return false;
        f->kind  = FIELD_FIXED;
        f->width = (int)(q - p + 1);
        f->end   = q + 1;
        return true;
    }
    size_t q = p;
    if(c == '+' && starts_number(u, p + 1))
    {
        f->plus = true;
        q++;
    }
    else if(!starts_number(u, p))
        return false;
    f->kind = FIELD_NUMBER;
    if(at(u, q) == '*' && at(u, q + 1) == '*')
    {
        f->star = true;
        f->places += 2;
        q += 2;
        if(at(u, q) == '$')
        {
            f->dollar = true;
            q++;
        }
    }
    else if(at(u, q) == '$' && at(u, q + 1) == '$')
    {
        f->dollar = true;
        f->places += 1;
        q += 2;
    }
    while(at(u, q) == '#' || at(u, q) == ',')
    {
        if(at(u, q) == ',') f->comma = true;
        f->places++;
        q++;
    }
    if(at(u, q) == '.')
    {
        f->point = true;
        q++;
        while(at(u, q) == '#')
        {
            f->decimals++;
            q++;
        }
    }
    int carets = 0;
    while(at(u, q + (size_t)carets) == '^') carets++;
    if(carets >= 4)
    {
        f->exponent = carets >= 5 ? 5 : 4;
        q += (size_t)f->exponent;
    }
    if(!f->plus && (at(u, q) == '-' || at(u, q) == '+')) f->trail = (char)u->format[q++];
    f->end = q;
    return true;
}

/** Writes the format's text from u->pos up to its next field, which it reads; false at the format's end. */
static bool next_field(rbrt_using *u, emitter *e, field *f)
{
    while(u->pos < u->len)
    {
        uint8_t c = u->format[u->pos];
        if(c == '_')
        {
            if(e) put(e, u->pos + 1 < u->len ? u->format[u->pos + 1] : '_');
            u->pos += u->pos + 1 < u->len ? 2 : 1;
            continue;
        }
        if(parse_field(u, u->pos, f))
        {
            u->pos = f->end;
            return true;
        }
        if(e) put(e, c);
        u->pos++;
    }
    return false;
}

int rbrt_using_begin(rbrt_using *u, const uint8_t *format, size_t len)
{
    u->format    = format;
    u->len       = len;
    u->pos       = 0;
    u->has_field = false;
    if(len == 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    field f;
    u->has_field = next_field(u, NULL, &f);
    u->pos       = 0;
    return RB_OK;
}

/** Writes the text up to the next field, from the format's start again at its end; false when it has no field. */
static bool find_field(rbrt_using *u, emitter *e, field *f)
{
    if(!u->has_field)
    {
        next_field(u, e, f);
        return false;
    }
    while(!next_field(u, e, f)) u->pos = 0;
    return true;
}

static void put_sign(emitter *e, const field *f, bool neg)
{
    if(f->plus)
        put(e, neg ? '-' : '+');
    else if(!f->trail && neg)
        put(e, '-');
}

static void put_trail(emitter *e, const field *f, bool neg)
{
    if(f->trail == '-') put(e, neg ? '-' : ' ');
    if(f->trail == '+') put(e, neg ? '-' : '+');
}

/**
 * Writes the places before the point: the fill, the sign, the dollar sign; digits is the number of digit characters
 * (with commas) that follow, and zero tells whether a lone 0 goes before the point. When they do not fit, it writes %
 * (unless marked already) and no fill.
 */
static void put_lead(emitter *e, const field *f, bool neg, int digits, bool *zero, bool marked)
{
    int sign = !f->plus && !f->trail && neg ? 1 : 0;
    *zero    = digits == 0 && sign + 1 <= f->places;
    int used = sign + digits + (*zero ? 1 : 0);
    if(used > f->places)
    {
        if(!marked) put(e, '%');
    }
    else
    {
        int content = (f->plus || sign ? 1 : 0) + (f->dollar ? 1 : 0) + used - sign;
        put_many(e, f->star ? '*' : ' ', f->places + (f->dollar ? 1 : 0) + (f->plus ? 1 : 0) - content);
    }
    put_sign(e, f, neg);
    if(f->dollar) put(e, '$');
}

static void put_exponent_form(emitter *e, const field *f, const decimal *value, rb_type type, int width, bool marked)
{
    int reserve = !f->plus && !f->trail ? 1 : 0;
    int whole   = f->places - reserve;
    if(whole < 0) whole = 0;
    if(whole == 0 && f->decimals == 0) whole = f->places;
    decimal d        = *value;
    int     exponent = 0;
    if(d.n > 0)
    {
        round_digits(&d, whole + f->decimals);
        exponent = d.dp - whole;
    }
    int  digits = d.n > 0 ? whole : whole > 0 ? 1 : 0;
    bool zero;
    put_lead(e, f, d.neg, digits, &zero, marked);
    if(zero) put(e, '0');
    for(int i = 0; i < digits; i++) put(e, (uint8_t)digit_at(&d, i));
    if(f->point) put(e, '.');
    for(int i = 0; i < f->decimals; i++) put(e, d.n > 0 ? (uint8_t)digit_at(&d, whole + i) : '0');
    put(e, type == RB_DOUBLE ? 'D' : 'E');
    put(e, exponent < 0 ? '-' : '+');
    char text[16];
    int  len = snprintf(text, sizeof(text), "%0*d", width, abs(exponent));
    if(len > width)
    {
        put(e, '%');
        put_text(e, (const uint8_t *)text + len - (width - 1), (size_t)(width - 1));
    }
    else
        put_text(e, (const uint8_t *)text, (size_t)len);
    put_trail(e, f, d.neg);
}

static void put_number(emitter *e, const field *f, rbrt_num n, double v)
{
    if(!isfinite(v))
    {
        char   text[RBRT_NUMBER_TEXT_MAX];
        size_t len = special_text(v, text);
        put_text(e, (const uint8_t *)text + 1, len - 1);
        return;
    }
    decimal d;
    if(n.type == RB_INTEGER || n.type == RB_LONG)
        integer_digits((long)v, &d);
    else
        float_digits(v, 16, &d);
    if(f->exponent)
    {
        put_exponent_form(e, f, &d, n.type, f->exponent - 2, false);
        return;
    }

    decimal r = d;
    round_digits(&r, r.dp + f->decimals);
    int whole  = r.n > 0 && r.dp > 0 ? r.dp : 0;
    int digits = whole + (f->comma && whole > 0 ? (whole - 1) / 3 : 0);
    int sign   = !f->plus && !f->trail && d.neg ? 1 : 0;
    if(sign + digits > f->places + 4)
    {
        // Far too wide for its field: QBasic shows the number in its exponent form instead.
        put(e, '%');
        put_exponent_form(e, f, &d, n.type, 2, true);
        return;
    }
    bool zero;
    put_lead(e, f, d.neg, digits, &zero, false);
    if(zero) put(e, '0');
    for(int i = 0; i < whole; i++)
    {
        put(e, (uint8_t)digit_at(&r, i));
        if(f->comma && i < whole - 1 && (whole - 1 - i) % 3 == 0) put(e, ',');
    }
    if(f->point) put(e, '.');
    for(int i = 0; i < f->decimals; i++) put(e, r.n > 0 ? (uint8_t)digit_at(&r, r.dp + i) : '0');
    put_trail(e, f, d.neg);
}

int rbrt_using_number(rbrt_using *u, rbrt_num n, const rbrt_sink *out)
{
    emitter e = {.sink = out};
    field   f;
    int     err = RB_OK;
    if(!find_field(u, &e, &f))
        err = RB_ERR_ILLEGAL_FUNCTION_CALL;
    else if(f.kind != FIELD_NUMBER)
        err = RB_ERR_TYPE_MISMATCH;
    else
    {
        double v;
        err = shown_value(n, &v);
        if(!err) put_number(&e, &f, n, v);
    }
    flush(&e);
    return err;
}

int rbrt_using_string(rbrt_using *u, const uint8_t *s, size_t len, const rbrt_sink *out)
{
    emitter e = {.sink = out};
    field   f;
    int     err = RB_OK;
    if(!find_field(u, &e, &f))
        err = RB_ERR_ILLEGAL_FUNCTION_CALL;
    else if(f.kind == FIELD_NUMBER)
        err = RB_ERR_TYPE_MISMATCH;
    else if(f.kind == FIELD_FIRST)
        put(&e, len > 0 ? s[0] : ' ');
    else if(f.kind == FIELD_ALL)
        put_text(&e, s, len);
    else
    {
        size_t shown = len < (size_t)f.width ? len : (size_t)f.width;
        put_text(&e, s, shown);
        put_many(&e, ' ', f.width - (int)shown);
    }
    flush(&e);
    return err;
}

void rbrt_using_end(rbrt_using *u, const rbrt_sink *out)
{
    emitter e = {.sink = out};
    field   f;
    next_field(u, &e, &f);
    flush(&e);
}
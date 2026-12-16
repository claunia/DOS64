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
 * @file eval.c
 * @brief 4DOS arithmetic: the expression evaluator of @EVAL, and the numbers IF compares.
 *
 * Values are fixed point, scaled by 10^10, in 128-bit integers; the largest magnitude is just under 10^30, 20
 * digits before the decimal point. Multiplication and division are split so that no step overflows.
 */

#include <ctype.h>
#include <stdint.h>
#include <string.h>

#include <shell/eval.h>

typedef __int128          fixed;
typedef unsigned __int128 ufixed;

#define SCALE ((fixed)10000000000LL)
#define LIMIT ((fixed)100000000000000000LL * 10000000000000LL)  // 10^30, one past the largest magnitude.

static const ufixed integer_limit = (ufixed)10000000000LL * 10000000000LL;  // 10^20

typedef struct
{
    const char       *at;
    const char       *end;
    shell_eval_status status;
} evaluator;

static fixed fail(evaluator *e, shell_eval_status status)
{
    if(e->status == SHELL_EVAL_OK) e->status = status;

    return 0;
}

static fixed check(evaluator *e, fixed value)
{
    if(value >= LIMIT || value <= -LIMIT) return fail(e, SHELL_EVAL_OVERFLOW);

    return value;
}

static ufixed magnitude(fixed value) { return value < 0 ? (ufixed)-value : (ufixed)value; }

static fixed multiply(evaluator *e, fixed a, fixed b)
{
    ufixed x = magnitude(a), y = magnitude(b);
    ufixed xi = x / (ufixed)SCALE, xf = x % (ufixed)SCALE;
    ufixed yi = y / (ufixed)SCALE, yf = y % (ufixed)SCALE;

    if(xi && yi > integer_limit / xi) return fail(e, SHELL_EVAL_OVERFLOW);

    ufixed integer = xi * yi;

    if(integer >= integer_limit) return fail(e, SHELL_EVAL_OVERFLOW);

    ufixed result = integer * (ufixed)SCALE + xi * yf + xf * yi + xf * yf / (ufixed)SCALE;

    if(result >= (ufixed)LIMIT) return fail(e, SHELL_EVAL_OVERFLOW);

    return (a < 0) != (b < 0) ? -(fixed)result : (fixed)result;
}

static fixed divide(evaluator *e, fixed a, fixed b)
{
    if(!b) return fail(e, SHELL_EVAL_DIVIDE);

    ufixed x = magnitude(a), y = magnitude(b);
    ufixed quotient = x / y, rest = x % y, fraction = 0;

    if(quotient >= integer_limit) return fail(e, SHELL_EVAL_OVERFLOW);

    for(int i = 0; i < SHELL_EVAL_DECIMALS; i++)
    {
        rest *= 10;
        fraction = fraction * 10 + rest / y;
        rest %= y;
    }

    fixed result = (fixed)(quotient * (ufixed)SCALE + fraction);

    return (a < 0) != (b < 0) ? -result : result;
}

static void skip_blanks(evaluator *e)
{
    while(e->at < e->end && (*e->at == ' ' || *e->at == '\t')) e->at++;
}

/** Whether the word @p word (an operator such as AND) comes next, ending at something that is not a letter. */
static bool word(evaluator *e, const char *word)
{
    size_t length = strlen(word);

    if((size_t)(e->end - e->at) < length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)e->at[i]) != word[i]) return false;

    if(e->at + length < e->end && isalnum((unsigned char)e->at[length])) return false;

    e->at += length;
    return true;
}

static bool symbol(evaluator *e, const char *text)
{
    size_t length = strlen(text);

    if((size_t)(e->end - e->at) < length || memcmp(e->at, text, length)) return false;

    e->at += length;
    return true;
}

static fixed expression(evaluator *e, int depth);

static fixed number(evaluator *e)
{
    if(e->end - e->at > 2 && e->at[0] == '0' && (e->at[1] == 'x' || e->at[1] == 'X') &&
       isxdigit((unsigned char)e->at[2]))
    {
        ufixed value = 0;

        for(e->at += 2; e->at < e->end && isxdigit((unsigned char)*e->at); e->at++)
        {
            int digit = isdigit((unsigned char)*e->at) ? *e->at - '0' : (tolower((unsigned char)*e->at) - 'a' + 10);

            value = value * 16 + (ufixed)digit;

            if(value >= integer_limit) return fail(e, SHELL_EVAL_OVERFLOW);
        }

        return (fixed)(value * (ufixed)SCALE);
    }

    ufixed integer = 0, fraction = 0;
    int    digits = 0, decimals = 0;

    // Commas may group the digits before the decimal point.
    while(e->at < e->end && (isdigit((unsigned char)*e->at) || (*e->at == ',' && digits)))
    {
        if(*e->at != ',')
        {
            integer = integer * 10 + (ufixed)(*e->at - '0');
            digits++;

            if(integer >= integer_limit) return fail(e, SHELL_EVAL_OVERFLOW);
        }

        e->at++;
    }

    if(e->at < e->end && *e->at == '.')
    {
        for(e->at++; e->at < e->end && isdigit((unsigned char)*e->at); e->at++, digits++)
            if(decimals < SHELL_EVAL_DECIMALS)
            {
                fraction = fraction * 10 + (ufixed)(*e->at - '0');
                decimals++;
            }
    }

    if(!digits) return fail(e, SHELL_EVAL_SYNTAX);

    for(; decimals < SHELL_EVAL_DECIMALS; decimals++) fraction *= 10;

    return (fixed)(integer * (ufixed)SCALE + fraction);
}

static fixed primary(evaluator *e, int depth)
{
    skip_blanks(e);

    if(e->at < e->end && *e->at == '(')
    {
        e->at++;

        fixed value = expression(e, depth + 1);

        skip_blanks(e);

        if(e->at >= e->end || *e->at != ')') return fail(e, SHELL_EVAL_SYNTAX);

        e->at++;
        return value;
    }

    return number(e);
}

static fixed unary(evaluator *e, int depth)
{
    skip_blanks(e);

    if(symbol(e, "-")) return -unary(e, depth);
    if(symbol(e, "+")) return unary(e, depth);

    return primary(e, depth);
}

static fixed power(evaluator *e, int depth)
{
    fixed base = unary(e, depth);

    skip_blanks(e);

    if(!symbol(e, "**")) return base;

    fixed exponent = power(e, depth);

    // The exponent must be a whole number.
    if(exponent % SCALE) return fail(e, SHELL_EVAL_SYNTAX);

    fixed  result = SCALE;
    ufixed count  = magnitude(exponent / SCALE);
    fixed  factor = base;

    while(count && e->status == SHELL_EVAL_OK)
    {
        if(count & 1) result = multiply(e, result, factor);

        count >>= 1;

        if(count) factor = multiply(e, factor, factor);
    }

    return exponent < 0 ? divide(e, SCALE, result) : result;
}

static fixed product(evaluator *e, int depth)
{
    fixed value = power(e, depth);

    for(;;)
    {
        skip_blanks(e);

        if(e->at + 1 < e->end && e->at[0] == '*' && e->at[1] == '*') return value;

        if(symbol(e, "*"))
            value = multiply(e, value, power(e, depth));
        else if(symbol(e, "/"))
            value = divide(e, value, power(e, depth));
        else if(symbol(e, "\\"))
        {
            fixed divisor = power(e, depth);

            if(!divisor) return fail(e, SHELL_EVAL_DIVIDE);

            value = value / divisor * SCALE;
        }
        else if(symbol(e, "%"))
        {
            fixed divisor = power(e, depth);

            if(!divisor) return fail(e, SHELL_EVAL_DIVIDE);

            value %= divisor;
        }
        else
            return value;
    }
}

static fixed sum(evaluator *e, int depth)
{
    fixed value = product(e, depth);

    for(;;)
    {
        skip_blanks(e);

        if(symbol(e, "+"))
            value = check(e, value + product(e, depth));
        else if(symbol(e, "-"))
            value = check(e, value - product(e, depth));
        else
            return value;
    }
}

static fixed expression(evaluator *e, int depth)
{
    if(depth > 64) return fail(e, SHELL_EVAL_SYNTAX);

    fixed value = sum(e, depth);

    for(;;)
    {
        skip_blanks(e);

        int operation;

        if(symbol(e, "<<"))
            operation = '<';
        else if(symbol(e, ">>"))
            operation = '>';
        else if(word(e, "AND") || symbol(e, "&"))
            operation = '&';
        else if(word(e, "XOR") || symbol(e, "^"))
            operation = '^';
        else if(word(e, "OR") || symbol(e, "|"))
            operation = '|';
        else
            return value;

        int64_t left = (int64_t)(value / SCALE), right = (int64_t)(sum(e, depth) / SCALE);

        switch(operation)
        {
            case '<':
                left = right >= 64 || right < 0 ? 0 : (int64_t)((uint64_t)left << right);
                break;
            case '>':
                left = right >= 64 || right < 0 ? (left < 0 ? -1 : 0) : left >> right;
                break;
            case '&':
                left &= right;
                break;
            case '^':
                left ^= right;
                break;
            default:
                left |= right;
                break;
        }

        value = check(e, (fixed)left * SCALE);
    }
}

/** Writes @p value with at least @p low and at most @p high decimals. */
static shell_eval_status format(fixed value, unsigned low, unsigned high, char *out, size_t size)
{
    if(high > SHELL_EVAL_DECIMALS) high = SHELL_EVAL_DECIMALS;
    if(low > high) low = high;

    ufixed drop = 1;

    for(unsigned i = high; i < SHELL_EVAL_DECIMALS; i++) drop *= 10;

    ufixed x = magnitude(value);

    // Rounded half away from zero.
    x = (x + drop / 2) / drop * drop;

    char   digits[64];
    size_t n       = 0;
    ufixed integer = x / (ufixed)SCALE, fraction = x % (ufixed)SCALE;

    do
    {
        digits[n++] = (char)('0' + (int)(integer % 10));
        integer /= 10;
    } while(integer);

    char   text[80];
    size_t length = 0;

    if(value < 0 && x) text[length++] = '-';

    while(n) text[length++] = digits[--n];

    char decimals[SHELL_EVAL_DECIMALS];

    for(int i = SHELL_EVAL_DECIMALS - 1; i >= 0; i--)
    {
        decimals[i] = (char)('0' + (int)(fraction % 10));
        fraction /= 10;
    }

    unsigned shown = high;

    while(shown > low && decimals[shown - 1] == '0') shown--;

    if(shown)
    {
        text[length++] = '.';
        memcpy(text + length, decimals, shown);
        length += shown;
    }

    if(length >= size) return SHELL_EVAL_TOO_LONG;

    memcpy(out, text, length);
    out[length] = '\0';

    return SHELL_EVAL_OK;
}

/** Reads the =x.y precision at the end of @p expression, shortening @p length to leave it out. */
static void precision(const char *expression, size_t *length, unsigned *low, unsigned *high)
{
    const char *equals = memchr(expression, '=', *length);

    if(!equals) return;

    const char *at = equals + 1, *end = expression + *length;
    bool        has_low = false, has_high = false;
    unsigned    x = 0, y = 0;

    while(at < end && *at == ' ') at++;

    while(at < end && isdigit((unsigned char)*at))
    {
        x       = x * 10 + (unsigned)(*at++ - '0');
        has_low = true;
    }

    if(at < end && (*at == '.' || *at == ','))
        for(at++; at < end && isdigit((unsigned char)*at); has_high = true) y = y * 10 + (unsigned)(*at++ - '0');

    if(has_low) *low = x;

    if(has_high)
        *high = y;
    else if(has_low)
        *high = x;

    if(*low > *high) *low = 0;

    *length = (size_t)(equals - expression);
}

shell_eval_status shell_eval(const char *expression_text, size_t length, unsigned min_decimals, unsigned max_decimals,
                             char *out, size_t size)
{
    precision(expression_text, &length, &min_decimals, &max_decimals);

    evaluator e     = {expression_text, expression_text + length, SHELL_EVAL_OK};
    fixed     value = expression(&e, 0);

    skip_blanks(&e);

    if(e.status == SHELL_EVAL_OK && e.at != e.end) e.status = SHELL_EVAL_SYNTAX;
    if(e.status != SHELL_EVAL_OK) return e.status;

    return format(value, min_decimals, max_decimals, out, size);
}

bool shell_is_number(const char *text, size_t length)
{
    size_t i = 0, digits = 0, points = 0;

    if(i < length && (text[i] == '+' || text[i] == '-')) i++;

    for(; i < length; i++)
        if(isdigit((unsigned char)text[i]))
            digits++;
        else if(text[i] == '.' && !points)
            points++;
        else
            return false;

    return digits > 0;
}

int shell_number_compare(const char *a, size_t a_length, const char *b, size_t b_length)
{
    evaluator x = {a, a + a_length, SHELL_EVAL_OK}, y = {b, b + b_length, SHELL_EVAL_OK};
    fixed     left = unary(&x, 0), right = unary(&y, 0);

    return left < right ? -1 : left > right;
}
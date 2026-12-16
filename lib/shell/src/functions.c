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
 * @file functions.c
 * @brief 4DOS's variable functions that need nothing from the system: strings, numbers and dates.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/eval.h>
#include <shell/functions.h>
#include <shell/select.h>

#define MAX_ARGUMENTS 32

static const char *const day_names[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

typedef struct
{
    char  *out;
    size_t size, used;
    bool   fits;
} writer;

static void put(writer *w, const char *text, size_t length)
{
    if(w->used + length >= w->size)
    {
        w->fits = false;
        length  = w->size > w->used + 1 ? w->size - w->used - 1 : 0;
    }

    memcpy(w->out + w->used, text, length);
    w->used += length;
    w->out[w->used] = '\0';
}

static void put_text(writer *w, const char *text) { put(w, text, strlen(text)); }

static void put_number(writer *w, long long value)
{
    char text[32];

    snprintf(text, sizeof(text), "%lld", value);
    put_text(w, text);
}

/** The arguments, split at commas outside quotes, in @p storage. The last ones may be joined again with rest(). */
typedef struct
{
    char  *argv[MAX_ARGUMENTS];
    int    argc;
    char   storage[2048];
    char   original[2048];
    size_t offsets[MAX_ARGUMENTS];
} arguments;

static bool split(const char *text, arguments *a)
{
    size_t length = strlen(text);

    if(length >= sizeof(a->storage)) return false;

    memcpy(a->storage, text, length + 1);
    memcpy(a->original, text, length + 1);
    a->argc       = 1;
    a->argv[0]    = a->storage;
    a->offsets[0] = 0;

    char quote = 0;

    for(size_t i = 0; i < length; i++)
    {
        char c = a->storage[i];

        if(quote)
        {
            if(c == quote) quote = 0;
        }
        else if(c == '"' || c == '`')
            quote = c;
        else if(c == ',' && a->argc < MAX_ARGUMENTS)
        {
            a->storage[i]       = '\0';
            a->offsets[a->argc] = i + 1;
            a->argv[a->argc++]  = a->storage + i + 1;
        }
    }

    return true;
}

/** The arguments from @p first on, as they were given, commas and all. */
static const char *rest(const arguments *a, int first)
{ return first < a->argc ? a->original + a->offsets[first] : ""; }

static bool number(const char *text, long long *value)
{
    char *end;

    while(*text == ' ' || *text == '\t') text++;

    if(!*text) return false;

    *value = strtoll(text, &end, 10);

    while(*end == ' ' || *end == '\t') end++;

    return !*end;
}

/** A quoted separator list as the first argument: its characters, without the quotes. */
static bool separators(const arguments *a, char *out, size_t size)
{
    const char *first = a->argv[0];
    size_t      n     = strlen(first);

    if(a->argc < 2 || n < 2 || first[0] != '"' || first[n - 1] != '"') return false;

    snprintf(out, size, "%.*s", (int)(n - 2), first + 1);

    return true;
}

// ----- Words and fields

/** The words of @p text, at runs of separators (@p merge) or at each one; where each starts and ends. */
static int words(const char *text, const char *separators, bool merge, size_t *starts, size_t *ends, int max)
{
    int    count  = 0;
    size_t length = strlen(text), i = 0;

    if(merge)
    {
        while(i < length && count < max)
        {
            while(i < length && strchr(separators, text[i])) i++;

            if(i >= length) break;

            starts[count] = i;

            while(i < length && !strchr(separators, text[i])) i++;

            ends[count++] = i;
        }

        return count;
    }

    starts[0] = 0;

    for(i = 0; i <= length && count < max; i++)
        if(i == length || strchr(separators, text[i]))
        {
            ends[count++] = i;

            if(count < max) starts[count] = i + 1;
        }

    return count;
}

/** @WORD and @FIELD: ["sep",]n,string. */
static shell_function_status nth_word(const arguments *a, bool merge, writer *w)
{
    char sep[64] = " \t,";
    int  at      = 0;

    if(separators(a, sep, sizeof(sep))) at = 1;

    if(at + 1 >= a->argc) return SHELL_FUNCTION_SYNTAX;

    const char *index = a->argv[at];

    while(*index == ' ') index++;

    bool      from_end = *index == '-';
    long long n;

    if(!number(from_end ? index + 1 : index, &n) || n < 0) return SHELL_FUNCTION_SYNTAX;

    const char *text = rest(a, at + 1);
    size_t      starts[512], ends[512];
    int         count = words(text, sep, merge, starts, ends, 512);
    long long   which = from_end ? count - 1 - n : n;

    if(which >= 0 && which < count) put(w, text + starts[which], ends[which] - starts[which]);

    return SHELL_FUNCTION_OK;
}

// ----- Dates

long long shell_days(int year, int month, int day)
{
    year -= month <= 2;

    long long era = (year >= 0 ? year : year - 399) / 400;
    long long yoe = year - era * 400;
    long long doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;

    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void from_days(long long days, int *year, int *month, int *day)
{
    days += 719468;

    long long era = (days >= 0 ? days : days - 146096) / 146097;
    long long doe = days - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp  = (5 * doy + 2) / 153;

    *day   = (int)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year  = (int)(yoe + era * 400 + (*month <= 2));
}

int  shell_date_order;
char shell_date_separator;

bool shell_parse_date(const char *text, int *year, int *month, int *day)
{
    long parts[3];
    int  digits[3];
    int  n = 0;

    while(*text == ' ') text++;

    while(n < 3)
    {
        const char *start = text;
        char       *end;

        parts[n] = strtol(text, &end, 10);

        if(end == start || parts[n] < 0) return false;

        digits[n++] = (int)(end - start);
        text        = end;

        if(n < 3 && *text != '-' && *text != '/' && *text != '.') return false;
        if(n < 3) text++;
    }

    while(*text == ' ') text++;

    if(*text) return false;

    long y, m, d;

    if(digits[0] == 4 && parts[0] > 1900)
    {
        y = parts[0];
        m = parts[1];
        d = parts[2];
    }
    else
    {
        // The country's order: month, day, year; day, month, year; or year, month, day.
        int order = shell_date_order == 1 ? 1 : shell_date_order == 2 ? 2 : 0;
        int yi    = order == 2 ? 0 : 2;

        m = parts[order == 0 ? 0 : 1];
        d = parts[order == 0 ? 1 : order == 1 ? 0 : 2];
        y = parts[yi];

        if(digits[yi] <= 2) y += y >= 80 ? 1900 : 2000;
    }

    if(m < 1 || m > 12 || d < 1 || d > 31) return false;

    // The day must be in the month.
    int days_in =
        (int)(shell_days((int)(m == 12 ? y + 1 : y), m == 12 ? 1 : (int)m + 1, 1) - shell_days((int)y, (int)m, 1));

    if(d > days_in) return false;

    *year  = (int)y;
    *month = (int)m;
    *day   = (int)d;

    return true;
}

static bool parse_time(const char *text, long *seconds)
{
    long parts[3] = {0, 0, 0};
    int  n        = 0;

    while(*text == ' ') text++;

    while(n < 3)
    {
        char *end;

        parts[n] = strtol(text, &end, 10);

        if(end == text || parts[n] < 0) return false;

        n++;
        text = end;

        if(*text != ':') break;

        text++;
    }

    while(*text == ' ') text++;

    if(*text || parts[0] > 23 || parts[1] > 59 || parts[2] > 59) return false;

    *seconds = parts[0] * 3600 + parts[1] * 60 + parts[2];

    return true;
}

// ----- Numbers

/** Whether @p text is numeric as @NUMERIC takes it: digits, signs, commas and one decimal point. */
static bool numeric(const char *text)
{
    bool digit = false, point = false;

    if(*text == '.' && !isdigit((unsigned char)text[1])) return false;

    for(; *text; text++)
        if(isdigit((unsigned char)*text))
            digit = true;
        else if(*text == '.')
        {
            if(point) return false;

            point = true;
        }
        else if(*text != '+' && *text != '-' && *text != ',')
            return false;

    return digit;
}

static shell_function_status evaluate(const char *expression, const shell_function_options *options, writer *w)
{
    char              result[128];
    shell_eval_status status =
        shell_eval(expression, strlen(expression), options->eval_min, options->eval_max, result, sizeof(result));

    switch(status)
    {
        case SHELL_EVAL_OK:
            put_text(w, result);
            return SHELL_FUNCTION_OK;
        case SHELL_EVAL_DIVIDE:
            return SHELL_FUNCTION_DIVIDE;
        case SHELL_EVAL_OVERFLOW:
            return SHELL_FUNCTION_OVERFLOW;
        default:
            return SHELL_FUNCTION_SYNTAX;
    }
}

static bool named(const char *name, size_t length, const char *wanted)
{
    if(strlen(wanted) != length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)name[i]) != wanted[i]) return false;

    return true;
}

shell_function_status shell_function(const char *name, size_t length, const char *text,
                                     const shell_function_options *options, char *out, size_t size)
{
    arguments *a = malloc(sizeof(arguments));
    writer     w = {out, size, 0, size > 0};
    long long  n, m;
    int        year, month, day;

    shell_function_status status = SHELL_FUNCTION_OK;

    if(!size) return SHELL_FUNCTION_TOO_LONG;

    out[0] = '\0';

    if(!a) return SHELL_FUNCTION_TOO_LONG;

    if(!split(text, a))
    {
        free(a);
        return SHELL_FUNCTION_TOO_LONG;
    }

#define IS(x) named(name, length, x)
#define NEED(count)                         \
    do                                      \
    {                                       \
        if(a->argc < (count))               \
        {                                   \
            status = SHELL_FUNCTION_SYNTAX; \
            goto done;                      \
        }                                   \
    } while(0)

    // ----- Strings
    if(IS("LEN"))
        put_number(&w, (long long)strlen(text));
    else if(IS("UPPER") || IS("LOWER"))
    {
        for(const char *p = text; *p; p++)
        {
            char c = (char)(IS("UPPER") ? toupper((unsigned char)*p) : tolower((unsigned char)*p));

            put(&w, &c, 1);
        }
    }
    else if(IS("TRIM"))
    {
        const char *start = text, *end = text + strlen(text);

        while(*start == ' ' || *start == '\t') start++;
        while(end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;

        put(&w, start, (size_t)(end - start));
    }
    else if(IS("LEFT") || IS("RIGHT"))
    {
        NEED(2);

        if(!number(a->argv[0], &n))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        const char *string = rest(a, 1);
        long long   total  = (long long)strlen(string);
        long long   take   = n >= 0 ? (n > total ? total : n) : (total + n > 0 ? total + n : 0);

        // A negative count leaves that many off the other end.
        if(IS("LEFT"))
            put(&w, string, (size_t)take);
        else
            put(&w, string + total - take, (size_t)take);
    }
    else if(IS("INSTR") || IS("SUBSTR"))
    {
        // @INSTR[start,length,string], the length may be left empty; @SUBSTR[string,start,length].
        NEED(2);

        bool        instr      = IS("INSTR");
        const char *string     = instr ? (a->argc > 2 ? rest(a, 2) : rest(a, 1)) : a->argv[0];
        const char *from       = instr ? a->argv[0] : a->argv[1];
        const char *count_text = instr ? (a->argc > 2 ? a->argv[1] : "") : (a->argc > 2 ? a->argv[2] : "");
        long long   start, count;
        bool        has_count = count_text[strspn(count_text, " ")] != '\0';

        if(!number(from, &start) || (has_count && !number(count_text, &count)) || start < 0)
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        long long total = (long long)strlen(string), begin = start;

        // A negative length counts from the right: the last character is 0.
        if(has_count && count < 0)
        {
            count = -count;
            begin = total - 1 - start;
        }

        if(!has_count) count = total - begin;
        if(begin < 0) begin = 0;

        if(begin < total)
        {
            if(begin + count > total) count = total - begin;
            if(count > 0) put(&w, string + begin, (size_t)count);
        }
    }
    else if(IS("INDEX"))
    {
        NEED(2);

        const char *haystack = a->argv[0], *needle = a->argv[1];
        long long   which = 1;

        if(a->argc > 2 && !number(a->argv[2], &which))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        size_t    needle_length = strlen(needle);
        long long found = 0, position = -1;
        long long total = (long long)strlen(haystack);

        if(needle_length)
        {
            if(which >= 0)
            {
                for(long long i = 0; i + (long long)needle_length <= total; i++)
                    if(!strncmp(haystack + i, needle, needle_length) && ++found == which)
                    {
                        position = i;
                        break;
                    }
            }
            else
                for(long long i = total - (long long)needle_length; i >= 0; i--)
                    if(!strncmp(haystack + i, needle, needle_length) && ++found == -which)
                    {
                        position = i;
                        break;
                    }
        }

        // An offset of 0 counts the matches.
        put_number(&w, which == 0 ? found : position);
    }
    else if(IS("INSERT"))
    {
        NEED(3);

        const char *into  = rest(a, 2);
        long long   total = (long long)strlen(into);

        if(!number(a->argv[0], &n) || n < 0)
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        if(n > total) n = total;

        put(&w, into, (size_t)n);
        put_text(&w, a->argv[1]);
        put_text(&w, into + n);
    }
    else if(IS("REPLACE"))
    {
        NEED(3);

        const char *from = a->argv[0], *to = a->argv[1], *within = rest(a, 2);
        size_t      from_length = strlen(from);

        for(const char *p = within; *p;)
            if(from_length && !strncmp(p, from, from_length))
            {
                put_text(&w, to);
                p += from_length;
            }
            else
                put(&w, p++, 1);
    }
    else if(IS("STRIP"))
    {
        NEED(2);

        char chars[256];

        snprintf(chars, sizeof(chars), "%s", a->argv[0]);

        // Quotes around the characters let them hold a comma.
        size_t cn = strlen(chars);

        if(cn >= 2 && chars[0] == '"' && chars[cn - 1] == '"')
        {
            memmove(chars, chars + 1, cn - 2);
            chars[cn - 2] = '\0';
        }

        for(const char *p = rest(a, 1); *p; p++)
            if(!strchr(chars, *p)) put(&w, p, 1);
    }
    else if(IS("REPEAT"))
    {
        NEED(2);

        if(!number(a->argv[1], &n) || n < 0 || !a->argv[0][0])
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        for(long long i = 0; i < n && w.fits; i++) put(&w, a->argv[0], 1);
    }
    else if(IS("FORMAT"))
    {
        NEED(2);

        const char *spec  = a->argv[0];
        bool        left  = *spec == '-';
        bool        zeros = false;
        long long   least = 0, most = -1;

        if(left) spec++;
        if(*spec == '0') zeros = true;

        least = strtoll(spec, (char **)&spec, 10);

        if(*spec == '.') most = strtoll(spec + 1, (char **)&spec, 10);

        const char *string = rest(a, 1);
        long long   total  = (long long)strlen(string);

        if(most >= 0 && total > most) total = most;

        long long pad  = least > total ? least - total : 0;
        char      fill = zeros ? '0' : ' ';

        if(!left)
            for(long long i = 0; i < pad; i++) put(&w, &fill, 1);

        put(&w, string, (size_t)total);

        if(left)
            for(long long i = 0; i < pad; i++) put(&w, &fill, 1);
    }
    else if(IS("WORD"))
        status = nth_word(a, true, &w);
    else if(IS("FIELD"))
        status = nth_word(a, false, &w);
    else if(IS("WORDS"))
    {
        char   sep[64] = " \t,";
        size_t starts[512], ends[512];

        put_number(&w, words(separators(a, sep, sizeof(sep)) ? rest(a, 1) : text, sep, true, starts, ends, 512));
    }
    else if(IS("CAPS"))
    {
        char        sep[64] = " \t";
        const char *string  = separators(a, sep, sizeof(sep)) ? rest(a, 1) : text;
        bool        start   = true;

        for(const char *p = string; *p; p++)
        {
            char c = start ? (char)toupper((unsigned char)*p) : *p;

            put(&w, &c, 1);
            start = strchr(sep, *p) != NULL;
        }
    }
    else if(IS("ASCII"))
    {
        for(const char *p = text; *p; p++)
        {
            char code[8];

            snprintf(code, sizeof(code), "%s%u", p == text ? "" : " ", (unsigned char)*p);
            put_text(&w, code);
        }
    }
    else if(IS("CHAR"))
    {
        for(const char *p = text; *p;)
        {
            char *end;
            long  code = strtol(p, &end, 10);

            if(end == p)
            {
                if(*p == ' ' || *p == ',')
                {
                    p++;
                    continue;
                }

                status = SHELL_FUNCTION_SYNTAX;
                break;
            }

            char c = (char)code;

            put(&w, &c, 1);
            p = end;
        }
    }
    else if(IS("WILD"))
    {
        NEED(2);
        put_text(&w, shell_wildcard(a->argv[1], a->argv[0]) ? "1" : "0");
    }
    // ----- Numbers
    else if(IS("EVAL"))
        status = evaluate(text, options, &w);
    else if(IS("INC") || IS("DEC"))
    {
        char expression[600];

        snprintf(expression, sizeof(expression), "(%s) %s 1", text, IS("INC") ? "+" : "-");
        status = evaluate(expression, options, &w);
    }
    else if(IS("ABS") || IS("INT") || IS("DECIMAL"))
    {
        const char *p = text;

        while(*p == ' ') p++;

        if(!shell_is_number(p, strlen(p)))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        const char *point = strchr(p, '.');

        if(IS("ABS"))
            put_text(&w, *p == '-' || *p == '+' ? p + 1 : p);
        else if(IS("INT"))
        {
            size_t count = point ? (size_t)(point - p) : strlen(p);

            put(&w, p, count);

            if(!count || (count == 1 && (*p == '-' || *p == '+'))) put_text(&w, "0");
        }
        else
            put_text(&w, point && point[1] ? point + 1 : "0");
    }
    else if(IS("COMMA"))
    {
        const char *p = text, *point;

        while(*p == ' ') p++;

        if(*p == '-' || *p == '+') put(&w, p++, 1);

        point = strchr(p, '.');

        size_t digits = point ? (size_t)(point - p) : strlen(p);

        for(size_t i = 0; i < digits; i++)
        {
            if(i && (digits - i) % 3 == 0) put_text(&w, ",");

            put(&w, p + i, 1);
        }

        if(point) put_text(&w, point);
    }
    else if(IS("DIGITS"))
        put_text(&w, *text && strspn(text, "0123456789") == strlen(text) ? "1" : "0");
    else if(IS("NUMERIC"))
        put_text(&w, numeric(text) ? "1" : "0");
    else if(IS("MAX") || IS("MIN"))
    {
        long long best = 0;

        for(int i = 0; i < a->argc; i++)
        {
            if(!number(a->argv[i], &n))
            {
                status = SHELL_FUNCTION_SYNTAX;
                goto done;
            }

            if(!i || (IS("MAX") ? n > best : n < best)) best = n;
        }

        put_number(&w, best);
    }
    else if(IS("CONVERT"))
    {
        NEED(3);

        long long from, to;

        if(!number(a->argv[0], &from) || !number(a->argv[1], &to) || from < 2 || from > 36 || to < 2 || to > 36)
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        const char        *p     = a->argv[2];
        unsigned long long value = 0;

        while(*p == ' ') p++;

        for(; *p && *p != ' '; p++)
        {
            int digit = isdigit((unsigned char)*p)   ? *p - '0'
                        : isalpha((unsigned char)*p) ? toupper((unsigned char)*p) - 'A' + 10
                                                     : 99;

            if(digit >= from)
            {
                status = SHELL_FUNCTION_SYNTAX;
                goto done;
            }

            value = value * (unsigned long long)from + (unsigned long long)digit;
        }

        char digits[72];
        int  count = 0;

        do
        {
            int digit       = (int)(value % (unsigned long long)to);
            digits[count++] = (char)(digit < 10 ? '0' + digit : 'A' + digit - 10);
            value /= (unsigned long long)to;
        } while(value);

        while(count) put(&w, &digits[--count], 1);
    }
    else if(IS("RANDOM"))
    {
        NEED(2);

        if(!number(a->argv[0], &n) || !number(a->argv[1], &m) || m < n || !options || !options->random)
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        put_number(&w, options->random(options->context, n, m));
    }
    // ----- Dates and times
    else if(IS("DATE") || IS("DAY") || IS("MONTH") || IS("YEAR") || IS("DOW") || IS("DOWF") || IS("DOWI") || IS("DOY"))
    {
        if(!shell_parse_date(text, &year, &month, &day))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        long long days    = shell_days(year, month, day);
        int       weekday = (int)((days % 7 + 11) % 7);

        if(IS("DATE"))
            put_number(&w, days - shell_days(1980, 1, 1));
        else if(IS("DAY"))
            put_number(&w, day);
        else if(IS("MONTH"))
            put_number(&w, month);
        else if(IS("YEAR"))
            put_number(&w, year);
        else if(IS("DOW"))
            put(&w, day_names[weekday], 3);
        else if(IS("DOWF"))
            put_text(&w, day_names[weekday]);
        else if(IS("DOWI"))
            put_number(&w, weekday + 1);
        else
            put_number(&w, days - shell_days(year, 1, 1) + 1);
    }
    else if(IS("MAKEDATE"))
    {
        long long format = 0;

        if(!number(a->argv[0], &n) || n < 0 || (a->argc > 1 && !number(a->argv[1], &format)))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        char date[32];

        from_days(n + shell_days(1980, 1, 1), &year, &month, &day);

        switch(format)
        {
            case 2:
                snprintf(date, sizeof(date), "%02d/%02d/%02d", day, month, year % 100);
                break;
            case 3:
                snprintf(date, sizeof(date), "%02d/%02d/%02d", year % 100, month, day);
                break;
            case 4:
                snprintf(date, sizeof(date), "%04d-%02d-%02d", year, month, day);
                break;
            case 1:
                snprintf(date, sizeof(date), "%02d/%02d/%02d", month, day, year % 100);
                break;
            default:
            {
                // The country's order and separator.
                char separator = shell_date_separator ? shell_date_separator : '-';
                int  first     = shell_date_order == 1 ? day : shell_date_order == 2 ? year % 100 : month;
                int  second    = shell_date_order == 0 ? day : month;
                int  third     = shell_date_order == 2 ? day : year % 100;

                snprintf(date, sizeof(date), "%02d%c%02d%c%02d", first, separator, second, separator, third);
                break;
            }
        }

        put_text(&w, date);
    }
    else if(IS("TIME"))
    {
        long seconds;

        if(!parse_time(text, &seconds))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        put_number(&w, seconds);
    }
    else if(IS("MAKETIME"))
    {
        char time[16];

        if(!number(text, &n) || n < 0)
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        snprintf(time, sizeof(time), "%02lld:%02lld:%02lld", n / 3600 % 24, n / 60 % 60, n % 60);
        put_text(&w, time);
    }
    else if(IS("MAKEAGE"))
    {
        long seconds = 0;

        if(!shell_parse_date(a->argv[0], &year, &month, &day) || (a->argc > 1 && !parse_time(a->argv[1], &seconds)))
        {
            status = SHELL_FUNCTION_SYNTAX;
            goto done;
        }

        // The date and time packed as FAT keeps them, which changes every two seconds.
        unsigned long long age = (unsigned long long)(year - 1980) << 25 | (unsigned long long)month << 21 |
                                 (unsigned long long)day << 16 | (unsigned long long)(seconds / 3600) << 11 |
                                 (unsigned long long)(seconds / 60 % 60) << 5 | (unsigned long long)(seconds % 60 / 2);

        put_number(&w, (long long)age);
    }
    else
        status = SHELL_FUNCTION_UNKNOWN;

#undef IS
#undef NEED

done:
    free(a);

    if(status == SHELL_FUNCTION_OK && !w.fits) status = SHELL_FUNCTION_TOO_LONG;

    return status;
}
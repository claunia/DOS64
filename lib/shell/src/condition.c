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
 * @file condition.c
 * @brief The conditions of 4DOS's IF, IFF and @IF.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <shell/condition.h>
#include <shell/eval.h>
#include <shell/redirect.h>

#define MAX_DEPTH 32

typedef struct
{
    const char        *start;
    const char        *at;
    const char        *end;
    const shell_tests *tests;
    shell_status       status;
    int                groups;  ///< How many groups are open: a ) not opened in a word closes one.
} reader;

typedef enum
{
    OP_NONE,
    OP_EQ,
    OP_NE,
    OP_LT,
    OP_LE,
    OP_GT,
    OP_GE
} comparison;

static bool fail(reader *r, shell_status status)
{
    if(r->status == SHELL_OK) r->status = status;

    return false;
}

static void skip_blanks(reader *r)
{
    while(r->at < r->end && (*r->at == ' ' || *r->at == '\t')) r->at++;
}

static bool same_text(const char *text, size_t length, const char *word)
{
    if(strlen(word) != length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)text[i]) != word[i]) return false;

    return true;
}

/** Whether @p word, upper case, starts @p text, case ignored. */
static bool starts_with(const char *text, const char *end, const char *word)
{
    size_t length = strlen(word);

    if((size_t)(end - text) < length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)text[i]) != word[i]) return false;

    return true;
}

static bool is_compare_symbol(const char *at, const char *end)
{ return end - at >= 2 && (at[0] == '=' || at[0] == '!') && at[1] == '='; }

/**
 * Reads the next word: up to a blank outside quotes, or, with @p stop_at_symbol, up to an == or != too. Inside a
 * group, a ) that the word did not open ends it.
 */
static void word(reader *r, bool stop_at_symbol, const char **text, size_t *length)
{
    skip_blanks(r);

    const char *start = r->at;
    char        quote = 0;
    int         open  = 0;

    for(; r->at < r->end; r->at++)
    {
        char c = *r->at;

        if(quote)
        {
            if(c == quote) quote = 0;
        }
        else if(c == '"' || c == '`')
            quote = c;
        else if(c == ' ' || c == '\t')
            break;
        else if(c == '(')
            open++;
        else if(c == ')' && open)
            open--;
        else if(c == ')' && r->groups)
            break;
        else if(stop_at_symbol && r->at > start && is_compare_symbol(r->at, r->end))
            break;
    }

    *text   = start;
    *length = (size_t)(r->at - start);
}

static comparison operator(reader *r)
{
    skip_blanks(r);

    if(is_compare_symbol(r->at, r->end))
    {
        comparison op = r->at[0] == '=' ? OP_EQ : OP_NE;

        r->at += 2;
        return op;
    }

    static const struct
    {
        const char *name;
        comparison  op;
    } names[] = {
        {"EQ", OP_EQ},
        {"NE", OP_NE},
        {"LT", OP_LT},
        {"LE", OP_LE},
        {"GT", OP_GT},
        {"GE", OP_GE}
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(starts_with(r->at, r->end, names[i].name) && (r->at + 2 == r->end || r->at[2] == ' ' || r->at[2] == '\t'))
        {
            r->at += 2;
            return names[i].op;
        }

    return OP_NONE;
}

static int compare_text(const char *a, size_t a_length, const char *b, size_t b_length)
{
    for(size_t i = 0; i < a_length && i < b_length; i++)
    {
        int x = toupper((unsigned char)a[i]), y = toupper((unsigned char)b[i]);

        if(x != y) return x - y;
    }

    return a_length < b_length ? -1 : a_length > b_length;
}

static bool holds(comparison op, int order)
{
    switch(op)
    {
        case OP_EQ:
            return order == 0;
        case OP_NE:
            return order != 0;
        case OP_LT:
            return order < 0;
        case OP_LE:
            return order <= 0;
        case OP_GT:
            return order > 0;
        default:
            return order >= 0;
    }
}

/** Calls a status test with @p text unquoted and terminated. */
static bool ask(reader *r, bool (*test)(void *, const char *), const char *text, size_t length)
{
    if(!length) return fail(r, SHELL_EMPTY);
    if(!test) return false;

    char   name[SHELL_PATH_MAX];
    size_t n = 0;

    for(size_t i = 0; i < length && n + 1 < sizeof(name); i++)
        if(text[i] != '"') name[n++] = text[i];

    name[n] = '\0';

    return test(r->tests->context, name);
}

static bool simple(reader *r)
{
    const char *left, *argument;
    size_t      left_length, argument_length;

    word(r, true, &left, &left_length);

    if(!left_length) return fail(r, SHELL_EMPTY);

    const shell_tests *t = r->tests;

    const struct
    {
        const char *name;
        bool (*test)(void *, const char *);
    } tests[] = {
        {   "DEFINED",      t->defined},
        {     "EXIST",        t->exist},
        {     "ISDIR", t->is_directory},
        {  "DIREXIST", t->is_directory},
        {   "ISALIAS",     t->is_alias},
        {"ISFUNCTION",  t->is_function},
        {"ISINTERNAL",  t->is_internal},
        {   "ISLABEL",     t->is_label},
    };

    for(size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
        if(same_text(left, left_length, tests[i].name))
        {
            word(r, false, &argument, &argument_length);

            return ask(r, tests[i].test, argument, argument_length);
        }

    if(same_text(left, left_length, "ERRORLEVEL"))
    {
        comparison op = operator(r);

        word(r, false, &argument, &argument_length);

        if(!argument_length) return fail(r, SHELL_EMPTY);

        int level = r->tests->errorlevel ? r->tests->errorlevel(r->tests->context) : 0;
        int value = atoi(argument);

        return holds(op == OP_NONE ? OP_GE : op, level < value ? -1 : level > value);
    }

    comparison op = operator(r);

    if(op == OP_NONE) return fail(r, SHELL_EMPTY);

    const char *right;
    size_t      right_length;

    word(r, false, &right, &right_length);

    if(!right_length) return fail(r, SHELL_EMPTY);

    int order = shell_is_number(left, left_length) && shell_is_number(right, right_length)
                    ? shell_number_compare(left, left_length, right, right_length)
                    : compare_text(left, left_length, right, right_length);

    return holds(op, order);
}

/** Whether the ( at @p at opens a group: one that is closed and holds .AND., .OR. or .XOR.. */
static bool is_group(const char *at, const char *end)
{
    int  depth   = 0;
    bool combine = false;
    char quote   = 0;

    for(; at < end; at++)
    {
        if(quote)
        {
            if(*at == quote) quote = 0;
        }
        else if(*at == '"' || *at == '`')
            quote = *at;
        else if(*at == '(')
            depth++;
        else if(*at == ')' && --depth == 0)
            return combine;
        else if(starts_with(at, end, ".AND.") || starts_with(at, end, ".OR.") || starts_with(at, end, ".XOR."))
            combine = true;
    }

    return false;
}

static bool list(reader *r, int depth);

static bool term(reader *r, int depth)
{
    skip_blanks(r);

    if(starts_with(r->at, r->end, "NOT") && r->at + 3 < r->end && (r->at[3] == ' ' || r->at[3] == '\t'))
    {
        r->at += 3;
        return !term(r, depth);
    }

    if(r->at < r->end && *r->at == '(' && is_group(r->at, r->end))
    {
        if(depth >= MAX_DEPTH) return fail(r, SHELL_TOO_COMPLEX);

        r->at++;
        r->groups++;

        bool value = list(r, depth + 1);

        r->groups--;

        skip_blanks(r);

        if(r->at >= r->end || *r->at != ')') return fail(r, SHELL_UNBALANCED);

        r->at++;
        return value;
    }

    return simple(r);
}

static bool list(reader *r, int depth)
{
    bool value = term(r, depth);

    while(r->status == SHELL_OK)
    {
        skip_blanks(r);

        if(starts_with(r->at, r->end, ".AND."))
        {
            r->at += 5;
            value = term(r, depth) && value;
        }
        else if(starts_with(r->at, r->end, ".OR."))
        {
            r->at += 4;
            value = term(r, depth) || value;
        }
        else if(starts_with(r->at, r->end, ".XOR."))
        {
            r->at += 5;
            value = term(r, depth) != value;
        }
        else
            break;
    }

    return value;
}

shell_status shell_condition(const char *text, size_t length, const shell_tests *tests, bool *result, size_t *used)
{
    reader r = {text, text, text + length, tests, SHELL_OK, 0};

    *result = list(&r, 0);

    skip_blanks(&r);
    *used = (size_t)(r.at - text);

    return r.status;
}
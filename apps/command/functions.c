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
 * @brief COMMAND.COM's variable functions: %@name[arguments].
 *
 * Each function gets its arguments already expanded, and writes its value. A function that fails says why on standard
 * error and gives nothing.
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <shell/eval.h>

#include "command.h"

#define MAX_ARGUMENTS 16

typedef bool (*function_body)(char **argv, int argc, char *out, size_t size);

/** Splits @p text at commas outside quotes, in place. Blanks around each argument go. */
static int split_commas(char *text, char **argv, int max)
{
    int  argc  = 0;
    char quote = 0;

    argv[argc++] = text;

    for(char *p = text; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"' || *p == '`')
            quote = *p;
        else if(*p == ',' && argc < max)
        {
            *p           = '\0';
            argv[argc++] = p + 1;
        }
    }

    for(int i = 0; i < argc; i++)
    {
        while(*argv[i] == ' ' || *argv[i] == '\t') argv[i]++;

        size_t length = strlen(argv[i]);

        while(length && (argv[i][length - 1] == ' ' || argv[i][length - 1] == '\t')) argv[i][--length] = '\0';
    }

    return argc;
}

static bool fn_eval(char **argv, int argc, char *out, size_t size)
{
    // Commas may group digits, so the arguments are put back together.
    char expression[LINE_MAX_BYTES] = "";

    for(int i = 0; i < argc; i++)
    {
        strncat(expression, argv[i], sizeof(expression) - strlen(expression) - 2);

        if(i + 1 < argc) strcat(expression, ",");
    }

    shell_eval_status status = shell_eval(expression, strlen(expression), shell.eval_min, shell.eval_max, out, size);

    switch(status)
    {
        case SHELL_EVAL_OK:
            return true;
        case SHELL_EVAL_DIVIDE:
            err_print("Divide by zero \"%s\"\n", expression);
            break;
        case SHELL_EVAL_OVERFLOW:
            err_print("Overflow \"%s\"\n", expression);
            break;
        default:
            err_print("Syntax error \"%s\"\n", expression);
            break;
    }

    return false;
}

static bool fn_if(char **argv, int argc, char *out, size_t size)
{
    bool   result;
    size_t used;

    if(argc != 3)
    {
        err_print("Syntax error in @IF\n");
        return false;
    }

    if(!conditional_evaluate(argv[0], &result, &used)) return false;

    snprintf(out, size, "%s", result ? argv[1] : argv[2]);
    return true;
}

static const struct
{
    const char   *name;
    function_body body;
} functions[] = {
    {"EVAL", fn_eval},
    {  "IF",   fn_if},
};

bool function_call(const char *name, size_t length, const char *arguments, char *out, size_t size)
{
    for(size_t i = 0; i < sizeof(functions) / sizeof(functions[0]); i++)
        if(strlen(functions[i].name) == length && !strncasecmp(functions[i].name, name, length))
        {
            char  text[LINE_MAX_BYTES];
            char *argv[MAX_ARGUMENTS];

            snprintf(text, sizeof(text), "%s", arguments);

            return functions[i].body(argv, split_commas(text, argv, MAX_ARGUMENTS), out, size);
        }

    err_print("Unknown function \"@%.*s\"\n", (int)length, name);

    return false;
}
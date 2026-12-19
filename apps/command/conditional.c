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
 * @file conditional.c
 * @brief COMMAND.COM's conditional commands: IF, IFF, ELSEIFF, ELSE, ENDIFF, SWITCH, CASE, DEFAULT and ENDSWITCH.
 *
 * IFF and SWITCH blocks nest within each other and may span lines. While a block's commands are skipped, only the
 * commands of the blocks are looked at, and nothing in the skipped commands is expanded.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <shell/condition.h>
#include <shell/eval.h>

#include "command.h"

#define MAX_IFF 64

typedef struct
{
    bool  outer;      ///< The commands around the block run.
    bool  taken;      ///< A branch of the block ran, or none may.
    bool  active;     ///< The current branch runs.
    bool  by_switch;  ///< A SWITCH block rather than an IFF block.
    char *value;      ///< SWITCH's expression.
} iff_block;

static iff_block blocks[MAX_IFF];
static unsigned  depth;

// ----- What conditions ask

static bool test_defined(void *context, const char *name)
{
    (void)context;

    const char *value = env_get(name, strlen(name));

    return value && *value;
}

static bool test_exist(void *context, const char *path)
{
    (void)context;

    dos64_find_data data;
    int64_t search = dos64_find_first(path, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY, &data);
    bool    found  = false;

    if(search < 0) return false;

    do found = !(data.info.attributes & DOS64_ATTR_DIRECTORY);
    while(!found && dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);

    return found;
}

static bool test_directory(void *context, const char *path)
{
    (void)context;

    long long attributes = dos64_get_attributes(path);

    if(attributes >= 0) return attributes & DOS64_ATTR_DIRECTORY;

    // Roots have no attributes of their own.
    size_t length = strlen(path);

    return (length == 2 && path[1] == ':') || (length == 3 && path[1] == ':' && path[2] == '\\') ||
           (length == 1 && path[0] == '\\');
}

static bool test_alias(void *context, const char *name)
{
    (void)context;

    return alias_find(name, strlen(name)) != NULL;
}

static bool test_function(void *context, const char *name)
{
    (void)context;

    return user_function_find(name, strlen(name)) != NULL;
}

static bool test_internal(void *context, const char *name)
{
    (void)context;

    return builtin_find(name, strlen(name)) != NULL;
}

static bool test_label(void *context, const char *name)
{
    (void)context;

    return batch_has_label(name);
}

static int test_errorlevel(void *context)
{
    (void)context;

    return shell.exit_code;
}

static const shell_tests tests = {NULL,          test_defined,  test_exist, test_directory, test_alias,
                                  test_function, test_internal, test_label, test_errorlevel};

bool conditional_evaluate(const char *text, bool *result, size_t *used)
{
    shell_status status = shell_condition(text, strlen(text), &tests, result, used);

    if(status != SHELL_OK)
    {
        err_print(status == SHELL_UNBALANCED ? "Unbalanced parentheses\n" : "Syntax error\n");
        return false;
    }

    return true;
}

// ----- IF

/** The end of the parenthesised group starting at @p text, or NULL. */
static const char *group_end(const char *text)
{
    int  level = 0;
    char quote = 0;

    for(const char *p = text; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"' || *p == '`')
            quote = *p;
        else if(*p == shell.syntax.escape && p[1])
            p++;
        else if(*p == '(')
            level++;
        else if(*p == ')' && --level == 0)
            return p + 1;
    }

    return NULL;
}

static bool is_word(const char *text, const char *word)
{
    size_t length = strlen(word);

    return !dos64_strnicmp(text, word, length) && (!text[length] || text[length] == ' ' || text[length] == '\t');
}

static const char *skip_blanks(const char *text)
{
    while(*text == ' ' || *text == '\t') text++;

    return text;
}

static int cmd_if(const char *arguments)
{
    bool   result;
    size_t used;

    if(!conditional_evaluate(arguments, &result, &used)) return 1;

    const char *command = arguments + used;

    if(!*command)
    {
        err_print("Syntax error\n");
        return 1;
    }

    // IF condition (command) ELSE (command).
    const char *end = *command == '(' ? group_end(command) : NULL;

    if(end && is_word(skip_blanks(end), "ELSE"))
    {
        const char *otherwise = skip_blanks(skip_blanks(end) + 4);

        if(result)
        {
            char text[LINE_MAX_BYTES];

            snprintf(text, sizeof(text), "%.*s", (int)(end - command), command);
            return run_expanded(text);
        }

        return run_expanded(otherwise);
    }

    return result ? run_expanded(command) : 0;
}

// ----- IFF

bool conditional_skipping(void) { return depth && !blocks[depth - 1].active; }

bool conditional_command(const char *text)
{
    text = skip_blanks(text);

    if(*text == '@') text++;

    static const char *const words[] = {"IFF", "ELSEIFF", "ELSE", "ENDIFF", "SWITCH", "CASE", "DEFAULT", "ENDSWITCH"};

    for(size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
        if(is_word(text, words[i])) return true;

    return false;
}

unsigned conditional_depth(void) { return depth; }

void conditional_unwind(unsigned to)
{
    while(depth > to) free(blocks[--depth].value);
}

/** The innermost block, when it is of the kind asked for; otherwise NULL, after saying which command was wrong. */
static iff_block *innermost(bool by_switch, const char *command)
{
    if(!depth || blocks[depth - 1].by_switch != by_switch)
    {
        err_print("%s without %s\n", command, by_switch ? "SWITCH" : "IFF");
        return NULL;
    }

    return &blocks[depth - 1];
}

/** Evaluates IFF's or ELSEIFF's condition and THEN, running what follows THEN when the branch is taken. */
static int branch(const char *arguments, bool evaluate)
{
    iff_block *block  = &blocks[depth - 1];
    bool       result = false;
    size_t     used   = 0;

    if(evaluate && !conditional_evaluate(arguments, &result, &used)) return 1;

    const char *rest = arguments + used;

    // A skipped block's conditions are not evaluated: THEN is looked for, but not insisted on.
    if(!evaluate)
    {
        block->active = false;
        return 0;
    }

    if(!is_word(rest, "THEN"))
    {
        err_print("Missing THEN\n");
        block->active = false;
        return 1;
    }

    block->active = result;
    block->taken  = result;

    rest = skip_blanks(rest + 4);

    return result && *rest ? run_expanded(rest) : 0;
}

static int cmd_iff(const char *arguments)
{
    if(depth == MAX_IFF)
    {
        err_print("IFF nested too deeply\n");
        return 1;
    }

    bool outer = !conditional_skipping();

    blocks[depth++] = (iff_block){outer, !outer, false, false, NULL};

    return branch(arguments, outer);
}

static int cmd_elseiff(const char *arguments)
{
    iff_block *block = innermost(false, "ELSEIFF");

    if(!block) return 1;

    if(block->taken)
    {
        block->active = false;
        return 0;
    }

    return branch(arguments, block->outer);
}

static int cmd_else(const char *arguments)
{
    iff_block *block = innermost(false, "ELSE");

    if(!block) return 1;

    block->active = block->outer && !block->taken;
    block->taken  = true;

    arguments = skip_blanks(arguments);

    return block->active && *arguments ? run_expanded(arguments) : 0;
}

static int cmd_endiff(const char *arguments)
{
    (void)arguments;

    if(!innermost(false, "ENDIFF")) return 1;

    depth--;

    return 0;
}

// ----- SWITCH

static int cmd_switch(const char *arguments)
{
    if(depth == MAX_IFF)
    {
        err_print("SWITCH nested too deeply\n");
        return 1;
    }

    bool outer = !conditional_skipping();

    arguments = skip_blanks(arguments);

    blocks[depth++] = (iff_block){outer, !outer, false, true, strdup(arguments)};

    return 0;
}

/** Whether @p value matches @p candidate (@p length bytes) as IF's == would. */
static bool matches(const char *value, const char *candidate, size_t length)
{
    size_t value_length = strlen(value);

    if(shell_is_number(value, value_length) && shell_is_number(candidate, length))
        return shell_number_compare(value, value_length, candidate, length) == 0;

    return value_length == length && !dos64_strnicmp(value, candidate, length);
}

static int cmd_case(const char *arguments)
{
    iff_block *block = innermost(true, "CASE");

    if(!block) return 1;

    block->active = false;

    if(block->taken) return 0;

    // The values, joined by .OR..
    for(const char *at = skip_blanks(arguments); *at;)
    {
        const char *end = at;

        while(*end && dos64_strnicmp(end, ".OR.", 4)) end++;

        const char *last = end;

        while(last > at && (last[-1] == ' ' || last[-1] == '\t')) last--;

        if(block->value && matches(block->value, at, (size_t)(last - at)))
        {
            block->active = block->taken = true;
            break;
        }

        at = *end ? skip_blanks(end + 4) : end;
    }

    return 0;
}

static int cmd_default(const char *arguments)
{
    (void)arguments;

    iff_block *block = innermost(true, "DEFAULT");

    if(!block) return 1;

    block->active = block->outer && !block->taken;
    block->taken  = true;

    return 0;
}

static int cmd_endswitch(const char *arguments)
{
    (void)arguments;

    if(!innermost(true, "ENDSWITCH")) return 1;

    free(blocks[--depth].value);

    return 0;
}

const builtin conditional_builtins[] = {
    {     "CASE",      cmd_case},
    {  "DEFAULT",   cmd_default},
    {     "ELSE",      cmd_else},
    {  "ELSEIFF",   cmd_elseiff},
    {   "ENDIFF",    cmd_endiff},
    {"ENDSWITCH", cmd_endswitch},
    {       "IF",        cmd_if},
    {      "IFF",       cmd_iff},
    {   "SWITCH",    cmd_switch},
    {       NULL,          NULL},
};
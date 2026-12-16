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
 * @file builtins.c
 * @brief COMMAND.COM's internal commands.
 *
 * Each gets what followed its name. Messages follow 4DOS's wording.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <dos64/dos64.h>

#include "command.h"

int split_arguments(const char *text, char *storage, size_t size, char **argv, int max, bool strip_quotes)
{
    int    count = 0;
    size_t used  = 0;

    while(*text && count < max)
    {
        while(*text == ' ' || *text == '\t') text++;

        if(!*text) break;

        argv[count++] = storage + used;

        bool quoted = false;

        while(*text && (quoted || (*text != ' ' && *text != '\t')))
        {
            if(*text == '"')
            {
                quoted = !quoted;

                if(strip_quotes)
                {
                    text++;
                    continue;
                }
            }

            if(used + 1 < size) storage[used++] = *text;

            text++;
        }

        if(used < size) storage[used++] = '\0';
    }

    return count;
}

// ----- ECHO

/** ECHOS, ECHOERR and ECHOSERR: the text as it is, with or without a line end, to output or errors. */
static int echo_to(int handle, const char *arguments, bool line_end)
{
    write_text(handle, arguments, strlen(arguments));

    if(line_end) write_text(handle, "\n", 1);

    return 0;
}

static int cmd_echos(const char *arguments) { return echo_to(1, arguments, false); }

static int cmd_echoerr(const char *arguments) { return echo_to(2, arguments, true); }

static int cmd_echoserr(const char *arguments) { return echo_to(2, arguments, false); }

static int cmd_echo(const char *arguments)
{
    // ECHO. and ECHO followed by its separator show an empty line, or the text after the dot.
    if(*arguments == '.' || *arguments == '/')
    {
        if(*arguments == '/' && arguments[1] == '?')
        {
            out_print("Display a message, or turn command echoing on or off.\n\nECHO [ON | OFF | message]\n");
            return 0;
        }

        out_print("%s\n", arguments + 1);
        return 0;
    }

    if(!*arguments)
    {
        out_print("ECHO is %s\n", batch_echo() ? "ON" : "OFF");
        return 0;
    }

    if(!strcasecmp(arguments, "ON") || !strcasecmp(arguments, "OFF"))
    {
        batch_set_echo(toupper((unsigned char)arguments[1]) == 'N');
        return 0;
    }

    out_print("%s\n", arguments);

    return 0;
}

// ----- SET

// ----- CD

// ----- Small ones

static int cmd_exit(const char *arguments)
{
    if(!shell.permanent) shell.exiting = true;

    return *arguments ? atoi(arguments) : 0;
}

static int cmd_rem(const char *arguments)
{
    (void)arguments;

    return 0;
}

static int set_named(const char *name, const char *arguments)
{
    size_t length = strlen(name);

    if(!*arguments)
    {
        const char *value = env_get(name, length);

        out_print("%s=%s\n", name, value ? value : "");
        return 0;
    }

    if(*arguments == '=') arguments++;

    return env_set(name, length, arguments) ? 0 : 1;
}

static int cmd_path(const char *arguments) { return set_named("PATH", arguments); }

static int cmd_prompt(const char *arguments) { return set_named("PROMPT", arguments); }

// ----- The table

static const builtin builtins[] = {
    {    "ECHO",     cmd_echo},
    { "ECHOERR",  cmd_echoerr},
    {   "ECHOS",    cmd_echos},
    {"ECHOSERR", cmd_echoserr},
    {    "EXIT",     cmd_exit},
    {    "PATH",     cmd_path},
    {  "PROMPT",   cmd_prompt},
    {     "REM",      cmd_rem},
    {      NULL,         NULL},
};

/** Every table of internal commands, each ended by an entry without a name. */
static const builtin *const tables[] = {
    builtins,         batch_builtins,       conditional_builtins, directory_builtins,   file_builtins,
    copy_builtins,    dir_builtins,         loop_builtins,        environment_builtins, alias_builtins,
    history_builtins, description_builtins, system_builtins};

size_t builtin_names(const char **names, size_t max)
{
    size_t count = 0;

    for(size_t t = 0; t < sizeof(tables) / sizeof(tables[0]); t++)
        for(const builtin *b = tables[t]; b->name && count < max; b++) names[count++] = b->name;

    return count;
}

const builtin *builtin_find(const char *name, size_t length)
{
    for(size_t t = 0; t < sizeof(tables) / sizeof(tables[0]); t++)
        for(const builtin *b = tables[t]; b->name; b++)
            if(strlen(b->name) == length && !strncasecmp(b->name, name, length)) return b;

    return NULL;
}
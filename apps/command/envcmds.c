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
 * @file envcmds.c
 * @brief COMMAND.COM's environment commands: SET, UNSET, SETLOCAL and ENDLOCAL.
 *
 * There is one environment, so /M (the master environment) works on it too. SETLOCAL saves the environment, the
 * aliases, the current drive and directory and the command line characters; ENDLOCAL, or the end of the batch file,
 * puts them back.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/select.h>

#include "command.h"

#define MAX_NAMES  64
#define MAX_LOCALS 32

/** Reads the switches at the start of @p arguments into @p letters (upper case); where the rest starts. */
static const char *leading_switches(const char *arguments, char *letters, size_t size)
{
    size_t n = 0;

    letters[0] = '\0';

    for(;;)
    {
        while(*arguments == ' ' || *arguments == '\t') arguments++;

        if(arguments[0] != '/' || !isalpha((unsigned char)arguments[1]) ||
           (arguments[2] && arguments[2] != ' ' && arguments[2] != '\t' && arguments[2] != '/'))
            return arguments;

        if(n + 1 < size) letters[n++] = (char)toupper((unsigned char)arguments[1]);

        letters[n] = '\0';
        arguments += 2;
    }
}

/** SET /R and UNSET /R: each line of each file, name=value. */
static int read_files(const char *files, bool unset)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    int   argc   = split_arguments(files, storage, sizeof(storage), argv, MAX_NAMES, true);
    int   result = 0;

    for(int i = 0; i < argc; i++)
    {
        FILE *file = fopen(argv[i], "r");
        char  line[LINE_MAX_BYTES];

        if(!file)
        {
            char shown[LISTED_BYTES];

            err_print("Can't open \"%s\"\n", listed_given_path(argv[i], shown, sizeof(shown)));
            result = 2;
            continue;
        }

        while(fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = '\0';
            line_to_utf8(line, sizeof(line));

            char  *equals = strchr(line, '=');
            size_t length = equals ? (size_t)(equals - line) : strlen(line);

            if(!length) continue;

            if(unset)
                env_set(line, length, NULL);
            else if(equals)
                env_set(line, length, equals + 1);
        }

        fclose(file);
    }

    return result;
}

static int cmd_set(const char *arguments)
{
    char letters[16];

    arguments = leading_switches(arguments, letters, sizeof(letters));

    if(strchr(letters, 'R')) return read_files(arguments, false);

    if(!*arguments)
    {
        pager page = {strchr(letters, 'P') != NULL, 0, 0};

        env_list_paged(&page);
        return 0;
    }

    // name=value, or name value, as 4DOS takes it; a name alone shows its value.
    const char *equals = strchr(arguments, '=');
    const char *blank  = strpbrk(arguments, " \t");

    if(!equals && !blank)
    {
        const char *value = env_get(arguments, strlen(arguments));

        if(!value)
        {
            err_print("Not in environment \"%s\"\n", arguments);
            return 1;
        }

        out_print("%s\n", value);
        return 0;
    }

    const char *separator = equals && (!blank || equals < blank) ? equals : blank;
    size_t      length    = (size_t)(separator - arguments);
    const char *value     = separator + 1;

    while(length && (arguments[length - 1] == ' ' || arguments[length - 1] == '\t')) length--;

    // Without =, the blanks between the name and the value go.
    if(separator == blank)
        while(*value == ' ' || *value == '\t') value++;

    if(!env_set(arguments, length, value))
    {
        err_print("Out of environment space\n");
        return 1;
    }

    return 0;
}

static int cmd_unset(const char *arguments)
{
    char  letters[16], storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];

    arguments = leading_switches(arguments, letters, sizeof(letters));

    if(strchr(letters, 'R')) return read_files(arguments, true);

    int argc   = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true);
    int result = 0;

    if(!argc)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    for(int i = 0; i < argc; i++)
    {
        if(!shell_has_wildcards(argv[i]))
        {
            if(!env_get(argv[i], strlen(argv[i])))
            {
                if(!strchr(letters, 'Q')) err_print("Not in environment \"%s\"\n", argv[i]);

                result = 1;
                continue;
            }

            env_set(argv[i], strlen(argv[i]), NULL);
            continue;
        }

        // UNSET * and other wildcards remove every variable they match.
        for(int j = env_count() - 1; j >= 0; j--)
        {
            const char *entry = env_entry(j);
            char        name[256];
            size_t      length = strcspn(entry, "=");

            snprintf(name, sizeof(name), "%.*s", (int)length, entry);

            if(shell_wildcard(argv[i], name)) env_set(name, length, NULL);
        }
    }

    return result;
}

// ----- SETLOCAL and ENDLOCAL

typedef struct
{
    char       **variables;
    int          count;
    void        *aliases;
    int          drive;
    char         directory[PATH_BYTES];
    shell_syntax syntax;
    int          level;  ///< The batch file it belongs to, by depth.
} local_frame;

static local_frame locals[MAX_LOCALS];
static int         local_count;

static void restore(local_frame *frame)
{
    env_restore(frame->variables, frame->count);
    aliases_restore(frame->aliases);
    dos64_set_drive(frame->drive);
    dos64_chdir(frame->directory);

    // The special characters come back; quoting is SETDOS /X's, which ENDLOCAL leaves as it is.
    bool no_quotes         = shell.syntax.no_quotes;
    shell.syntax           = frame->syntax;
    shell.syntax.no_quotes = no_quotes;
}

void locals_end(int level)
{
    while(local_count && locals[local_count - 1].level >= level) restore(&locals[--local_count]);
}

static int cmd_setlocal(const char *arguments)
{
    (void)arguments;

    int level = batch_depth();

    if(!level)
    {
        err_print("Command only valid in batch file\n");
        return 1;
    }

    int in_this = 0;

    for(int i = 0; i < local_count; i++)
        if(locals[i].level == level) in_this++;

    if(in_this == 8 || local_count == MAX_LOCALS)
    {
        err_print("Exceeded SETLOCAL nesting limit\n");
        return 1;
    }

    local_frame *frame = &locals[local_count];

    frame->variables = env_save(&frame->count);

    if(!frame->variables)
    {
        err_print("Out of environment space\n");
        return 1;
    }

    frame->aliases = aliases_save();
    frame->drive   = (int)dos64_get_drive();

    if(dos64_getcwd(0, frame->directory, sizeof(frame->directory)) < 0) frame->directory[0] = '\0';

    frame->syntax = shell.syntax;
    frame->level  = level;
    local_count++;

    return 0;
}

static int cmd_endlocal(const char *arguments)
{
    int level = batch_depth();

    if(!local_count || locals[local_count - 1].level != level)
    {
        err_print("Missing SETLOCAL\n");
        return 1;
    }

    // The variables named are kept, with their values from inside.
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES], *values[MAX_NAMES];
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true);

    for(int i = 0; i < argc; i++)
    {
        const char *value = env_get(argv[i], strlen(argv[i]));

        values[i] = value ? strdup(value) : NULL;
    }

    restore(&locals[--local_count]);

    for(int i = 0; i < argc; i++)
    {
        env_set(argv[i], strlen(argv[i]), values[i]);
        free(values[i]);
    }

    return 0;
}

const builtin environment_builtins[] = {
    {"ENDLOCAL", cmd_endlocal},
    {     "SET",      cmd_set},
    {"SETLOCAL", cmd_setlocal},
    {   "UNSET",    cmd_unset},
    {      NULL,         NULL},
};
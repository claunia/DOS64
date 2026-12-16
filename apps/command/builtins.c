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

static bool is_help(const char *arguments) { return !strncmp(arguments, "/?", 2); }

// ----- ECHO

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

static int cmd_set(const char *arguments)
{
    if(is_help(arguments))
    {
        out_print("Display, create, modify, or delete environment variables.\n\nSET [name[=][value]]\n");
        return 0;
    }

    while(*arguments == ' ') arguments++;

    if(!*arguments)
    {
        env_list();
        return 0;
    }

    const char *equals = strchr(arguments, '=');

    if(!equals)
    {
        // SET name shows that variable, as 4DOS does.
        const char *value = env_get(arguments, strlen(arguments));

        if(!value)
        {
            err_print("Not in environment \"%s\"\n", arguments);
            return 1;
        }

        out_print("%s\n", value);
        return 0;
    }

    size_t length = (size_t)(equals - arguments);

    while(length && arguments[length - 1] == ' ') length--;

    if(!env_set(arguments, length, equals + 1))
    {
        err_print("Out of environment space\n");
        return 1;
    }

    return 0;
}

// ----- CD

static int cmd_cd(const char *arguments)
{
    char  argument[PATH_BYTES], cwd[PATH_BYTES];
    char *argv[2];
    int   argc = split_arguments(arguments, argument, sizeof(argument), argv, 2, true);

    if(argc && !strcmp(argv[0], "/?"))
    {
        out_print("Display or change the current directory.\n\nCD [d:][path]\n");
        return 0;
    }

    if(!argc)
    {
        if(getcwd(cwd, sizeof(cwd))) out_print("%s\n", cwd);

        return 0;
    }

    // CD d: shows that drive's directory.
    if(strlen(argv[0]) == 2 && argv[0][1] == ':')
    {
        int drive = toupper((unsigned char)argv[0][0]) - 'A' + 1;

        if(dos64_getcwd(drive, cwd, sizeof(cwd)) < 0)
        {
            err_print("Invalid drive specification \"%s\"\n", argv[0]);
            return 1;
        }

        out_print("%s\n", cwd);
        return 0;
    }

    if(chdir(argv[0]) != 0)
    {
        err_print("Invalid directory \"%s\"\n", argv[0]);
        return 1;
    }

    return 0;
}

// ----- Small ones

static int cmd_cls(const char *arguments)
{
    (void)arguments;

    // The screen of the console, as ANSI does not exist yet: clear the text page and home the cursor.
    dos64_rect all = {0, 0, 0xFFFF, 0xFFFF};

    dos64_video_scroll(&all, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}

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

static int cmd_ver(const char *arguments)
{
    (void)arguments;

    unsigned dos;
    int64_t  version = dos64_version(&dos);

    out_print("\nDOS64 %u.%02u (DOS %u.%02u) with its 4DOS-compatible COMMAND.COM\n", (unsigned)(version >> 8),
              (unsigned)(version & 0xFF), dos >> 8, dos & 0xFF);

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
    {    "CD",     cmd_cd},
    { "CHDIR",     cmd_cd},
    {   "CLS",    cmd_cls},
    {  "ECHO",   cmd_echo},
    {  "EXIT",   cmd_exit},
    {  "PATH",   cmd_path},
    {"PROMPT", cmd_prompt},
    {   "REM",    cmd_rem},
    {   "SET",    cmd_set},
    {   "VER",    cmd_ver},
};

const builtin *builtin_find(const char *name, size_t length)
{
    for(size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
        if(strlen(builtins[i].name) == length && !strncasecmp(builtins[i].name, name, length)) return &builtins[i];

    for(const builtin *b = batch_builtins; b->name; b++)
        if(strlen(b->name) == length && !strncasecmp(b->name, name, length)) return b;

    for(const builtin *b = conditional_builtins; b->name; b++)
        if(strlen(b->name) == length && !strncasecmp(b->name, name, length)) return b;

    return NULL;
}
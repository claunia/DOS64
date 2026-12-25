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
 * @file aliases.c
 * @brief COMMAND.COM's aliases: ALIAS, UNALIAS and finding an alias for a command.
 *
 * An alias name may hold a *, after which its characters may be left out (WHER*EIS answers to WHER to WHEREIS). A
 * value given in back quotes has them taken off, as 4DOS does. Keystroke aliases (@key and @@key) are kept for the
 * line editor.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/keys.h>
#include <shell/select.h>

#include "command.h"

#define MAX_ALIASES 512
#define MAX_NAMES   64

typedef struct
{
    char *name;
    char *value;
} alias;

static alias aliases[MAX_ALIASES];
static int   count;

/** Whether @p typed (@p length bytes) names the alias @p name, which may let the characters after a * go. */
static bool answers_to(const char *name, const char *typed, size_t length)
{
    const char *star = strchr(name, '*');

    if(!star) return strlen(name) == length && !dos64_strnicmp(name, typed, length);

    size_t least = (size_t)(star - name), most = strlen(name) - 1;

    if(length < least || length > most) return false;

    for(size_t i = 0; i < length; i++)
    {
        char wanted = i < least ? name[i] : name[i + 1];

        if(toupper((unsigned char)wanted) != toupper((unsigned char)typed[i])) return false;
    }

    return true;
}

const char *alias_find(const char *name, size_t length)
{
    for(int i = 0; i < count; i++)
        if(answers_to(aliases[i].name, name, length)) return aliases[i].value;

    return NULL;
}

static int find_exact(const char *name, size_t length)
{
    for(int i = 0; i < count; i++)
        if(strlen(aliases[i].name) == length && !dos64_strnicmp(aliases[i].name, name, length)) return i;

    return -1;
}

static void remove_at(int i)
{
    free(aliases[i].name);
    free(aliases[i].value);
    memmove(&aliases[i], &aliases[i + 1], sizeof(alias) * (size_t)(count - i - 1));
    count--;
}

/** Defines @p name as @p value, or removes it when the value is empty; false when there is no room. */
static bool define(const char *name, size_t length, const char *value)
{
    int i = find_exact(name, length);

    if(i >= 0) remove_at(i);

    if(!*value) return true;

    if(count == MAX_ALIASES) return false;

    char *copy = malloc(length + 1), *text = strdup(value);

    if(!copy || !text)
    {
        free(copy);
        free(text);
        return false;
    }

    memcpy(copy, name, length);
    copy[length] = '\0';

    // Kept in order of name, as ALIAS lists them.
    int at = 0;

    while(at < count && dos64_stricmp(aliases[at].name, copy) < 0) at++;

    memmove(&aliases[at + 1], &aliases[at], sizeof(alias) * (size_t)(count - at));
    aliases[at] = (alias){copy, text};
    count++;

    return true;
}

/** Defines an alias from "name=value" or "name value"; false after saying why it could not. */
static bool define_line(const char *line)
{
    while(*line == ' ' || *line == '\t') line++;

    size_t length = strcspn(line, " \t=");

    if(!length)
    {
        err_print("Syntax error \"%s\"\n", line);
        return false;
    }

    const char *value = line + length;

    while(*value == ' ' || *value == '\t') value++;

    if(*value == '=') value++;

    while(*value == ' ' || *value == '\t') value++;

    // Back quotes around the value keep it from expansion; they are not part of it.
    char   text[LINE_MAX_BYTES];
    size_t n = strlen(value);

    while(n && (value[n - 1] == ' ' || value[n - 1] == '\t')) n--;

    if(n >= 2 && value[0] == '`' && value[n - 1] == '`')
        snprintf(text, sizeof(text), "%.*s", (int)(n - 2), value + 1);
    else
        snprintf(text, sizeof(text), "%.*s", (int)n, value);

    if(!define(line, length, text))
    {
        err_print("Out of alias space\n");
        return false;
    }

    return true;
}

static const char *leading_switches(const char *arguments, char *letters, size_t size)
{
    size_t n = 0;

    letters[0] = '\0';

    for(;;)
    {
        while(*arguments == ' ' || *arguments == '\t') arguments++;

        if(arguments[0] != '/' || !isalpha((unsigned char)arguments[1]) ||
           (arguments[2] && arguments[2] != ' ' && arguments[2] != '\t'))
            return arguments;

        if(n + 1 < size) letters[n++] = (char)toupper((unsigned char)arguments[1]);

        letters[n] = '\0';
        arguments += 2;
    }
}

/** ALIAS /R and UNALIAS /R: a definition, or a name, on each line of each file. */
static int read_files(const char *files, bool remove)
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

            const char *text = line;

            while(*text == ' ' || *text == '\t') text++;

            if(!*text) continue;

            if(remove)
            {
                int at = find_exact(text, strcspn(text, " \t="));

                if(at >= 0) remove_at(at);
            }
            else if(!define_line(text))
                result = 1;
        }

        fclose(file);
    }

    return result;
}

static int cmd_alias(const char *arguments)
{
    char letters[16];

    arguments = leading_switches(arguments, letters, sizeof(letters));

    if(strchr(letters, 'R')) return read_files(arguments, false);

    if(!*arguments)
    {
        pager page = {strchr(letters, 'P') != NULL, 0, 0};

        for(int i = 0; i < count; i++)
        {
            out_print("%s=%s\n", aliases[i].name, aliases[i].value);

            if(!pager_line(&page)) break;
        }

        return 0;
    }

    // A name alone shows its value.
    if(!strpbrk(arguments, " \t="))
    {
        int i = find_exact(arguments, strlen(arguments));

        if(i < 0)
        {
            const char *value = alias_find(arguments, strlen(arguments));

            if(!value)
            {
                err_print("Not an alias \"%s\"\n", arguments);
                return 1;
            }

            out_print("%s\n", value);
            return 0;
        }

        out_print("%s\n", aliases[i].value);
        return 0;
    }

    return define_line(arguments) ? 0 : 1;
}

static int cmd_unalias(const char *arguments)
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
        // UNALIAS * removes them all.
        if(!strcmp(argv[i], "*"))
        {
            while(count) remove_at(count - 1);

            continue;
        }

        int at = find_exact(argv[i], strlen(argv[i]));

        if(at < 0)
        {
            if(!strchr(letters, 'Q')) err_print("Not an alias \"%s\"\n", argv[i]);

            result = 1;
            continue;
        }

        remove_at(at);
    }

    return result;
}

// ----- For SETLOCAL

void *aliases_save(void)
{
    alias *copy = malloc(sizeof(alias) * (size_t)(count + 1));

    if(!copy) return NULL;

    int saved = 0;

    for(int i = 0; i < count; i++)
    {
        copy[saved].name  = strdup(aliases[i].name);
        copy[saved].value = strdup(aliases[i].value);

        if(copy[saved].name && copy[saved].value)
            saved++;
        else
        {
            free(copy[saved].name);
            free(copy[saved].value);
        }
    }

    copy[saved].name = NULL;

    return copy;
}

void aliases_restore(void *saved)
{
    alias *copy = saved;

    if(!copy) return;

    while(count) remove_at(count - 1);

    for(; copy[count].name && count < MAX_ALIASES; count++) aliases[count] = copy[count];

    free(copy);
}

const char *alias_for_key(unsigned code, bool *run)
{
    // @key puts the alias on the command line; @@key runs it at once.
    for(int i = 0; i < count; i++)
    {
        const char *name = aliases[i].name;
        shell_key   key;
        size_t      used;

        if(name[0] != '@') continue;

        bool now = name[1] == '@';

        if(shell_key_parse(name + 1 + now, &key, &used) && !name[1 + now + used] && key.code == code)
        {
            *run = now;
            return aliases[i].value;
        }
    }

    return NULL;
}

bool alias_define(const char *name, const char *value) { return define(name, strlen(name), value); }

int alias_count(void) { return count; }

void alias_at(int i, const char **name, const char **value)
{
    *name  = aliases[i].name;
    *value = aliases[i].value;
}

const builtin alias_builtins[] = {
    {  "ALIAS",   cmd_alias},
    {"UNALIAS", cmd_unalias},
    {     NULL,        NULL},
};
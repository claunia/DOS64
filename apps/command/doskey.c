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
 * @file doskey.c
 * @brief DOSKEY, on COMMAND.COM's own aliases and history: macros made aliases, the lists, and the line editor's mode.
 *
 * MS-DOS's DOSKEY was a resident program with macros and a history of its own. COMMAND.COM has both already, as 4DOS
 * did, so DOSKEY is one of its internal commands (D235): a macro is an alias, its $ codes turned into the shell's own
 * forms (macros.c), and /HISTORY lists the shell's history.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "command.h"
#include "macros.h"

/** Whether switch @p word (after its /, @p length characters) is @p name, or its first letters down to @p least. */
static bool is_switch(const char *word, size_t length, const char *name, size_t least)
{ return length >= least && length <= strlen(name) && !dos64_strnicmp(word, name, length); }

static void list_macros(void)
{
    for(int i = 0; i < alias_count(); i++)
    {
        const char *name, *value;
        char        text[LINE_MAX_BYTES];

        alias_at(i, &name, &value);

        // Keystroke aliases are the line editor's, not macros.
        if(name[0] == '@') continue;

        if(!macro_from_alias(value, shell.syntax.separator, text, sizeof(text))) continue;

        out_print("%s=%s\n", name, text);
    }
}

static int cmd_doskey(const char *arguments)
{
    bool macros = false, history = false;

    for(;;)
    {
        while(*arguments == ' ' || *arguments == '\t') arguments++;

        if(*arguments != '/') break;

        const char *word   = arguments + 1;
        size_t      length = strcspn(word, " \t=:/");
        const char *end    = word + length;

        // /BUFSIZE takes a size, which COMMAND.COM's lists have no need of.
        if(is_switch(word, length, "BUFSIZE", 1) && (*end == '=' || *end == ':'))
        {
            end++;

            if(!isdigit((unsigned char)*end))
            {
                err_print("Invalid parameter \"/%.*s\"\n", (int)(strcspn(word, " \t")), word);
                return 1;
            }

            while(isdigit((unsigned char)*end)) end++;
        }
        else if(is_switch(word, length, "MACROS", 1))
        {
            macros = true;

            // /M:ALL lists the same, as there is one shell.
            if(*end == ':') end += strcspn(end, " \t/");
        }
        else if(is_switch(word, length, "HISTORY", 1))
            history = true;
        else if(is_switch(word, length, "INSERT", 1))
            shell.edit_mode = EDIT_INSERT;
        else if(is_switch(word, length, "OVERSTRIKE", 1))
            shell.edit_mode = EDIT_OVERSTRIKE;
        else if(!is_switch(word, length, "REINSTALL", 1))
        {
            err_print("Invalid parameter \"/%.*s\"\n", (int)length, word);
            return 1;
        }

        arguments = end;
    }

    if(macros) list_macros();
    if(history) history_show();

    if(!*arguments) return 0;

    // name=text: the macro made an alias, or removed when the text is empty.
    const char *equals = strchr(arguments, '=');
    size_t      length = equals ? (size_t)(equals - arguments) : 0;

    while(length && (arguments[length - 1] == ' ' || arguments[length - 1] == '\t')) length--;

    if(!equals || !length || length >= 128 || strcspn(arguments, " \t") < length)
    {
        err_print("Invalid macro definition\n");
        return 1;
    }

    char name[128], value[LINE_MAX_BYTES];

    memcpy(name, arguments, length);
    name[length] = '\0';

    const char *text = equals + 1;

    while(*text == ' ' || *text == '\t') text++;

    if(!macro_to_alias(text, shell.syntax.separator, value, sizeof(value)))
    {
        err_print("Insufficient memory to store macro\n");
        return 1;
    }

    if(!alias_define(name, value) && *value)
    {
        err_print("Insufficient memory to store macro\n");
        return 1;
    }

    return 0;
}

const builtin doskey_builtins[] = {
    {"DOSKEY", cmd_doskey},
    {    NULL,       NULL},
};
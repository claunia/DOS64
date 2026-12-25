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
 * @file configcmds.c
 * @brief COMMAND.COM's configuration commands: SETDOS, OPTION and LOG.
 *
 * SETDOS shows and changes what COMMAND.INI set. OPTION //directive=value sets COMMAND.INI directives for the
 * session; its dialogs are not there yet. LOG keeps COMLOG and COMHLOG, the command and history logs, in the root of
 * the boot drive unless LogName and HistLogName say otherwise.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "command.h"

#define MAX_DISABLED 64

// ----- SETDOS /I

static char *disabled[MAX_DISABLED];
static int   disabled_count;

bool builtin_disabled(const char *name)
{
    for(int i = 0; i < disabled_count; i++)
        if(!dos64_stricmp(disabled[i], name)) return true;

    return false;
}

static void set_disabled(const char *name, bool off)
{
    for(int i = 0; i < disabled_count; i++)
        if(!dos64_stricmp(disabled[i], name))
        {
            if(!off)
            {
                free(disabled[i]);
                disabled[i] = disabled[--disabled_count];
            }

            return;
        }

    if(off && disabled_count < MAX_DISABLED && (disabled[disabled_count] = strdup(name))) disabled_count++;
}

// ----- SETDOS

static void show_settings(void)
{
    char expansion[16] = "";
    int  n             = 0;

    for(int feature = 1; feature <= 8; feature++)
        if(!expansion_enabled(feature)) expansion[n++] = (char)('0' + feature);

    expansion[n] = '\0';

    out_print("ANSI=%d\nBRIGHTBG=%d\nCOMPOUND=%c\nDESCRIPTIONS=%d  (%s)\nESCAPE=%c\nEVAL=%u%c%u\nEXPANSION=%s\n"
              "INPUT=%d\nMODE=%d\nNOCLOBBER=%d\nPARAMETERS=%c\nROWS=%u\nCURSOR OVERSTRIKE=%u\nCURSOR INSERT=%u\n"
              "UPPER CASE=%d\nVERBOSE=%d\nSWITCH=%c\nSINGLESTEP=%d\n",
              shell.ansi, shell.bright_background, shell.syntax.separator, shell.descriptions, shell.description_name,
              shell.syntax.escape, shell.eval_min, decimal_separator(), shell.eval_max, expansion, shell.line_input,
              shell.edit_mode == EDIT_INSERT || shell.edit_mode == EDIT_INIT_INSERT, shell.no_clobber,
              shell.syntax.parameter, shell.rows ? shell.rows : screen_rows(), shell.cursor_overstrike,
              shell.cursor_insert, shell.upper_case, shell.verbose ? shell.verbose : shell.batch_echo,
              shell.switch_char, shell.single_step);
}

/** A character after a switch: given as itself, or nothing for @p standard, the default. */
static bool character_setting(const char *value, char *out, char standard)
{
    if(!*value)
    {
        *out = standard;
        return true;
    }

    if(strchr("|<> \t,=", *value)) return false;

    *out = *value;
    return true;
}

static int cmd_setdos(const char *arguments)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[64];
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, 64, false);

    shell_syntax standard;

    shell_syntax_default(&standard);

    if(!argc)
    {
        show_settings();
        return 0;
    }

    for(int i = 0; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/' || !a[1])
        {
            err_print("Invalid parameter \"%s\"\n", a);
            return 1;
        }

        char        option = (char)toupper((unsigned char)a[1]);
        const char *value  = a + 2;
        long        n      = atol(value);
        bool        ok     = true;

        switch(option)
        {
            case 'A':
                shell.ansi = (int)n;
                break;
            case 'B':
                shell.bright_background = n == 1;

                if(n != 2) dos64_video_blink(n == 1 ? 0 : 1);
                break;
            case 'C':
                ok = character_setting(value, &shell.syntax.separator, standard.separator);
                break;
            case 'E':
                ok = character_setting(value, &shell.syntax.escape, standard.escape);
                break;
            case 'P':
                ok = character_setting(value, &shell.syntax.parameter, standard.parameter);
                break;
            case 'W':
                ok = character_setting(value, &shell.switch_char, '/');
                break;
            case 'D':
                // /D0 and /D1, or /D"name" for the description file.
                if(*value == '"')
                {
                    size_t length = strlen(value);

                    snprintf(shell.description_name, sizeof(shell.description_name), "%.*s",
                             (int)(length >= 2 && value[length - 1] == '"' ? length - 2 : length - 1), value + 1);
                }
                else
                    shell.descriptions = n != 0;
                break;
            case 'F':
            {
                // /Fx.y: the fewest and most decimals of @EVAL.
                const char *point = strpbrk(value, ".,");
                bool        low   = point != value;

                if(low) shell.eval_min = (unsigned)atoi(value);

                shell.eval_max = point && point[1] ? (unsigned)atoi(point + 1) : low ? shell.eval_min : shell.eval_max;

                if(shell.eval_max > 10) shell.eval_max = 10;
                if(shell.eval_min > shell.eval_max) shell.eval_min = 0;
                break;
            }
            case 'G':
                // 0 goes back to the country's separators.
                if(!strcmp(value, "0"))
                {
                    shell.decimal_char   = 0;
                    shell.thousands_char = 0;
                }
                else if(!strcmp(value, ".,") || !strcmp(value, ",."))
                {
                    shell.decimal_char   = value[0];
                    shell.thousands_char = value[1];
                }
                else
                    ok = false;
                break;
            case 'I':
                // /I-name turns a command off, /I+name on, /I* every one on.
                if(*value == '*')
                    while(disabled_count) free(disabled[--disabled_count]);
                else if((*value == '-' || *value == '+') && value[1])
                    set_disabled(value + 1, *value == '-');
                else
                    ok = false;
                break;
            case 'L':
                shell.line_input = n != 0;
                break;
            case 'M':
                shell.edit_mode = n ? EDIT_INSERT : EDIT_OVERSTRIKE;
                break;
            case 'N':
                shell.no_clobber = n != 0;
                break;
            case 'R':
                shell.rows = (unsigned)n;
                break;
            case 'S':
            {
                // /So:i: the cursor in overstrike and insert, in percent.
                const char *colon = strchr(value, ':');

                shell.cursor_overstrike = (unsigned)atoi(value);

                if(colon) shell.cursor_insert = (unsigned)atoi(colon + 1);
                break;
            }
            case 'U':
                shell.upper_case = n != 0;
                break;
            case 'V':
                shell.verbose    = n == 2 ? 2 : 0;
                shell.batch_echo = n != 0;
                break;
            case 'X':
                // /X0 turns every feature on; /X-n and /X+n turn features off and on.
                if(*value == '0')
                    shell.expansion_off = 0;
                else if(*value == '-' || *value == '+')
                    for(const char *d = value + 1; isdigit((unsigned char)*d); d++)
                    {
                        unsigned bit = 1u << (*d - '0');

                        if(*value == '-')
                            shell.expansion_off |= bit;
                        else
                            shell.expansion_off &= ~bit;
                    }
                else
                    ok = false;

                // Quoting is the parser's: it reads the line's syntax.
                shell.syntax.no_quotes = !expansion_enabled(7);
                break;
            case 'Y':
                shell.single_step = n != 0;
                break;
            default:
                ok = false;
                break;
        }

        if(!ok)
        {
            err_print("Invalid parameter \"%s\"\n", a);
            return 1;
        }
    }

    return 0;
}

// ----- OPTION

static int cmd_option(const char *arguments)
{
    const char *p = strstr(arguments, "//");

    if(!p)
    {
        err_print("OPTION's dialogs are not available: use OPTION //directive=value, or edit COMMAND.INI\n");
        return 1;
    }

    int result = 0;

    // Each //directive=value, up to the next //; values may hold blanks.
    while(p)
    {
        const char *next = strstr(p + 2, "//");
        char        directive[LINE_MAX_BYTES], name[64];

        snprintf(directive, sizeof(directive), "%.*s", (int)(next ? next - p - 2 : (long)strlen(p + 2)), p + 2);

        char  *equals = strchr(directive, '=');
        size_t length = equals ? (size_t)(equals - directive) : strlen(directive);

        while(length && directive[length - 1] == ' ') length--;

        snprintf(name, sizeof(name), "%.*s", (int)length, directive);

        const char *value = equals ? equals + 1 : "";

        while(*value == ' ') value++;

        char   trimmed[LINE_MAX_BYTES];
        size_t n = strlen(value);

        while(n && value[n - 1] == ' ') n--;

        snprintf(trimmed, sizeof(trimmed), "%.*s", (int)n, value);

        if(!setting_apply(name, trimmed, NULL, 0)) result = 1;

        p = next;
    }

    return result;
}

// ----- LOG

void log_write(bool history, const char *text)
{
    const char *path = history ? shell.history_log_name : shell.log_name;
    int         fd   = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_APPEND, 0);
    char        line[LINE_MAX_BYTES + 64];
    dos64_time  t;

    if(fd < 0) return;

    // The command log puts the date and time before each line; the history log keeps the lines as typed.
    if(!history && dos64_get_time(&t) >= 0)
        snprintf(line, sizeof(line), "[%02u-%02u-%02u %02u:%02u:%02u] %s\r\n", t.month, t.day, t.year % 100, t.hour,
                 t.minute, t.second, text);
    else
        snprintf(line, sizeof(line), "%s\r\n", text);

    dos64_write(fd, line, strlen(line));
    dos64_close(fd);
}

static int cmd_log(const char *arguments)
{
    bool history = false;

    for(;;)
    {
        while(*arguments == ' ' || *arguments == '\t') arguments++;

        if(arguments[0] != '/' || !arguments[1]) break;

        char option = (char)toupper((unsigned char)arguments[1]);

        arguments += 2;

        switch(option)
        {
            case 'H':
                history = true;
                break;
            case 'E':
                shell.error_log_on = true;
                break;
            case 'W':
            {
                // /W file: another log file, and the log on.
                char  storage[PATH_BYTES];
                char *argv[1];

                while(*arguments == ' ') arguments++;

                if(!split_arguments(arguments, storage, sizeof(storage), argv, 1, true))
                {
                    err_print("Required parameter missing\n");
                    return 1;
                }

                snprintf(history ? shell.history_log_name : shell.log_name, PATH_BYTES, "%s", argv[0]);
                *(history ? &shell.history_log_on : &shell.log_on) = true;

                arguments += strcspn(arguments, " \t");
                break;
            }
            default:
                err_print("Invalid parameter \"/%c\"\n", option);
                return 1;
        }
    }

    bool *on = history ? &shell.history_log_on : &shell.log_on;

    char shown[LISTED_BYTES];

    if(!*arguments)
        out_print("LOG %s(%s) is %s\n", history ? "/H " : "",
                  listed_given_path(history ? shell.history_log_name : shell.log_name, shown, sizeof(shown)),
                  *on ? "ON" : "OFF");
    else if(!dos64_stricmp(arguments, "ON"))
        *on = true;
    else if(!dos64_stricmp(arguments, "OFF"))
        *on = false;
    else
    {
        // Text goes to the log, on or off.
        char   text[LINE_MAX_BYTES];
        size_t n = strlen(arguments);

        if(n >= 2 && arguments[0] == '"' && arguments[n - 1] == '"')
            snprintf(text, sizeof(text), "%.*s", (int)(n - 2), arguments + 1);
        else
            snprintf(text, sizeof(text), "%s", arguments);

        log_write(history, text);
    }

    return 0;
}

const builtin config_builtins[] = {
    {   "LOG",    cmd_log},
    {"OPTION", cmd_option},
    {"SETDOS", cmd_setdos},
    {    NULL,       NULL},
};
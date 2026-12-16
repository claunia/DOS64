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
 * @file misccmds.c
 * @brief COMMAND.COM's FUNCTION, UNFUNCTION, SETERROR, WHICH and the commands 4DOS had for other systems.
 *
 * User-defined functions are called as %@name[arguments], their %0 to %255 taking the name and the arguments, as
 * 4DOS has them. LH, LOADHIGH, LOADBTM, SWAPPING, IDLE, TRANSIENT, LOCK, UNLOCK, START and TITLE are about memory,
 * multitasking and windows DOS64 has not got or does not need: they are accepted, and say what DOS64 does instead
 * where that is not plain.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <dos64/dos64.h>

#include "command.h"

#define MAX_FUNCTIONS 256
#define MAX_NAMES     64

typedef struct
{
    char *name;
    char *value;
} user_function;

static user_function functions[MAX_FUNCTIONS];
static int           function_count;

static int find_function(const char *name, size_t length)
{
    for(int i = 0; i < function_count; i++)
        if(strlen(functions[i].name) == length && !strncasecmp(functions[i].name, name, length)) return i;

    return -1;
}

const char *user_function_find(const char *name, size_t length)
{
    int i = find_function(name, length);

    return i < 0 ? NULL : functions[i].value;
}

static void remove_function(int i)
{
    free(functions[i].name);
    free(functions[i].value);
    functions[i] = functions[--function_count];
}

static bool define_function(const char *line)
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

    // Back quotes keep the value from expansion; they are not part of it.
    char   text[LINE_MAX_BYTES];
    size_t n = strlen(value);

    if(n >= 2 && value[0] == '`' && value[n - 1] == '`')
        snprintf(text, sizeof(text), "%.*s", (int)(n - 2), value + 1);
    else if(n >= 1 && value[0] == '`')
        snprintf(text, sizeof(text), "%s", value + 1);
    else
        snprintf(text, sizeof(text), "%s", value);

    int at = find_function(line, length);

    if(at >= 0) remove_function(at);

    if(!*text) return true;

    if(function_count == MAX_FUNCTIONS)
    {
        err_print("Out of function space\n");
        return false;
    }

    functions[function_count].name  = strndup(line, length);
    functions[function_count].value = strdup(text);

    if(!functions[function_count].name || !functions[function_count].value)
    {
        free(functions[function_count].name);
        free(functions[function_count].value);
        return false;
    }

    function_count++;
    return true;
}

bool user_function_define(const char *name, const char *value)
{
    char line[LINE_MAX_BYTES];

    snprintf(line, sizeof(line), "%s=%s", name, value);

    return define_function(line);
}

bool user_function_call(const char *name, size_t length, const char *arguments, char *out, size_t size)
{
    const char *value = user_function_find(name, length);

    if(!value) return false;

    // The arguments, separated by commas outside quotes, become %1 and on.
    const char *starts[256];
    size_t      lengths[256];
    unsigned    count = 0;
    char        quote = 0;

    for(const char *start = arguments, *p = arguments; count < 256; p++)
    {
        if(quote && *p == quote)
            quote = 0;
        else if(!quote && (*p == '"' || *p == '`'))
            quote = *p;

        if(*p && (quote || *p != ',')) continue;

        while(*start == ' ') start++;

        size_t n = (size_t)(p - start);

        while(n && start[n - 1] == ' ') n--;

        starts[count]    = start;
        lengths[count++] = n;

        if(!*p) break;

        start = p + 1;
    }

    if(count == 1 && !lengths[0]) count = 0;

    char   text[LINE_MAX_BYTES];
    size_t used = 0;

#define PUT(from, n)                                                              \
    do                                                                            \
    {                                                                             \
        size_t m = (n) < sizeof(text) - used - 1 ? (n) : sizeof(text) - used - 1; \
        memcpy(text + used, from, m);                                             \
        used += m;                                                                \
    } while(0)

    for(const char *p = value; *p;)
    {
        if(p[0] == '%' && p[1] == '%')
        {
            PUT(p, 2);
            p += 2;
        }
        else if(p[0] == '%' && p[1] == '&')
        {
            // %&: all the arguments, as written.
            if(count) PUT(starts[0], (size_t)(starts[count - 1] + lengths[count - 1] - starts[0]));

            p += 2;
        }
        else if(p[0] == '%' && isdigit((unsigned char)p[1]))
        {
            char    *end;
            unsigned n = (unsigned)strtoul(p + 1, &end, 10);

            p = end;

            if(*p == '&')
            {
                // %n&: the arguments from the nth on.
                if(n >= 1 && n <= count)
                    PUT(starts[n - 1], (size_t)(starts[count - 1] + lengths[count - 1] - starts[n - 1]));

                p++;
            }
            else if(n == 0)
                PUT(name, length);
            else if(n <= count)
                PUT(starts[n - 1], lengths[n - 1]);
        }
        else
        {
            PUT(p, 1);
            p++;
        }
    }

#undef PUT

    text[used] = '\0';

    if(!expand_text(text, out, size)) out[0] = '\0';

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

static int read_definitions(const char *files, bool remove)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    int   argc = split_arguments(files, storage, sizeof(storage), argv, MAX_NAMES, true), result = 0;

    for(int i = 0; i < argc; i++)
    {
        FILE *file = fopen(argv[i], "r");
        char  line[LINE_MAX_BYTES];

        if(!file)
        {
            err_print("Can't open \"%s\"\n", argv[i]);
            result = 2;
            continue;
        }

        while(fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = '\0';
            line_to_utf8(line, sizeof(line));

            const char *text = line + strspn(line, " \t");

            if(!*text) continue;

            if(remove)
            {
                int at = find_function(text, strcspn(text, " \t="));

                if(at >= 0) remove_function(at);
            }
            else if(!define_function(text))
                result = 1;
        }

        fclose(file);
    }

    return result;
}

static int cmd_function(const char *arguments)
{
    char letters[16];

    arguments = leading_switches(arguments, letters, sizeof(letters));

    if(strchr(letters, 'R')) return read_definitions(arguments, false);

    if(!*arguments)
    {
        pager page = {strchr(letters, 'P') != NULL, 0, 0};

        for(int i = 0; i < function_count; i++)
        {
            out_print("%s=%s\n", functions[i].name, functions[i].value);

            if(!pager_line(&page)) break;
        }

        return 0;
    }

    if(!strpbrk(arguments, " \t="))
    {
        const char *value = user_function_find(arguments, strlen(arguments));

        if(!value)
        {
            err_print("Not a function \"%s\"\n", arguments);
            return 1;
        }

        out_print("%s\n", value);
        return 0;
    }

    return define_function(arguments) ? 0 : 1;
}

static int cmd_unfunction(const char *arguments)
{
    char  letters[16], storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];

    arguments = leading_switches(arguments, letters, sizeof(letters));

    if(strchr(letters, 'R')) return read_definitions(arguments, true);

    int argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true), result = 0;

    for(int i = 0; i < argc; i++)
    {
        if(!strcmp(argv[i], "*"))
        {
            while(function_count) remove_function(function_count - 1);

            continue;
        }

        int at = find_function(argv[i], strlen(argv[i]));

        if(at < 0)
        {
            if(!strchr(letters, 'Q')) err_print("Not a function \"%s\"\n", argv[i]);

            result = 1;
            continue;
        }

        remove_function(at);
    }

    return result;
}

// ----- SETERROR and WHICH

static int cmd_seterror(const char *arguments)
{
    shell.exit_code = atoi(arguments) & 0xFF;

    return shell.exit_code;
}

static int cmd_which(const char *arguments)
{
    char  storage[LINE_MAX_BYTES], path[PATH_BYTES];
    char *argv[MAX_NAMES];
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true), result = 0;

    for(int i = 0; i < argc; i++)
    {
        const char *name  = argv[i];
        const char *value = alias_find(name, strlen(name));

        if(value)
            out_print("%s is an alias : %s\n", name, value);
        else if(builtin_find(name, strlen(name)))
            out_print("%s is an internal command\n", name);
        else if(find_program(name, path, sizeof(path)))
        {
            const char *dot = strrchr(path, '.');
            char        full[PATH_BYTES], handler[LINE_MAX_BYTES];

            if(dos64_truename(path, full, sizeof(full)) < 0) snprintf(full, sizeof(full), "%s", path);

            if(dot && (!strcasecmp(dot, ".BAT") || !strcasecmp(dot, ".BTM")))
                out_print("%s is a batch file : %s\n", name, full);
            else if(executable_extension(path, handler, sizeof(handler)))
                out_print("%s is an executable extension : %s %s\n", name, handler, full);
            else
                out_print("%s is an external : %s\n", name, full);
        }
        else
        {
            out_print("%s is an unknown command\n", name);
            result = 1;
        }
    }

    return result;
}

// ----- What 4DOS had for other systems

/** ON, OFF or nothing; the state shown when nothing is given. */
static int switch_command(const char *arguments, const char *name, bool *state)
{
    while(*arguments == ' ') arguments++;

    if(!strcasecmp(arguments, "ON"))
        *state = true;
    else if(!strcasecmp(arguments, "OFF"))
        *state = false;
    else if(!*arguments)
        out_print("%s is %s\n", name, *state ? "ON" : "OFF");
    else
    {
        err_print("Invalid parameter \"%s\"\n", arguments);
        return 1;
    }

    return 0;
}

static bool loadbtm, swapping, idle = true, transient;

static int cmd_loadbtm(const char *arguments) { return switch_command(arguments, "LOADBTM", &loadbtm); }

static int cmd_lfnfor(const char *arguments) { return switch_command(arguments, "LFNFOR", &shell.lfnfor); }

static int cmd_swapping(const char *arguments)
{
    // DOS64 has no conventional memory to swap the shell out of.
    if(!*arguments) out_print("SWAPPING is %s (DOS64 does not swap the shell)\n", swapping ? "ON" : "OFF");

    return *arguments ? switch_command(arguments, "SWAPPING", &swapping) : 0;
}

static int cmd_idle(const char *arguments)
{
    if(!*arguments)
    {
        out_print("IDLE detection is %s\n", idle ? "ON" : "OFF");
        return 0;
    }

    return switch_command(arguments, "IDLE", &idle);
}

static int cmd_transient(const char *arguments)
{
    int code = switch_command(arguments, "TRANSIENT", &transient);

    // A transient shell ends when its command does, as /C makes it.
    if(!code && transient && *arguments && !shell.permanent) shell.exiting = true;

    return code;
}

static int cmd_loadhigh(const char *arguments)
{
    // DOS64 has no upper memory: the program runs as it would anyway. /L and /S are passed over.
    while(*arguments == ' ') arguments++;

    while(*arguments == '/')
    {
        arguments += strcspn(arguments, " \t");

        while(*arguments == ' ' || *arguments == '\t') arguments++;
    }

    if(!*arguments)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    return run_line(arguments);
}

static int cmd_country(const char *arguments)
{
    unsigned code = country()->country;

    while(*arguments == ' ') arguments++;

    if(!*arguments)
    {
        out_print("Country code: %u\n", code);
        return 0;
    }

    char    *end;
    unsigned wanted = (unsigned)strtoul(arguments, &end, 10);

    while(*end == ' ') end++;

    if(*end || !wanted || wanted > 999)
    {
        err_print("Invalid country code \"%s\"\n", arguments);
        return 1;
    }

    int64_t status = dos64_syscall(DOS64_SYS_NLS_SET_COUNTRY, wanted, 0, 0, 0, 0, 0);

    if(status < 0)
    {
        nls_error(status, "country code", wanted);
        return 1;
    }

    return 0;
}

static int cmd_lock(const char *arguments)
{
    (void)arguments;

    // Windows locked drives against other programs; DOS64 runs one program at a time, and has no such locks.
    return 0;
}

/** START STOP UNIT on the drive named, or the first CD drive: LoEj, with Start to close the tray. */
static int cmd_media(const char *arguments, bool eject)
{
    int drive = 0;

    while(*arguments == ' ' || *arguments == '\t') arguments++;

    if(isalpha((unsigned char)arguments[0]) && arguments[1] == ':')
        drive = toupper((unsigned char)arguments[0]) - 'A' + 1;
    else if(*arguments)
    {
        err_print("Invalid drive \"%s\"\n", arguments);
        return 1;
    }
    else
        for(int d = 1; d <= 26 && !drive; d++)
        {
            // The first drive that takes SCSI commands, disc or no disc: TEST UNIT READY.
            dos64_scsi_request probe  = {.cdb_length = 12};
            int64_t            status = dos64_ioctl(d, DOS64_IOCTL_SCSI, (uint64_t)&probe);

            if(status >= 0 || status == -DOS64_E_GENERAL_FAILURE) drive = d;
        }

    dos64_scsi_request request = {
        .cdb = {0x1B, 0, 0, 0, eject ? 0x02 : 0x03},
          .cdb_length = 12
    };

    if(!drive || dos64_ioctl(drive, DOS64_IOCTL_SCSI, (uint64_t)&request) < 0)
    {
        err_print("%s\n", eject ? "Can't eject media" : "Can't close tray");
        return 1;
    }

    return 0;
}

static int cmd_ejectmedia(const char *arguments) { return cmd_media(arguments, true); }

static int cmd_closetray(const char *arguments) { return cmd_media(arguments, false); }

static int cmd_start(const char *arguments)
{
    // START opened OS/2 and Windows sessions; DOS64 runs the command here, when it has finished with this one.
    while(*arguments == ' ') arguments++;

    if(*arguments == '"')
    {
        const char *close = strchr(arguments + 1, '"');

        arguments = close ? close + 1 : arguments + strlen(arguments);
    }

    while(*arguments == ' ' || *arguments == '/')
    {
        if(*arguments == '/') arguments += strcspn(arguments, " \t");

        while(*arguments == ' ' || *arguments == '\t') arguments++;
    }

    if(!*arguments) return 0;

    err_print("DOS64 runs one program at a time: START runs it here\n");
    return run_line(arguments);
}

static int cmd_title(const char *arguments)
{
    (void)arguments;

    // A window's title, and DOS64's console has no window.
    return 0;
}

const builtin misc_builtins[] = {
    { "CLOSETRAY",  cmd_closetray},
    {   "COUNTRY",    cmd_country},
    {"EJECTMEDIA", cmd_ejectmedia},
    {  "FUNCTION",   cmd_function},
    {      "IDLE",       cmd_idle},
    {    "LFNFOR",     cmd_lfnfor},
    {        "LH",   cmd_loadhigh},
    {   "LOADBTM",    cmd_loadbtm},
    {  "LOADHIGH",   cmd_loadhigh},
    {      "LOCK",       cmd_lock},
    {  "SETERROR",   cmd_seterror},
    {     "START",      cmd_start},
    {  "SWAPPING",   cmd_swapping},
    {     "TITLE",      cmd_title},
    { "TRANSIENT",  cmd_transient},
    {"UNFUNCTION", cmd_unfunction},
    {    "UNLOCK",       cmd_lock},
    {     "WHICH",      cmd_which},
    {        NULL,           NULL},
};
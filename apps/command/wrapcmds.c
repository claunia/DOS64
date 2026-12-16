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
 * @file wrapcmds.c
 * @brief COMMAND.COM's EXCEPT and GLOBAL: commands that run another command over files or directories.
 *
 * EXCEPT hides the files it is given while the command runs, as 4DOS does. GLOBAL runs the command in the current
 * directory and in each directory under it. Both get their text unexpanded, and expand the parts they take
 * themselves, so that the command is expanded as it runs.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dos64/dos64.h>

#include "command.h"

#define MAX_NAMES 64

// ----- Helpers

static const char *skip_blanks(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** The ) closing the ( at @p open, past quotes and nested groups; NULL when there is none. */
static const char *group_end(const char *open)
{
    int  depth = 0;
    char quote = 0;

    for(const char *p = open; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"')
            quote = '"';
        else if(*p == '(')
            depth++;
        else if(*p == ')' && --depth == 0)
            return p;
    }

    return NULL;
}

/** The first ( outside quotes and ranges in @p text, or [ too with @p brackets; NULL when there is none. */
static const char *group_start(const char *text, bool brackets)
{
    char quote = 0;

    for(const char *p = text; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"')
            quote = '"';
        else if(p[0] == '/' && p[1] == '[')
        {
            // A range, such as /[s0,1k].
            const char *end = strchr(p, ']');

            if(!end) return NULL;

            p = end;
        }
        else if(*p == '(' || (brackets && *p == '['))
            return p;
    }

    return NULL;
}

/**
 * Reads the switches before the file list: ranges, /I"text" and the one-letter switches in @p letters, which are set
 * in @p on. False, with an error shown, for any other switch.
 */
static bool leading_switches(const char *text, const char *letters, char *on, size_t on_size, shell_ranges *ranges,
                             bool *has_ranges, char *description, size_t description_size, bool *has_description)
{
    char rest[LINE_MAX_BYTES];

    if(!ranges_strip(text, rest, sizeof(rest), ranges, has_ranges)) return false;

    size_t count = 0;

    for(const char *p = skip_blanks(rest); *p; p = skip_blanks(p))
    {
        if(*p != '/' && *p != '-')
        {
            err_print("Invalid parameter \"%s\"\n", p);
            return false;
        }

        char letter = (char)toupper((unsigned char)p[1]);

        if(letter == 'I' && description)
        {
            p += 2;

            const char *start = p, *end;

            if(*p == '"')
            {
                start = p + 1;
                end   = strchr(start, '"');

                if(!end) end = start + strlen(start);

                p = *end ? end + 1 : end;
            }
            else
                p = end = p + strcspn(p, " \t");

            snprintf(description, description_size, "%.*s", (int)(end - start), start);
            *has_description = true;
            continue;
        }

        // Switches can come together: /HQ.
        for(p++; *p && *p != ' ' && *p != '\t' && *p != '/'; p++)
        {
            letter = (char)toupper((unsigned char)*p);

            if(*p == ':' || !strchr(letters, letter))
            {
                err_print("Invalid option: /%c\n", *p);
                return false;
            }

            if(count + 1 < on_size && !strchr(on, letter))
            {
                on[count++] = letter;
                on[count]   = '\0';
            }
        }
    }

    return true;
}

/** Calls @p visit for each name in @p list, blank separated, @file meaning the names in a file, one per line. */
static bool each_listed(const char *list, bool (*visit)(void *context, const char *name), void *context)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    int   argc = split_arguments(list, storage, sizeof(storage), argv, MAX_NAMES, true);

    for(int i = 0; i < argc; i++)
    {
        if(argv[i][0] != '@' || !argv[i][1])
        {
            if(!visit(context, argv[i])) return false;

            continue;
        }

        FILE *file = fopen(argv[i] + 1, "r");

        if(!file)
        {
            err_print("File not found \"%s\"\n", argv[i] + 1);
            return false;
        }

        char line[LINE_MAX_BYTES];
        bool going = true;

        while(going && fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = '\0';

            const char *name = skip_blanks(line);

            if(*name) going = visit(context, name);
        }

        fclose(file);

        if(!going) return false;
    }

    return true;
}

// ----- EXCEPT

typedef struct
{
    char     path[PATH_BYTES];
    uint32_t attributes;
} hidden_file;

typedef struct
{
    file_selection selection;
    hidden_file   *files;
    size_t         count, capacity;
} except_state;

static bool except_hide(void *context, const char *path, const dos64_find_data *data)
{
    except_state *state = context;

    // Hidden already: the command passes it over anyway, and it stays hidden.
    if(data->info.attributes & DOS64_ATTR_HIDDEN) return true;

    if(state->count == state->capacity)
    {
        size_t       capacity = state->capacity ? state->capacity * 2 : 16;
        hidden_file *files    = realloc(state->files, capacity * sizeof(*files));

        if(!files)
        {
            err_print("Not enough memory\n");
            return false;
        }

        state->files    = files;
        state->capacity = capacity;
    }

    hidden_file *file = &state->files[state->count];

    snprintf(file->path, sizeof(file->path), "%s", path);
    file->attributes = data->info.attributes & ~(uint32_t)DOS64_ATTR_DIRECTORY;

    if(dos64_set_attributes(path, file->attributes | DOS64_ATTR_HIDDEN) >= 0) state->count++;

    return true;
}

static bool except_name(void *context, const char *name)
{
    except_state *state = context;

    files_each(name, &state->selection, except_hide, state);
    return !shell.interrupted;
}

static int cmd_except(const char *arguments)
{
    except_state state = {0};
    shell_ranges ranges;
    char         description[128] = "", on[8] = "", list[LINE_MAX_BYTES], expanded[LINE_MAX_BYTES];
    bool         has_ranges = false, has_description = false;
    const char  *open = group_start(arguments, false), *close = open && *open == '(' ? group_end(open) : NULL;

    if(!close || !*skip_blanks(close + 1))
    {
        err_print("Usage: EXCEPT [/I\"text\"] (file...) command\n");
        return 1;
    }

    char head[LINE_MAX_BYTES];

    snprintf(head, sizeof(head), "%.*s", (int)(open - arguments), arguments);

    if(!leading_switches(head, "", on, sizeof(on), &ranges, &has_ranges, description, sizeof(description),
                         &has_description))
        return 1;

    snprintf(list, sizeof(list), "%.*s", (int)(close - open - 1), open + 1);

    if(!expand_text(list, expanded, sizeof(expanded))) return 1;

    state.selection.directories = true;
    state.selection.ranges      = has_ranges ? &ranges : NULL;
    state.selection.description = has_description ? description : NULL;

    int code = 1;

    if(each_listed(expanded, except_name, &state) && !shell.interrupted) code = run_line(skip_blanks(close + 1));

    // What was hidden is shown again, however the command ended.
    for(size_t i = 0; i < state.count; i++) dos64_set_attributes(state.files[i].path, state.files[i].attributes);

    free(state.files);
    return code;
}

// ----- GLOBAL

typedef struct
{
    const char *command;
    char       *on;
    int         code;
    bool        stop;
} global_state;

static bool global_on(const global_state *state, char letter) { return strchr(state->on, letter) != NULL; }

/** Runs the command in @p directory and then in the directories under it. */
static void global_in(global_state *state, const char *directory, int depth)
{
    if(state->stop || depth > 64) return;

    if(chdir(directory) != 0)
    {
        err_print("Invalid directory \"%s\"\n", directory);
        return;
    }

    char here[PATH_BYTES];

    if(!getcwd(here, sizeof(here))) snprintf(here, sizeof(here), "%s", directory);

    bool run = true;

    // With /P the prompt follows the name.
    bool ask = global_on(state, 'P');

    if(!global_on(state, 'Q')) out_print("\nGLOBAL: %s%s", here, ask ? "" : "\n");

    if(ask)
    {
        switch(prompt_choice(global_on(state, 'Q') ? here : "", "YNR"))
        {
            case 'Y':
                break;
            case 'R':
                // The rest without asking.
                memmove(strchr(state->on, 'P'), strchr(state->on, 'P') + 1, strlen(strchr(state->on, 'P')));
                break;
            case 'N':
                run = false;
                break;
            default:
                state->stop = true;
                return;
        }
    }

    if(run)
    {
        state->code = run_line(state->command);

        // Back where it was, should the command have gone elsewhere.
        chdir(here);

        if(shell.interrupted || break_check() || shell.exiting || (state->code && !global_on(state, 'I')))
        {
            state->stop = true;
            return;
        }
    }

    // The directories under it, found before any is entered.
    dos64_find_data data;
    char          **names = NULL;
    size_t          count = 0, capacity = 0;
    unsigned        mask   = DOS64_ATTR_DIRECTORY | (global_on(state, 'H') ? DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM : 0);
    int64_t         handle = dos64_find_first("*", mask, &data);

    if(handle >= 0)
    {
        do
        {
            if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, ".."))
                continue;

            if(count == capacity)
            {
                capacity      = capacity ? capacity * 2 : 16;
                char **bigger = realloc(names, capacity * sizeof(*names));

                if(!bigger) break;

                names = bigger;
            }

            names[count] = strdup(data.name);

            if(names[count]) count++;
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    for(size_t i = 0; i < count; i++)
    {
        if(!state->stop)
        {
            char path[PATH_BYTES];

            snprintf(path, sizeof(path), "%s%s%s", here, here[strlen(here) - 1] == '\\' ? "" : "\\", names[i]);
            global_in(state, path, depth + 1);
        }

        free(names[i]);
    }

    free(names);
}

static int cmd_global(const char *arguments)
{
    char on[8] = "", head[LINE_MAX_BYTES], start[PATH_BYTES];

    // The switches come first; the command is what follows them.
    const char *command = skip_blanks(arguments);

    while(*command == '/') command = skip_blanks(command + strcspn(command, " \t"));

    snprintf(head, sizeof(head), "%.*s", (int)(command - arguments), arguments);

    shell_ranges ranges;
    bool         has_ranges = false;

    if(!leading_switches(head, "HIPQ", on, sizeof(on), &ranges, &has_ranges, NULL, 0, NULL)) return 1;

    if(!*command)
    {
        err_print("Usage: GLOBAL [/H /I /P /Q] command\n");
        return 1;
    }

    if(!getcwd(start, sizeof(start)))
    {
        err_print("Invalid directory\n");
        return 1;
    }

    global_state state = {command, on, 0, false};

    global_in(&state, start, 0);
    chdir(start);

    return state.code;
}

const builtin wrap_builtins[] = {
    {"EXCEPT", cmd_except, true},
    {"GLOBAL", cmd_global, true},
    {NULL, NULL},
};
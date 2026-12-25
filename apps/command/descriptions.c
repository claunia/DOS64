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
 * @file descriptions.c
 * @brief COMMAND.COM's file descriptions: DESCRIPT.ION, DESCRIBE, and keeping descriptions with the files.
 *
 * Each directory keeps its files' descriptions in a hidden file, DESCRIPT.ION unless DescriptionName says otherwise.
 * COPY, MOVE, REN, DEL and RD keep it right as they work, unless Descriptions is off. A file with no descriptions left
 * is deleted.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/descript.h>
#include <shell/select.h>

#include "command.h"

#define MAX_NAMES 128

/** Splits @p path into the description file of its directory and its own name. */
static void split(const char *path, char *file, size_t file_size, const char **name)
{
    const char *slash = strrchr(path, '\\');
    size_t      directory;

    if(slash)
        directory = (size_t)(slash - path + 1);
    else if(isalpha((unsigned char)path[0]) && path[1] == ':')
        directory = 2;
    else
        directory = 0;

    snprintf(file, file_size, "%.*s%s", (int)directory, path, shell.description_name);
    *name = path + directory;
}

char *descriptions_load(const char *directory, size_t *length)
{
    char   path[PATH_BYTES];
    size_t n = strlen(directory);

    snprintf(path, sizeof(path), "%s%s%s", directory,
             n && directory[n - 1] != '\\' && directory[n - 1] != ':' ? "\\" : "", shell.description_name);

    int fd = dos64_open(path, DOS64_OPEN_READ, 0);

    *length = 0;

    if(fd < 0) return NULL;

    long  size = dos64_seek(fd, 0, DOS64_SEEK_END);
    char *text = size > 0 ? malloc((size_t)size + 1) : NULL;

    if(text && (dos64_seek(fd, 0, DOS64_SEEK_SET) != 0 || dos64_read(fd, text, (size_t)size) != size))
    {
        free(text);
        text = NULL;
    }

    dos64_close(fd);

    if(text)
    {
        text[size] = '\0';
        *length    = (size_t)size;
        text       = text_to_utf8(text, length);
    }

    return text;
}

bool description_get(const char *path, char *out, size_t size)
{
    char        file[PATH_BYTES], directory[PATH_BYTES];
    const char *name;
    size_t      length;

    out[0] = '\0';
    split(path, file, sizeof(file), &name);
    snprintf(directory, sizeof(directory), "%.*s", (int)(name - path), path);

    char *text  = descriptions_load(directory, &length);
    bool  found = text && shell_description_find(text, length, name, out, size);

    free(text);
    return found;
}

bool description_set(const char *path, const char *description)
{
    char        file[PATH_BYTES], directory[PATH_BYTES];
    const char *name;
    size_t      length, result_length;
    char       *result;

    split(path, file, sizeof(file), &name);
    snprintf(directory, sizeof(directory), "%.*s", (int)(name - path), path);

    char *text = descriptions_load(directory, &length);
    bool  had  = text != NULL;
    bool  ok   = shell_description_set(text ? text : "", length, name, description, &result, &result_length);

    free(text);

    if(!ok) return false;

    if(!result_length)
    {
        // No descriptions left: no file.
        if(had)
        {
            // It is hidden, which keeps it from being deleted as it is.
            dos64_set_attributes(file, 0);
            dos64_delete(file);
        }

        free(result);
        return true;
    }

    int fd = dos64_open(file, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(fd < 0)
    {
        free(result);
        return false;
    }

    ok = dos64_write(fd, result, result_length) == (int64_t)result_length;
    dos64_close(fd);
    free(result);

    // A new description file is hidden; one the user showed stays shown.
    if(!had) dos64_set_attributes(file, DOS64_ATTR_HIDDEN | DOS64_ATTR_ARCHIVE);

    return ok;
}

void description_copy(const char *from, const char *to)
{
    char description[LINE_MAX_BYTES];

    if(!shell.descriptions || !description_get(from, description, sizeof(description))) return;

    description_set(to, description);
}

void description_move(const char *from, const char *to)
{
    char description[LINE_MAX_BYTES];

    if(!shell.descriptions) return;

    bool had = description_get(from, description, sizeof(description));

    description_set(from, NULL);

    if(had) description_set(to, description);
}

void description_remove(const char *path)
{
    if(shell.descriptions) description_set(path, NULL);
}

// ----- DESCRIBE

typedef struct
{
    const char *description;  ///< Given on the command line, or NULL to ask.
    bool        stop;
    int         result;
} describe_state;

static bool describe_one(void *context, const char *path, const dos64_find_data *data)
{
    describe_state *state = context;
    char            text[LINE_MAX_BYTES];

    (void)data;

    if(state->description)
        snprintf(text, sizeof(text), "%s", state->description);
    else
    {
        char current[LINE_MAX_BYTES];

        // The description there is given to edit.
        description_get(path, current, sizeof(current));
        out_print("Describe \"%s\" : ", listed_name(data));

        if(!read_input_line(current, text, sizeof(text)) || shell.interrupted)
        {
            state->stop = true;
            return false;
        }
    }

    if(!description_set(path, text))
    {
        char shown[LISTED_BYTES];

        err_print("Can't write the description of \"%s\"\n", listed_made_path(path, shown, sizeof(shown)));
        state->result = 1;
    }

    return true;
}

static int cmd_describe(const char *arguments)
{
    char           storage[LINE_MAX_BYTES], description[LINE_MAX_BYTES] = "";
    char          *argv[MAX_NAMES], *names[MAX_NAMES];
    int            argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, false), count = 0;
    file_selection selection = {.directories = true};
    describe_state state     = {NULL, false, 0};
    switches       found     = {0};

    for(int i = 0; i < argc; i++)
    {
        char *a = argv[i];

        if(!dos64_strnicmp(a, "/D", 2))
        {
            // /D: what follows is the description.
            snprintf(description, sizeof(description), "%s", a + 2);
            state.description = description;
        }
        else if(!dos64_strnicmp(a, "/A:", 3))
        {
            found.has_attributes = true;
            snprintf(found.attributes, sizeof(found.attributes), "%s", a + 3);
        }
        else if(!dos64_strnicmp(a, "/I", 2))
        {
            found.has_description = true;
            snprintf(found.description, sizeof(found.description), "%s", a + 2);
        }
        else if(a[0] == '"' && i == argc - 1 && count && dos64_get_attributes(a) < 0)
        {
            // A quoted last argument that names no file is the description.
            snprintf(description, sizeof(description), "%s", a);
            state.description = description;
        }
        else if(count < MAX_NAMES)
            names[count++] = a;
    }

    // The description loses its quotes.
    size_t length = strlen(description);

    if(length >= 2 && description[0] == '"' && description[length - 1] == '"')
    {
        memmove(description, description + 1, length - 2);
        description[length - 2] = '\0';
    }

    if(!count)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    if(!selection_from_switches(&found, &selection)) return 1;

    for(int i = 0; i < count && !state.stop; i++)
    {
        char   name[PATH_BYTES];
        size_t n = 0;

        for(const char *p = names[i]; *p && n + 1 < sizeof(name); p++)
            if(*p != '"') name[n++] = *p;

        name[n] = '\0';

        if(!files_each(name, &selection, describe_one, &state))
        {
            file_not_found(name);
            state.result = 2;
        }
    }

    return state.result;
}

const builtin description_builtins[] = {
    {"DESCRIBE", cmd_describe},
    {      NULL,         NULL},
};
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
 * @file filecmds.c
 * @brief COMMAND.COM's file commands: TYPE, DEL and ERASE, and REN and RENAME.
 *
 * Each takes 4DOS's file selection: wildcards, several names, include lists, /A:, description matching (/I) and the
 * date, time, size and exclusion ranges.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/select.h>

#include "command.h"

#define MAX_NAMES 128

/** The full name of @p path, for messages; @p path itself when it has none. */
static const char *full_name(const char *path, char *out, size_t size)
{
    if(dos64_truename(path, out, size) < 0) snprintf(out, size, "%s", path);

    return out;
}

static const char *plural(unsigned long count) { return count == 1 ? "file" : "files"; }

// ----- TYPE

typedef struct
{
    bool          numbers;
    pager         page;
    bool          stop;
    unsigned long line;
} type_state;

static bool type_file(void *context, const char *path, const dos64_find_data *data)
{
    type_state *state = context;

    if(data->info.attributes & DOS64_ATTR_DIRECTORY) return true;

    int handle = (int)system_result(dos64_open(file_passwords(path), DOS64_OPEN_READ, 0));

    if(handle < 0)
    {
        char shown[LISTED_BYTES];

        if(!password_refused(path)) err_print("Can't open \"%s\"\n", listed_made_path(path, shown, sizeof(shown)));
        return true;
    }

    char    buffer[4096];
    int64_t got;
    bool    line_start = true;
    char    previous   = 0;

    // On the console a bare LF starts a line too, as in files from other systems; a file gets the bytes as they are.
    bool console = dos64_is_console(1);

    state->line = 0;

    while(!state->stop && !shell.interrupted && (got = dos64_read(handle, buffer, sizeof(buffer))) > 0)
    {
        // Text ends at Ctrl-Z.
        char *end = memchr(buffer, 0x1A, (size_t)got);

        if(end) got = end - buffer;

        if(!state->numbers && !state->page.enabled)
        {
            if(console)
                write_text(1, buffer, (size_t)got);
            else
                dos64_write(1, buffer, (size_t)got);
        }
        else
            for(int64_t i = 0; i < got && !state->stop; i++)
            {
                if(line_start && state->numbers) out_print("%5lu: ", ++state->line);

                if(console && buffer[i] == '\n' && previous != '\r')
                    dos64_write(1, "\r\n", 2);
                else
                    dos64_write(1, &buffer[i], 1);

                previous   = buffer[i];
                line_start = buffer[i] == '\n';

                if(line_start && !pager_line(&state->page)) state->stop = true;
            }

        if(end) break;
    }

    dos64_close(handle);

    return !state->stop;
}

/** Whether @p name is a character device, such as COM2, which TYPE reads until Ctrl-Z. */
static bool is_char_device(const char *name)
{
    int fd = dos64_open(name, DOS64_OPEN_READ, 0);

    if(fd < 0) return false;

    int64_t info = dos64_ioctl(fd, DOS64_IOCTL_GET_INFO, 0);

    dos64_close(fd);

    return info >= 0 && (info & DOS64_DEVICE_CHAR);
}

static int cmd_type(const char *arguments)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    switches       found;
    int            argc      = command_line(arguments, storage, sizeof(storage), argv, MAX_NAMES, &found);
    file_selection selection = {0};
    type_state     state     = {
        has_switch(&found, 'L'), {has_switch(&found, 'P'), 0, 0},
          false, 0
    };
    int result = 0;

    if(!argc)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    if(!selection_from_switches(&found, &selection)) return 1;

    for(int i = 0; i < argc && !state.stop; i++)
        if(is_char_device(argv[i]))
        {
            dos64_find_data data = {0};

            type_file(&state, argv[i], &data);
        }
        else if(files_each(argv[i], &selection, type_file, &state) == 0)
        {
            file_not_found(argv[i]);
            result = 2;
        }

    return result;
}

// ----- DEL

typedef struct
{
    switches           found;
    bool               quiet;   ///< /Q or /T: no names.
    bool               prompt;  ///< /P, until R.
    bool               stop;
    unsigned long      count;
    unsigned long long bytes;
} delete_state;

/** Overwrites a file with zeros: DEL /W. */
static void wipe(const char *path, uint64_t size)
{
    int handle = dos64_open(path, DOS64_OPEN_WRITE, 0);

    if(handle < 0) return;

    char zeros[4096] = {0};

    while(size)
    {
        size_t n = size < sizeof(zeros) ? (size_t)size : sizeof(zeros);

        if(dos64_write(handle, zeros, n) != (int64_t)n) break;

        size -= n;
    }

    dos64_close(handle);
}

static bool delete_file(void *context, const char *path, const dos64_find_data *data)
{
    delete_state *state = context;
    char          full[PATH_BYTES];

    if(data->info.attributes & DOS64_ATTR_DIRECTORY) return true;

    full_name(path, full, sizeof(full));

    // As it is shown: each name the code page does not spell by its alias.
    char shown[LISTED_BYTES];

    listed_path(full, shown, sizeof(shown));

    if((data->info.attributes & (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)) &&
       !has_switch(&state->found, 'Z'))
    {
        system_result(-DOS64_E_ACCESS_DENIED);

        if(!has_switch(&state->found, 'E')) err_print("Can't delete \"%s\"\n", shown);

        return true;
    }

    if(state->prompt)
    {
        char question[PATH_BYTES + 16];

        snprintf(question, sizeof(question), "Delete %s", shown);

        switch(prompt_choice(question, "YNR"))
        {
            case 'N':
                return true;
            case 'R':
                state->prompt = false;
                break;
            case 'Y':
                break;
            default:
                state->stop = true;
                return false;
        }
    }

    if(!state->quiet) out_print("Deleting %s\n", shown);

    if(!has_switch(&state->found, 'N'))
    {
        if(has_switch(&state->found, 'Z') && (data->info.attributes & DOS64_ATTR_READ_ONLY))
            dos64_set_attributes(file_passwords(path), data->info.attributes & ~DOS64_ATTR_READ_ONLY);

        if(has_switch(&state->found, 'W')) wipe(file_passwords(path), data->info.size);

        if(system_result(dos64_delete(file_passwords(path))) < 0)
        {
            if(!has_switch(&state->found, 'E') && !password_refused(full)) err_print("Can't delete \"%s\"\n", shown);

            return true;
        }

        description_remove(path);
    }

    state->count++;
    state->bytes += data->info.size;

    return true;
}

/** Removes the empty directories under @p directory, deepest first: DEL /X. */
static void remove_empty(const char *directory, int depth)
{
    char            search[PATH_BYTES];
    dos64_find_data data;
    char           *names[256];
    int             count = 0;

    snprintf(search, sizeof(search), "%s*", directory);

    int64_t handle = dos64_find_first(search, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &data);

    if(handle < 0) return;

    do
        if((data.info.attributes & DOS64_ATTR_DIRECTORY) && strcmp(data.name, ".") && strcmp(data.name, "..") &&
           count < 256)
            names[count++] = strdup(data.name);
    while(dos64_find_next(handle, &data) >= 0);

    dos64_find_close(handle);

    for(int i = 0; i < count; i++)
    {
        char path[PATH_BYTES];

        if(!names[i]) continue;

        snprintf(path, sizeof(path), "%s%s\\", directory, names[i]);

        if(depth < 64) remove_empty(path, depth + 1);

        path[strlen(path) - 1] = '\0';
        dos64_rmdir(path);
        free(names[i]);
    }
}

/** The directory part of @p spec, with its separator, for DEL /X. */
static void directory_of(const char *spec, char *out, size_t size)
{
    if(names_directory(spec))
    {
        size_t length = strlen(spec);

        snprintf(out, size, "%s%s", spec, length && spec[length - 1] != '\\' && spec[length - 1] != ':' ? "\\" : "");
        return;
    }

    const char *slash = strrchr(spec, '\\');
    size_t      n = slash ? (size_t)(slash - spec + 1) : (isalpha((unsigned char)spec[0]) && spec[1] == ':' ? 2 : 0);

    snprintf(out, size, "%.*s", (int)n, spec);
}

static int cmd_del(const char *arguments)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    delete_state   state     = {0};
    int            argc      = command_line(arguments, storage, sizeof(storage), argv, MAX_NAMES, &state.found);
    file_selection selection = {0};
    int            result    = 0;

    if(!argc)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    if(!selection_from_switches(&state.found, &selection)) return 1;

    selection.hidden   = has_switch(&state.found, 'Z');
    selection.recurse  = has_switch(&state.found, 'S');
    selection.contents = true;
    state.quiet        = has_switch(&state.found, 'Q') || has_switch(&state.found, 'T');
    state.prompt       = has_switch(&state.found, 'P');

    for(int i = 0; i < argc && !state.stop; i++)
    {
        // A whole directory, or wildcards alone, is confirmed first.
        if(!has_switch(&state.found, 'Y') && (names_directory(argv[i]) || only_wildcards(argv[i])))
        {
            char full[PATH_BYTES], shown[LISTED_BYTES], question[LISTED_BYTES + 32];

            full_name(argv[i], full, sizeof(full));

            if(names_directory(argv[i])) strncat(full, full[strlen(full) - 1] == '\\' ? "*.*" : "\\*.*", 5);

            // Each name the code page does not spell by its alias, as DIR lists it.
            snprintf(question, sizeof(question), "Delete %s, are you sure",
                     listed_given_path(full, shown, sizeof(shown)));

            if(prompt_choice(question, "YN") != 'Y') continue;
        }

        if(files_each(argv[i], &selection, delete_file, &state) == 0)
        {
            if(!has_switch(&state.found, 'E')) file_not_found(argv[i]);

            result = 2;
        }

        if(has_switch(&state.found, 'X') && !has_switch(&state.found, 'N'))
        {
            char directory[PATH_BYTES];

            directory_of(argv[i], directory, sizeof(directory));
            remove_empty(directory, 0);
        }
    }

    if(!has_switch(&state.found, 'Q'))
        out_print("%6lu %s deleted %15llu bytes freed\n", state.count, plural(state.count), state.bytes);

    return state.count ? result : (result ? result : 1);
}

// ----- REN

typedef struct
{
    switches      found;
    const char   *target;  ///< The new name, as given.
    bool          into;    ///< The target is a directory: files keep their names in it.
    bool          prompt;
    bool          stop;
    unsigned long count;
    int           result;
} rename_state;

static bool rename_file(void *context, const char *path, const dos64_find_data *data)
{
    rename_state *state = context;
    char          target[PATH_BYTES], name[PATH_BYTES], directory[PATH_BYTES];
    const char   *slash = strrchr(path, '\\');

    // Where it goes: into a directory, or under the new name in the target's directory or its own.
    if(state->into)
    {
        size_t length = strlen(state->target);

        snprintf(target, sizeof(target), "%s%s%s", state->target,
                 length && state->target[length - 1] != '\\' ? "\\" : "", data->name);
    }
    else
    {
        const char *pattern     = state->target;
        const char *target_name = strrchr(pattern, '\\');

        if(target_name)
        {
            snprintf(directory, sizeof(directory), "%.*s", (int)(target_name - pattern + 1), pattern);
            pattern = target_name + 1;
        }
        else if(slash)
            snprintf(directory, sizeof(directory), "%.*s", (int)(slash - path + 1), path);
        else if(isalpha((unsigned char)path[0]) && path[1] == ':')
            snprintf(directory, sizeof(directory), "%.2s", path);
        else
            directory[0] = '\0';

        if(!shell_wildcard_target(pattern, data->name, name, sizeof(name)))
        {
            char shown[LISTED_BYTES];

            err_print("File name too long \"%s\"\n", listed_given_path(pattern, shown, sizeof(shown)));
            state->result = 1;
            return true;
        }

        snprintf(target, sizeof(target), "%s%s", directory, name);
    }

    char from[PATH_BYTES], to[PATH_BYTES];

    full_name(path, from, sizeof(from));
    full_name(target, to, sizeof(to));

    // As they are shown: each name the code page does not spell by its alias, the new one by the alias it will get.
    char shown_from[LISTED_BYTES], shown_to[LISTED_BYTES];

    listed_made_path(from, shown_from, sizeof(shown_from));
    listed_made_path(to, shown_to, sizeof(shown_to));

    if(state->prompt)
    {
        char question[LISTED_BYTES * 2 + 16];

        snprintf(question, sizeof(question), "Rename %s -> %s", shown_from, shown_to);

        switch(prompt_choice(question, "YNR"))
        {
            case 'N':
                return true;
            case 'R':
                state->prompt = false;
                break;
            case 'Y':
                break;
            default:
                state->stop = true;
                return false;
        }
    }

    if(!has_switch(&state->found, 'Q') && !has_switch(&state->found, 'T'))
        out_print("%s -> %s\n", shown_from, shown_to);

    if(!has_switch(&state->found, 'N') && system_result(dos64_rename(file_passwords(path), file_passwords(target))) < 0)
    {
        if(!has_switch(&state->found, 'E') && !password_refused(from))
            err_print("Can't rename \"%s\" to \"%s\"\n", shown_from, shown_to);

        state->result = 1;
        return true;
    }

    if(!has_switch(&state->found, 'N')) description_move(path, target);

    state->count++;

    return true;
}

static int cmd_ren(const char *arguments)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    rename_state   state     = {0};
    int            argc      = command_line(arguments, storage, sizeof(storage), argv, MAX_NAMES, &state.found);
    file_selection selection = {0};

    if(argc < 2)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    if(!selection_from_switches(&state.found, &selection)) return 1;

    state.target = argv[argc - 1];
    state.prompt = has_switch(&state.found, 'P');

    size_t length = strlen(state.target);

    // A target ending in \, or naming a directory, takes the files in under their names.
    state.into = (length && state.target[length - 1] == '\\') || names_directory(state.target);

    for(int i = 0; i < argc - 1 && !state.stop; i++)
    {
        // Directories are renamed when named alone, or with /S.
        selection.directories = has_switch(&state.found, 'S') || !shell_has_wildcards(argv[i]);

        if(state.into && names_directory(argv[i]) && !has_switch(&state.found, 'S')) state.into = false;

        if(files_each(argv[i], &selection, rename_file, &state) == 0)
        {
            if(!has_switch(&state.found, 'E')) file_not_found(argv[i]);

            state.result = 2;
        }
    }

    if(!has_switch(&state.found, 'Q')) out_print("%6lu %s renamed\n", state.count, plural(state.count));

    return state.count ? state.result : (state.result ? state.result : 1);
}

const builtin file_builtins[] = {
    {   "DEL",  cmd_del},
    { "ERASE",  cmd_del},
    {   "REN",  cmd_ren},
    {"RENAME",  cmd_ren},
    {  "TYPE", cmd_type},
    {    NULL,     NULL},
};
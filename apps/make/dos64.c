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
 * @file dos64.c
 * @brief DOS64's layer of GNU make: file status, directories, wildcards, commands and temporary files on DOS64's API.
 */

#include "makeint.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

/** Sets errno from a DOS64 error; returns -1. */
static int fail(int64_t result)
{
    errno = dos64_to_errno(result);

    return -1;
}

static int is_separator(char c) { return c == '\\' || c == '/'; }

/** A file's local time as UTC, as time() gives it: mktime() takes local time in CONFIG.SYS's zone (D257). */
static time_t to_time(const dos64_time *time)
{
    struct tm tm = {0};

    if(time->year == 0) return 0;

    tm.tm_year  = time->year - 1900;
    tm.tm_mon   = time->month - 1;
    tm.tm_mday  = time->day;
    tm.tm_hour  = time->hour;
    tm.tm_min   = time->minute;
    tm.tm_sec   = time->second;
    tm.tm_isdst = -1;

    return mktime(&tm);
}

int dos64_make_get_status(const char *name, dos64_make_status *status)
{
    size_t          length    = strlen(name);
    size_t          root      = length >= 2 && name[1] == ':' ? 2 : 0;
    int             directory = 0;
    char           *path;
    dos64_file_info info;
    int64_t         result;

    if(length == 0)
    {
        errno = ENOENT;
        return -1;
    }

    path = alloca(length + 1);
    memcpy(path, name, length + 1);

    // "name\" and "name\." name a directory; a root keeps its separator.
    for(;;)
    {
        if(length > root + 1 && is_separator(path[length - 1]))
            path[--length] = '\0';
        else if(length > root + 2 && path[length - 1] == '.' && is_separator(path[length - 2]))
            path[--length] = '\0';
        else
            break;

        directory = 1;
    }

    result = dos64_get_info(path, &info);

    if(result < 0) return fail(result);

    status->directory = (info.attributes & DOS64_ATTR_DIRECTORY) != 0;
    status->modified  = to_time(&info.modified);

    if(directory && !status->directory)
    {
        errno = ENOTDIR;
        return -1;
    }

    return 0;
}

char *dos64_make_full_path(const char *name)
{
    char path[1024];

    if(dos64_truename(name, path, sizeof(path)) < 0) return xstrdup(name);

    return xstrdup(path);
}

/** Makes @p path the current directory and its drive, when it names one, the current drive: DOS64's CHDIR changes a
 * drive's directory only, as DOS's did. */
static int64_t change_directory(const char *path)
{
    int64_t result = dos64_chdir(path);

    if(result >= 0 && path[0] && path[1] == ':')
        result = dos64_set_drive((path[0] >= 'a' && path[0] <= 'z' ? path[0] - 'a' : path[0] - 'A'));

    return result;
}

int dos64_make_chdir(const char *path)
{
    int64_t result = change_directory(path);

    return result < 0 ? fail(result) : 0;
}

char *dos64_make_getcwd(char *buffer, size_t size)
{
    int64_t result = dos64_getcwd(0, buffer, size);

    if(result < 0)
    {
        fail(result);
        return NULL;
    }

    return buffer;
}

struct dos64_make_directory
{
    int64_t         search;  ///< The search handle, or -1 after the last name.
    int             first;   ///< 1 while the first match, found when opening, is not given yet.
    dos64_find_data found;
};

/** The pattern that finds every name in the directory @p name. */
static char *every_name(const char *name)
{
    size_t length  = strlen(name);
    char  *pattern = xmalloc(length + 5);

    memcpy(pattern, name, length);

    if(length > 0 && !is_separator(name[length - 1]) && name[length - 1] != ':') pattern[length++] = '\\';

    strcpy(pattern + length, "*.*");

    return pattern;
}

/** The attributes a search asks for: every file and directory but the volume label. */
#define EVERY_ENTRY \
    (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY | DOS64_ATTR_ARCHIVE)

dos64_make_directory *dos64_make_open_directory(const char *name)
{
    dos64_make_directory *directory = xmalloc(sizeof(*directory));
    char                 *pattern   = every_name(name);
    dos64_make_status     status;

    if(dos64_make_get_status(name, &status) < 0 || !status.directory)
    {
        free(pattern);
        free(directory);
        return NULL;
    }

    directory->search = dos64_find_first(pattern, EVERY_ENTRY, &directory->found);
    directory->first  = directory->search >= 0;
    free(pattern);

    // An empty directory, a root without files, is still a directory.
    if(directory->search < 0) directory->search = -1;

    return directory;
}

const char *dos64_make_read_directory(dos64_make_directory *directory)
{
    for(;;)
    {
        if(directory->search < 0) return NULL;

        if(directory->first)
            directory->first = 0;
        else if(dos64_find_next(directory->search, &directory->found) < 0)
        {
            dos64_find_close(directory->search);
            directory->search = -1;
            return NULL;
        }

        if(strcmp(directory->found.name, ".") != 0 && strcmp(directory->found.name, "..") != 0)
            return directory->found.name;
    }
}

void dos64_make_close_directory(dos64_make_directory *directory)
{
    if(directory->search >= 0) dos64_find_close(directory->search);

    free(directory);
}

/** The names found so far by a glob. */
typedef struct
{
    char **names;
    size_t count, size;
} name_list;

static void add_name(name_list *list, char *name)
{
    if(list->count + 1 >= list->size)
    {
        list->size  = list->size ? list->size * 2 : 16;
        list->names = xrealloc(list->names, list->size * sizeof(char *));
    }

    list->names[list->count++] = name;
    list->names[list->count]   = NULL;
}

static int has_wildcards(const char *part, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(part[i] == '*' || part[i] == '?') return 1;

    return 0;
}

/**
 * Adds to @p list the names that match @p rest, the parts of a pattern left, in the directory @p prefix: "" for the
 * current one, else ending with its separator.
 */
static void glob_parts(const char *prefix, const char *rest, name_list *list)
{
    size_t            length        = strcspn(rest, "\\/");
    const char       *next          = rest[length] ? rest + length + 1 : NULL;
    size_t            prefix_length = strlen(prefix);
    char             *path;
    dos64_make_status status;

    // A part without wildcards is a name: it is there or it is not.
    if(!has_wildcards(rest, length))
    {
        path = xmalloc(prefix_length + length + 2);
        memcpy(path, prefix, prefix_length);
        memcpy(path + prefix_length, rest, length);
        path[prefix_length + length] = '\0';

        if(next == NULL)
        {
            if(dos64_make_get_status(path, &status) == 0)
                add_name(list, path);
            else
                free(path);
        }
        else
        {
            path[prefix_length + length]     = rest[length];
            path[prefix_length + length + 1] = '\0';
            glob_parts(path, next, list);
            free(path);
        }

        return;
    }

    // A part with wildcards matches the names of the directory as DOS64's searches match them.
    char           *pattern = xmalloc(prefix_length + length + 1);
    dos64_find_data found;
    int64_t         search;

    memcpy(pattern, prefix, prefix_length);
    memcpy(pattern + prefix_length, rest, length);
    pattern[prefix_length + length] = '\0';

    search = dos64_find_first(pattern, EVERY_ENTRY, &found);
    free(pattern);

    if(search < 0) return;

    do
    {
        size_t name_length = strlen(found.name);

        if(strcmp(found.name, ".") == 0 || strcmp(found.name, "..") == 0) continue;

        // As POSIX's glob, a wildcard does not match a name's leading dot.
        if(found.name[0] == '.' && rest[0] != '.') continue;

        if(next && !(found.info.attributes & DOS64_ATTR_DIRECTORY)) continue;

        path = xmalloc(prefix_length + name_length + 2);
        memcpy(path, prefix, prefix_length);
        memcpy(path + prefix_length, found.name, name_length + 1);

        if(next == NULL)
            add_name(list, path);
        else
        {
            path[prefix_length + name_length]     = rest[length];
            path[prefix_length + name_length + 1] = '\0';
            glob_parts(path, next, list);
            free(path);
        }
    } while(dos64_find_next(search, &found) >= 0);

    dos64_find_close(search);
}

static int compare_names(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

size_t dos64_make_glob(const char *pattern, char ***names)
{
    name_list   list = {0};
    size_t      root = 0;
    char       *prefix;
    const char *rest;

    // The drive and the root directory are not matched: they start the prefix.
    if(pattern[0] && pattern[1] == ':') root = 2;

    while(is_separator(pattern[root])) root++;

    prefix = xmalloc(root + 1);
    memcpy(prefix, pattern, root);
    prefix[root] = '\0';
    rest         = pattern + root;

    if(*rest)
        glob_parts(prefix, rest, &list);
    else if(*prefix)
        add_name(&list, xstrdup(prefix));

    free(prefix);

    if(list.count > 1) qsort(list.names, list.count, sizeof(char *), compare_names);

    *names = list.names;

    return list.count;
}

void dos64_make_glob_free(char **names)
{
    if(names == NULL) return;

    for(char **name = names; *name; name++) free(*name);

    free(names);
}

/** The program @p path, or with .EXE or .COM added when it has no extension; in memory from xmalloc(), or NULL. */
static char *program_at(const char *path)
{
    static const char *const extensions[] = {".EXE", ".COM"};
    dos64_path_parts         parts;
    dos64_make_status        status;
    size_t                   length = strlen(path);
    char                    *found;

    dos64_split_path(path, &parts);

    if(parts.extension[0])
    {
        if(dos64_make_get_status(path, &status) == 0 && !status.directory) return xstrdup(path);

        return NULL;
    }

    found = xmalloc(length + 5);

    for(size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
    {
        memcpy(found, path, length);
        strcpy(found + length, extensions[i]);

        if(dos64_make_get_status(found, &status) == 0 && !status.directory) return found;
    }

    free(found);

    return NULL;
}

char *dos64_make_find_program(const char *name)
{
    const char *path;
    char       *found;

    // A name with a drive or a directory is not searched for.
    if(strpbrk(name, "\\/:")) return program_at(name);

    // The current directory first, as COMMAND.COM searches, then PATH.
    if((found = program_at(name)) != NULL) return found;

    path = getenv("PATH");

    while(path && *path)
    {
        size_t length = strcspn(path, ";");

        if(length > 0)
        {
            char *candidate = xmalloc(length + strlen(name) + 2);

            memcpy(candidate, path, length);

            if(is_separator(candidate[length - 1]) || candidate[length - 1] == ':')
                strcpy(candidate + length, name);
            else
            {
                candidate[length] = '\\';
                strcpy(candidate + length + 1, name);
            }

            found = program_at(candidate);
            free(candidate);

            if(found) return found;
        }

        path += length;

        if(*path == ';') path++;
    }

    return NULL;
}

/** Adds @p argument to @p line, in quotes when it has blanks or quotes, a quote in it doubled, as DOS64's C
 * library splits command lines. */
static char *append_argument(char *line, size_t *length, const char *argument)
{
    size_t size  = strlen(argument);
    int    quote = size == 0 || strpbrk(argument, " \t\"") != NULL;

    line = xrealloc(line, *length + 2 * size + 4);

    if(*length) line[(*length)++] = ' ';

    if(quote) line[(*length)++] = '"';

    for(size_t i = 0; i < size; i++)
    {
        if(argument[i] == '"') line[(*length)++] = '"';

        line[(*length)++] = argument[i];
    }

    if(quote) line[(*length)++] = '"';

    line[*length] = '\0';

    return line;
}

/** The environment block of @p environment: its strings, each ended by a zero, then an empty one. */
static char *environment_block(char *const *environment)
{
    size_t size = 1, at = 0;
    char  *block;

    for(char *const *variable = environment; *variable; variable++) size += strlen(*variable) + 1;

    block = xmalloc(size);

    for(char *const *variable = environment; *variable; variable++)
    {
        size_t length = strlen(*variable) + 1;

        memcpy(block + at, *variable, length);
        at += length;
    }

    block[at] = '\0';

    return block;
}

/** Runs @p program with @p line; the status as dos64_make_run() gives it. */
static int run(const char *program, const char *line, char *const *environment, int out)
{
    char   *block = environment ? environment_block(environment) : NULL;
    int64_t saved = -1, result;
    int     ending, code;
    char    directory[1024];
    int     have_directory = dos64_getcwd(0, directory, sizeof(directory)) >= 0;

    fflush(stdout);
    fflush(stderr);

    if(out >= 0)
    {
        saved = dos64_duplicate(1);

        if(saved < 0 || (result = dos64_redirect(out, 1)) < 0)
        {
            free(block);

            if(saved >= 0) dos64_close(saved);

            return fail(saved < 0 ? saved : result);
        }
    }

    result = dos64_exec(program, line, block, 0);

    // The current drive and directory are the system's, as on DOS: a command's CD or C: would be make's too. Each
    // command runs as in a shell of its own, as elsewhere.
    if(have_directory) change_directory(directory);

    if(saved >= 0)
    {
        dos64_redirect(saved, 1);
        dos64_close(saved);
    }

    free(block);

    if(result < 0) return fail(result);

    ending = (int)((result >> 8) & 0xFF);
    code   = (int)(result & 0xFF);

    switch(ending)
    {
        case DOS64_ENDED_CTRL_C:
            return (code << 8) | SIGINT;
        case DOS64_ENDED_CRITICAL:
            return (code << 8) | SIGABRT;
        case DOS64_ENDED_FAULT:
            return (code << 8) | SIGSEGV;
        default:
            return code << 8;
    }
}

int dos64_make_run(char *const *argv, char *const *environment, int out)
{
    char  *program = dos64_make_find_program(argv[0]);
    char  *line    = xstrdup("");
    size_t length  = 0;
    int    status;

    if(program == NULL)
    {
        free(line);
        errno = ENOENT;
        return -1;
    }

    for(char *const *argument = argv + 1; *argument; argument++) line = append_argument(line, &length, *argument);

    status = run(program, line, environment, out);
    free(line);
    free(program);

    return status;
}

int dos64_make_run_shell(const char *shell, const char *line, char *const *environment, int out)
{
    char  *program = dos64_make_find_program(shell);
    size_t length  = strlen(line);
    char  *command = xmalloc(length + 4);
    int    status;

    if(program == NULL)
    {
        free(command);
        errno = ENOENT;
        return -1;
    }

    memcpy(command, "/C ", 3);
    memcpy(command + 3, line, length + 1);
    status = run(program, command, environment, out);
    free(command);
    free(program);

    return status;
}

int dos64_make_create_temporary(char *name)
{
    static unsigned counter;
    size_t          length = strlen(name);
    char           *x      = name + length - 6;
    uint64_t        seed   = (uint64_t)dos64_microseconds() ^ ((uint64_t)dos64_get_pib()->id << 20);

    for(int attempt = 0; attempt < 100; attempt++)
    {
        uint64_t value = seed + (uint64_t)counter++ * 7919u;
        int64_t  handle;

        for(int i = 0; i < 6; i++)
        {
            x[i] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"[value % 36];
            value /= 36;
        }

        handle = dos64_open(name, DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);

        if(handle >= 0) return (int)handle;

        if(dos64_to_errno(handle) != EEXIST) return fail(handle);
    }

    errno = EEXIST;

    return -1;
}

int dos64_make_touch(const char *name)
{
    int64_t    handle = dos64_open(name, DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE, 0);
    dos64_time now;
    int64_t    result;

    if(handle < 0) return fail(handle);

    result = dos64_get_time(&now);

    if(result >= 0) result = dos64_set_file_times(handle, NULL, &now, NULL);

    dos64_close(handle);

    return result < 0 ? fail(result) : 0;
}

static volatile int break_pressed;

static int on_break(void)
{
    break_pressed = 1;

    return 1;
}

void dos64_make_catch_break(void) { dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break); }

int dos64_make_break_pressed(void) { return break_pressed; }
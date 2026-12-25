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
 * @file dirs.c
 * @brief COMMAND.COM's directory commands: CD, CDD, MD, RD, PUSHD, POPD and DIRS.
 *
 * CD and CDD remember the directory they leave, which CD - and CDD - go back to. Paths may use 4DOS's extended parent
 * names: ... is the parent's parent, and each further dot goes up one more level. The directory stack keeps the 40
 * most recent entries.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "command.h"

#define MAX_ARGUMENTS 64
#define STACK_SIZE    40

static char  previous[PATH_BYTES];
static char *stack[STACK_SIZE];
static int   stack_count;

int directory_stack_depth(void) { return stack_count; }

/** Copies @p path into @p out with each name made only of three or more dots turned into ..\.. and so on. */
static void expand_parents(const char *path, char *out, size_t size)
{
    size_t length = 0;

    while(*path && length + 1 < size)
    {
        size_t name = strcspn(path, "\\/");
        bool   dots = name > 2 && strspn(path, ".") == name;

        if(dots)
            for(size_t i = 1; i < name && length + 4 < size; i++)
            {
                memcpy(out + length, i > 1 ? "\\.." : "..", i > 1 ? 3 : 2);
                length += i > 1 ? 3 : 2;
            }
        else
            for(size_t i = 0; i < name && length + 1 < size; i++) out[length++] = path[i];

        path += name;

        if(*path && length + 1 < size) out[length++] = *path++;
    }

    out[length] = '\0';
}

static bool has_drive(const char *path) { return isalpha((unsigned char)path[0]) && path[1] == ':'; }

/** Changes to @p path, and to its drive as well with @p change_drive; false after saying why it could not. */
static bool change_to(const char *path, bool change_drive)
{
    char    target[PATH_BYTES];
    int64_t drive = dos64_get_drive();

    directory_leaving();

    expand_parents(path, target, sizeof(target));

    if(change_drive && has_drive(target))
    {
        int wanted = toupper((unsigned char)target[0]) - 'A';

        if(dos64_set_drive(wanted) < 0 || dos64_get_drive() != wanted)
        {
            err_print("Invalid drive specification \"%c:\"\n", target[0]);
            return false;
        }

        // CDD d: alone only changes drives.
        if(!target[2]) return true;
    }

    if(system_result(dos64_chdir(target)) != 0)
    {
        if(change_drive) dos64_set_drive((int)drive);

        char shown[LISTED_BYTES];

        if(!password_refused(path))
            err_print("Invalid directory \"%s\"\n", listed_given_path(path, shown, sizeof(shown)));

        return false;
    }

    return true;
}

/** Remembers where the shell is, for CD - and CDD -. */
static void remember(char *out, size_t size)
{
    if(dos64_getcwd(0, out, size) < 0) out[0] = '\0';
}

/** Splits the arguments, taking the switches out of them: the letters of those given go in @p switches. */
static int arguments_and_switches(const char *arguments, char *storage, size_t size, char **argv, char *switches,
                                  size_t switches_size)
{
    char  *all[MAX_ARGUMENTS];
    int    count = split_arguments(arguments, storage, size, all, MAX_ARGUMENTS, true);
    int    kept  = 0;
    size_t n     = 0;

    for(int i = 0; i < count; i++)
        if(all[i][0] == '/' && all[i][1])
        {
            for(const char *s = all[i] + 1; *s; s++)
                if(*s != '/' && n + 1 < switches_size) switches[n++] = (char)toupper((unsigned char)*s);
        }
        else
            argv[kept++] = all[i];

    switches[n] = '\0';

    return kept;
}

/** Shows a current directory, each name the code page does not spell by its alias, as DIR lists it. */
static void show_directory(const char *cwd)
{
    char shown[LISTED_BYTES];

    out_print("%s\n", listed_given_path(cwd, shown, sizeof(shown)));
}

static int cd(const char *arguments, bool change_drive)
{
    char  storage[LINE_MAX_BYTES], switches[16], cwd[PATH_BYTES];
    char *argv[MAX_ARGUMENTS];
    int   argc = arguments_and_switches(arguments, storage, sizeof(storage), argv, switches, sizeof(switches));

    if(change_drive && strchr(switches, 'A'))
    {
        // The current directory of each drive from C:.
        for(int drive = 3; drive <= 26; drive++)
            if(dos64_getcwd(drive, cwd, sizeof(cwd)) >= 0) show_directory(cwd);

        return 0;
    }

    if(!argc)
    {
        if(dos64_getcwd(0, cwd, sizeof(cwd)) >= 0) show_directory(cwd);

        return 0;
    }

    // CD d: shows that drive's directory.
    if(!change_drive && strlen(argv[0]) == 2 && has_drive(argv[0]))
    {
        if(dos64_getcwd(toupper((unsigned char)argv[0][0]) - 'A' + 1, cwd, sizeof(cwd)) < 0)
        {
            err_print("Invalid drive specification \"%s\"\n", argv[0]);
            return 1;
        }

        show_directory(cwd);
        return 0;
    }

    char here[PATH_BYTES], target[PATH_BYTES];

    remember(here, sizeof(here));

    if(!strcmp(argv[0], "-"))
    {
        if(!previous[0])
        {
            err_print("No previous directory\n");
            return 1;
        }

        snprintf(target, sizeof(target), "%s", previous);
    }
    else
        snprintf(target, sizeof(target), "%s", argv[0]);

    if(!change_to(target, change_drive)) return 1;

    snprintf(previous, sizeof(previous), "%s", here);

    return 0;
}

static int cmd_cd(const char *arguments) { return cd(arguments, false); }

static int cmd_cdd(const char *arguments) { return cd(arguments, true); }

static int cmd_md(const char *arguments)
{
    char  storage[LINE_MAX_BYTES], switches[16];
    char *argv[MAX_ARGUMENTS];
    int   argc    = arguments_and_switches(arguments, storage, sizeof(storage), argv, switches, sizeof(switches));
    bool  parents = strchr(switches, 'S') != NULL;
    int   result  = 0;

    if(!argc)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    for(int i = 0; i < argc; i++)
    {
        char path[PATH_BYTES];

        expand_parents(argv[i], path, sizeof(path));

        // MD /S makes the directories above it first; those that already exist are passed over.
        if(parents)
            for(char *p = path + (has_drive(path) ? 3 : 1); *p; p++)
                if(*p == '\\' || *p == '/')
                {
                    char separator = *p;

                    *p = '\0';
                    dos64_mkdir(path);
                    *p = separator;
                }

        if(system_result(dos64_mkdir(path)) < 0)
        {
            char shown[LISTED_BYTES];

            if(!password_refused(argv[i]))
                err_print("Unable to create directory \"%s\"\n", listed_given_path(argv[i], shown, sizeof(shown)));
            result = 1;
        }
    }

    return result;
}

/** Removes one directory, saying so when it cannot. */
static bool remove_directory(const char *path)
{
    if(system_result(dos64_rmdir(path)) >= 0)
    {
        description_remove(path);
        return true;
    }

    char shown[LISTED_BYTES];

    if(!password_refused(path))
        err_print("Unable to remove directory \"%s\"\n", listed_given_path(path, shown, sizeof(shown)));

    return false;
}

static int cmd_rd(const char *arguments)
{
    char  storage[LINE_MAX_BYTES], switches[16];
    char *argv[MAX_ARGUMENTS];
    int   argc   = arguments_and_switches(arguments, storage, sizeof(storage), argv, switches, sizeof(switches));
    int   result = 0;

    if(!argc)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    for(int i = 0; i < argc; i++)
    {
        char path[PATH_BYTES];

        expand_parents(argv[i], path, sizeof(path));

        if(!strpbrk(path, "*?"))
        {
            if(!remove_directory(path)) result = 1;

            continue;
        }

        // Wildcards remove each directory they match.
        dos64_find_data data;
        int64_t         search = dos64_find_first(path, DOS64_ATTR_DIRECTORY, &data);
        const char     *slash  = strrchr(path, '\\');
        size_t          prefix = slash ? (size_t)(slash - path + 1) : (has_drive(path) ? 2 : 0);
        bool            found  = false;

        if(search >= 0)
        {
            // The names are gathered first, as removing them would disturb the search.
            char  *names[256];
            size_t count = 0;

            do
                if((data.info.attributes & DOS64_ATTR_DIRECTORY) && strcmp(data.name, ".") && strcmp(data.name, "..") &&
                   count < sizeof(names) / sizeof(names[0]))
                    names[count++] = strdup(data.name);
            while(dos64_find_next(search, &data) >= 0);

            dos64_find_close(search);

            for(size_t j = 0; j < count; j++)
            {
                char full[PATH_BYTES];

                if(!names[j]) continue;

                snprintf(full, sizeof(full), "%.*s%s", (int)prefix, path, names[j]);

                if(!remove_directory(full)) result = 1;

                found = true;
                free(names[j]);
            }
        }

        if(!found)
        {
            char shown[LISTED_BYTES];

            err_print("File not found \"%s\"\n", listed_given_path(argv[i], shown, sizeof(shown)));
            result = 1;
        }
    }

    return result;
}

static int cmd_pushd(const char *arguments)
{
    char  here[PATH_BYTES], storage[LINE_MAX_BYTES];
    char *argv[1];

    remember(here, sizeof(here));

    if(split_arguments(arguments, storage, sizeof(storage), argv, 1, true) && !change_to(argv[0], true)) return 1;

    // When full, the oldest entry makes room.
    if(stack_count == STACK_SIZE)
    {
        free(stack[0]);
        memmove(stack, stack + 1, sizeof(stack[0]) * (STACK_SIZE - 1));
        stack_count--;
    }

    stack[stack_count] = strdup(here);

    if(stack[stack_count]) stack_count++;

    return 0;
}

static int cmd_popd(const char *arguments)
{
    while(*arguments == ' ') arguments++;

    if(*arguments == '*')
    {
        while(stack_count) free(stack[--stack_count]);

        return 0;
    }

    if(!stack_count)
    {
        err_print("Directory stack empty\n");
        return 1;
    }

    char *top = stack[--stack_count];
    bool  ok  = change_to(top, true);

    free(top);

    return ok ? 0 : 1;
}

static int cmd_dirs(const char *arguments)
{
    (void)arguments;

    for(int i = stack_count - 1; i >= 0; i--) show_directory(stack[i]);

    return 0;
}

const builtin directory_builtins[] = {
    {   "CD",    cmd_cd},
    {  "CDD",   cmd_cdd},
    {"CHDIR",    cmd_cd},
    { "DIRS",  cmd_dirs},
    {   "MD",    cmd_md},
    {"MKDIR",    cmd_md},
    { "POPD",  cmd_popd},
    {"PUSHD", cmd_pushd},
    {   "RD",    cmd_rd},
    {"RMDIR",    cmd_rd},
    {   NULL,      NULL},
};
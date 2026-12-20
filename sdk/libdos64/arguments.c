// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file arguments.c
 * @brief dos64_expand_arguments(): a program's wildcards, which COMMAND.COM leaves to programs, expanded, as MSVC's
 * setargv expands them on Windows.
 */

#include <dos64/dos64.h>

#include <stdlib.h>
#include <string.h>

/** Puts @p name at the end of the list, which grows as needed; 0, or -1 when out of memory. */
static int push(char *name, char ***list, int *count, int *capacity)
{
    if(*count == *capacity)
    {
        char **grown = realloc(*list, sizeof(**list) * (size_t)*capacity * 2);

        if(!grown) return -1;

        *list = grown;
        *capacity *= 2;
    }

    (*list)[(*count)++] = name;
    return 0;
}

/** Adds @p name, or the files it matches when it has * or ?, each with the directory part of @p name before it. */
static int expand(char *name, char ***list, int *count, int *capacity)
{
    dos64_find_data found;
    int64_t         search = strpbrk(name, "*?") ? dos64_find_first(name, 0, &found) : -1;
    size_t          dir    = 0;
    int             result = 0;

    // A name without wildcards, or one that matches nothing, stays as it is, for the program to say so.
    if(search < 0) return push(name, list, count, capacity);

    for(size_t i = 0; name[i]; i++)
        if(name[i] == '\\' || name[i] == '/' || name[i] == ':') dir = i + 1;

    do
    {
        char *path = malloc(dir + strlen(found.name) + 1);

        if(!path || push(path, list, count, capacity) < 0)
        {
            free(path);
            result = -1;
            break;
        }

        memcpy(path, name, dir);
        strcpy(path + dir, found.name);
    } while(dos64_find_next(search, &found) >= 0);

    dos64_find_close(search);
    return result;
}

int dos64_expand_arguments(int argc, char *argv[], const char *switches, char ***expanded)
{
    int    count = 0, capacity = argc + 16;
    int    names = 0;
    char **list  = malloc(sizeof(*list) * (size_t)capacity);

    if(!list) return -1;

    for(int i = 0; i < argc; i++)
    {
        int result;

        // The program's own name and its switches stay as they are; after "--" every argument is a name.
        if(!i || (!names && switches && argv[i][0] && strchr(switches, argv[i][0])))
        {
            result = push(argv[i], &list, &count, &capacity);

            if(!strcmp(argv[i], "--")) names = 1;
        }
        else
            result = expand(argv[i], &list, &count, &capacity);

        if(result < 0)
        {
            free(list);
            return -1;
        }
    }

    if(push(NULL, &list, &count, &capacity) < 0)
    {
        free(list);
        return -1;
    }

    *expanded = list;
    return count - 1;
}
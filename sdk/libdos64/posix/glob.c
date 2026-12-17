// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file glob.c
 * @brief glob(): the paths that match a pattern, component by component, ignoring case as DOS file systems do.
 *
 * Components are separated by '/', and by '\\' too with GLOB_NOESCAPE, when a backslash is not an escape. A drive
 * such as "C:" before the first component is kept as it is. Each component with *, ? or [ is matched against the
 * names of its directory; others are taken as they are.
 */

#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <glob.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_PATH 4096

typedef struct
{
    char **paths;
    size_t count, capacity;
    int    flags;
    int (*errfunc)(const char *, int);
    bool aborted, out_of_memory;
} search;

static bool is_separator(char c, int flags) { return c == '/' || (c == '\\' && (flags & GLOB_NOESCAPE)); }

/** Whether a component has *, ? or [ not escaped. */
static bool has_wildcard(const char *component, size_t length, int flags)
{
    for(size_t i = 0; i < length; i++)
    {
        if(component[i] == '\\' && !(flags & GLOB_NOESCAPE))
            i++;
        else if(component[i] == '*' || component[i] == '?' || component[i] == '[')
            return true;
    }

    return false;
}

static bool add(search *s, const char *path)
{
    if(s->count == s->capacity)
    {
        size_t capacity = s->capacity ? s->capacity * 2 : 16;
        char **grown    = realloc(s->paths, capacity * sizeof(char *));

        if(!grown) return false;

        s->paths    = grown;
        s->capacity = capacity;
    }

    if(!(s->paths[s->count] = strdup(path))) return false;

    s->count++;
    return true;
}

static bool is_directory(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/** Expands the rest of the pattern, @p rest, below @p path, which holds @p used bytes. */
static void expand(search *s, char *path, size_t used, const char *rest)
{
    if(s->aborted || s->out_of_memory) return;

    while(is_separator(*rest, s->flags)) rest++;

    if(!*rest)
    {
        struct stat st;

        if(stat(path, &st) != 0) return;

        if((s->flags & GLOB_MARK) && S_ISDIR(st.st_mode) && used + 1 < MAX_PATH &&
           (used == 0 || !is_separator(path[used - 1], s->flags)))
        {
            path[used]     = '/';
            path[used + 1] = '\0';
        }

        if(!add(s, path)) s->out_of_memory = true;

        path[used] = '\0';
        return;
    }

    size_t length = 0;

    while(rest[length] && !is_separator(rest[length], s->flags))
    {
        if(rest[length] == '\\' && !(s->flags & GLOB_NOESCAPE) && rest[length + 1]) length++;
        length++;
    }

    char separator = rest[length] ? rest[length] : '/';

    if(!has_wildcard(rest, length, s->flags))
    {
        // The component as it is, without its escapes.
        size_t added = 0;

        for(size_t i = 0; i < length && used + added + 2 < MAX_PATH; i++)
        {
            if(rest[i] == '\\' && !(s->flags & GLOB_NOESCAPE)) i++;
            path[used + added++] = rest[i];
        }

        if(rest[length]) path[used + added++] = separator;

        path[used + added] = '\0';

        // A directory must be there for anything to be found below it.
        if(!rest[length] || is_directory(path)) expand(s, path, used + added, rest + length);

        path[used] = '\0';
        return;
    }

    char component[MAX_PATH];

    if(length >= sizeof(component)) return;

    memcpy(component, rest, length);
    component[length] = '\0';

    DIR *directory = opendir(used ? path : ".");

    if(!directory)
    {
        if((s->errfunc && s->errfunc(used ? path : ".", errno)) || (s->flags & GLOB_ERR)) s->aborted = true;
        return;
    }

    int match_flags = FNM_CASEFOLD | FNM_PERIOD | (s->flags & GLOB_NOESCAPE ? FNM_NOESCAPE : 0);

    for(struct dirent *entry; (entry = readdir(directory)) && !s->aborted && !s->out_of_memory;)
    {
        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if(fnmatch(component, entry->d_name, match_flags)) continue;

        size_t name_length = strlen(entry->d_name);

        if(used + name_length + 2 >= MAX_PATH) continue;

        memcpy(path + used, entry->d_name, name_length);

        size_t added = name_length;

        if(rest[length]) path[used + added++] = separator;

        path[used + added] = '\0';

        if(!rest[length] || is_directory(path)) expand(s, path, used + added, rest + length);

        path[used] = '\0';
    }

    closedir(directory);
}

static int compare(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int glob(const char *pattern, int flags, int (*errfunc)(const char *path, int error), glob_t *found)
{
    if(!(flags & GLOB_APPEND))
    {
        found->gl_pathc = 0;
        found->gl_pathv = NULL;

        if(!(flags & GLOB_DOOFFS)) found->gl_offs = 0;
    }

    search s = {.flags = flags, .errfunc = errfunc};
    char   path[MAX_PATH];
    size_t used = 0;

    // A drive and the root keep their place.
    if(pattern[0] && pattern[1] == ':')
    {
        path[used++] = pattern[0];
        path[used++] = ':';
        pattern += 2;
    }

    if(is_separator(*pattern, flags)) path[used++] = *pattern++;

    path[used] = '\0';
    expand(&s, path, used, pattern);

    if(s.out_of_memory)
    {
        for(size_t i = 0; i < s.count; i++) free(s.paths[i]);
        free(s.paths);
        return GLOB_NOSPACE;
    }

    if(s.aborted)
    {
        for(size_t i = 0; i < s.count; i++) free(s.paths[i]);
        free(s.paths);
        return GLOB_ABORTED;
    }

    if(!s.count)
    {
        if(!(flags & GLOB_NOCHECK)) return GLOB_NOMATCH;

        // The pattern itself: rebuilt from the drive and root taken off it.
        char whole[MAX_PATH];

        memcpy(whole, path, used);
        strncpy(whole + used, pattern, sizeof(whole) - used - 1);
        whole[sizeof(whole) - 1] = '\0';

        if(!add(&s, whole)) return GLOB_NOSPACE;
    }

    if(!(flags & GLOB_NOSORT)) qsort(s.paths, s.count, sizeof(char *), compare);

    // gl_offs empty slots, the paths found before, the new ones and a null pointer.
    size_t before = found->gl_pathc;
    char **paths  = realloc(found->gl_pathv, (found->gl_offs + before + s.count + 1) * sizeof(char *));

    if(!paths)
    {
        for(size_t i = 0; i < s.count; i++) free(s.paths[i]);
        free(s.paths);
        return GLOB_NOSPACE;
    }

    if(!found->gl_pathv)
        for(size_t i = 0; i < found->gl_offs; i++) paths[i] = NULL;

    memcpy(paths + found->gl_offs + before, s.paths, s.count * sizeof(char *));
    paths[found->gl_offs + before + s.count] = NULL;
    free(s.paths);

    found->gl_pathv = paths;
    found->gl_pathc = before + s.count;
    return 0;
}

void globfree(glob_t *found)
{
    if(!found->gl_pathv) return;

    for(size_t i = 0; i < found->gl_pathc; i++) free(found->gl_pathv[found->gl_offs + i]);

    free(found->gl_pathv);
    found->gl_pathv = NULL;
    found->gl_pathc = 0;
}
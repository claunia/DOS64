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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file selector.c
 * @brief The host's file selector: the pure path and pattern logic (D402).
 *
 * No syscalls here, so the host unit tests link this file; the directory scan that needs
 * dos64_find_* is selector_scan.c.
 */

#include <stdio.h>
#include <string.h>

#include "selector.h"

/* ASCII only, as DOS names are: no locale. */
static char lower_of(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 'a' - 'A') : c; }

static int name_compare(const char *a, const char *b)
{
    while(*a && *b)
    {
        char ca = lower_of(*a), cb = lower_of(*b);
        if(ca != cb) return (int)ca - (int)cb;
        a++;
        b++;
    }

    return (int)lower_of(*a) - (int)lower_of(*b);
}

bool selector_name_matches(const char *pattern, const char *name)
{
    if(!pattern || !*pattern) return true;
    if(!name) return false;

    /* DOS's "*.*" is every file, with or without a dot. */
    if(!strcmp(pattern, "*.*")) return true;

    const char *p = pattern, *n = name;
    const char *star_p = NULL, *star_n = NULL;

    while(*n)
    {
        if(*p == '?' || lower_of(*p) == lower_of(*n))
        {
            p++;
            n++;
        }
        else if(*p == '*')
        {
            star_p = ++p;
            star_n = n;
        }
        else if(star_p)
        {
            p = star_p;
            n = ++star_n;
        }
        else
            return false;
    }

    while(*p == '*') p++;

    return *p == 0;
}

void selector_join(const char *dir, const char *name, char *out, size_t size)
{
    if(!dir || !name || !out || !size) return;

    size_t n = strlen(dir);

    snprintf(out, size, "%s%s%s", dir, (n && dir[n - 1] == '\\') ? "" : "\\", name);
}

bool selector_path_is_absolute(const char *path)
{
    if(!path || !*path) return false;

    if(path[0] == '\\') return true;

    return path[0] && path[1] == ':' && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'));
}

void selector_normalize(const char *path, char *out, size_t size)
{
    if(!out || !size) return;

    if(!path || !*path)
    {
        out[0] = 0;
        return;
    }

    size_t len = strlen(path);

    if(len >= size) len = size - 1;

    memcpy(out, path, len);
    out[len] = 0;

    /* A trailing backslash but the root's goes: "C:\A\" gives "C:\A", "C:\" and "\" keep theirs. */
    while(len > 1 && out[len - 1] == '\\' && !(len == 3 && out[1] == ':'))
        out[--len] = 0;
}

bool selector_parent(const char *path, char *out, size_t size)
{
    if(!path || !out || !size) return false;

    size_t len = strlen(path);
    if(!len) return false;

    const char *slash = strrchr(path, '\\');
    if(!slash) return false; /* "C:" or a bare name: no parent here. */

    size_t parent_len = (size_t)(slash - path);

    if(parent_len == 0)
    {
        /* "\A" gives "\", but "\" itself is the root. */
        if(len == 1) return false;
        if(size < 2) return false;

        out[0] = '\\';
        out[1] = 0;
        return true;
    }

    if(parent_len == 2 && path[1] == ':')
    {
        if(len == 3) return false; /* "C:\" is the root. */
        parent_len = 3;             /* "C:\A" gives "C:\". */
    }

    if(parent_len + 1 > size) return false;

    memcpy(out, path, parent_len);
    out[parent_len] = 0;
    return true;
}

bool selector_path_is_root(const char *path)
{
    if(!path || !*path) return false;

    size_t len = strlen(path);

    if(len == 1 && path[0] == '\\') return true;  /* "\" */
    if(len == 2 && path[1] == ':') return true;   /* "C:" */
    if(len == 3 && path[1] == ':' && path[2] == '\\') return true; /* "C:\" */

    return false;
}

bool selector_names_new_file(const char *path)
{
    if(!path || !*path) return false;

    /* The last part: after the last backslash, or after the drive's colon, or the whole of it. */
    const char *name  = path;
    const char *slash = strrchr(path, '\\');

    if(slash) name = slash + 1;
    else if(selector_path_is_absolute(path)) name = path + 2;

    if(!*name || !strcmp(name, ".") || !strcmp(name, "..")) return false;

    return !strpbrk(name, "*?");
}

bool selector_split_filter(const char *path, char *dir, size_t dir_size, char *pattern, size_t pattern_size)
{
    if(!path || !dir || !dir_size || !pattern || !pattern_size) return false;

    const char *slash = strrchr(path, '\\');

    if(!slash) return false;

    const char *name = slash + 1;

    if(!strpbrk(name, "*?")) return false;

    size_t dir_len = (size_t)(slash - path);

    /* The root keeps its backslash: "\\*.TXT" and "C:\\*.TXT" are in "\\" and "C:\\". */
    if(dir_len == 0 || (dir_len == 2 && path[1] == ':')) dir_len++;

    if(dir_len >= dir_size || strlen(name) >= pattern_size) return false;

    memcpy(dir, path, dir_len);
    dir[dir_len] = 0;

    if(strpbrk(dir, "*?")) return false;

    strcpy(pattern, name);
    return true;
}

void selector_sort(selector_entry *entries, int count)
{
    if(!entries || count < 2) return;

    /* Insertion sort: the lists are short, and it keeps the order of equal names. */
    for(int i = 1; i < count; i++)
    {
        selector_entry key = entries[i];
        int            j   = i - 1;

        while(j >= 0)
        {
            selector_entry *e = &entries[j];

            bool before = (key.is_dir != e->is_dir) ? key.is_dir : name_compare(key.name, e->name) < 0;

            if(!before) break;

            entries[j + 1] = entries[j];
            j--;
        }

        entries[j + 1] = key;
    }
}

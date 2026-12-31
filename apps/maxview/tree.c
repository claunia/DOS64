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
 * @file tree.c
 * @brief The folder tree of MAXVIEW's split windows: the folders shown, each with [+] or [-], opened and closed.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tree.h"

#define MAX_CHILDREN 1024

static bool reserve(tree *t, int more)
{
    if(t->count + more <= t->capacity) return true;

    int        bigger = t->capacity ? t->capacity : 64;
    tree_node *grown;

    while(bigger < t->count + more) bigger *= 2;

    if(!(grown = realloc(t->nodes, (size_t)bigger * sizeof(tree_node)))) return false;

    t->nodes    = grown;
    t->capacity = bigger;
    return true;
}

void tree_free(tree *t)
{
    free(t->nodes);
    t->nodes    = NULL;
    t->count    = 0;
    t->capacity = 0;
}

void tree_path(const tree *t, int index, char *out, size_t size)
{
    const char *parts[64];
    int         n = 0, depth = t->nodes[index].depth;

    // The node, then each node before it one level up.
    for(int i = index; i >= 0 && n < 64; i--)
        if(t->nodes[i].depth == depth)
        {
            parts[n++] = t->nodes[i].name;
            depth--;
        }

    size_t used = 0;

    out[0] = '\0';

    for(int k = n - 1; k >= 0; k--)
    {
        // The root holds its backslash, "C:\"; the others are joined with one.
        bool sep = k < n - 1 && used && out[used - 1] != '\\';
        int  w   = snprintf(out + used, size - used, "%s%s", sep ? "\\" : "", parts[k]);

        if(w < 0 || (size_t)w >= size - used) break;

        used += (size_t)w;
    }
}

/** Whether the first @p n bytes of two strings are the same, whatever their case; n of -1 compares them whole. */
static bool same(const char *a, const char *b, long n)
{
    for(long i = 0; n < 0 || i < n; i++)
    {
        if(toupper((unsigned char)a[i]) != toupper((unsigned char)b[i])) return false;
        if(!a[i]) return true;
    }

    return true;
}

static int compare_names(const void *a, const void *b)
{
    const char *x = a, *y = b;

    for(;; x++, y++)
    {
        int cx = toupper((unsigned char)*x), cy = toupper((unsigned char)*y);

        if(cx != cy || !cx) return cx - cy;
    }
}

/** Whether the folder at @p path has subfolders. */
static bool has_subfolders(tree *t, const char *path)
{
    char one[1][ITEM_NAME];

    return t->list(t->context, path, one, 1) > 0;
}

bool tree_load(tree *t, const char *root)
{
    t->count = 0;

    if(!reserve(t, 1)) return false;

    tree_node *r = &t->nodes[t->count++];

    snprintf(r->name, sizeof(r->name), "%s", root);
    snprintf(r->shown, sizeof(r->shown), "%s", root);
    r->depth        = 0;
    r->open         = false;
    r->has_children = has_subfolders(t, root);
    tree_open(t, 0, false);
    return true;
}

/** The index after node @p index's subtree. */
static int subtree_end(const tree *t, int index)
{
    int end = index + 1;

    while(end < t->count && t->nodes[end].depth > t->nodes[index].depth) end++;

    return end;
}

void tree_close(tree *t, int index)
{
    int end = subtree_end(t, index);

    memmove(&t->nodes[index + 1], &t->nodes[end], (size_t)(t->count - end) * sizeof(tree_node));
    t->count -= end - index - 1;
    t->nodes[index].open = false;
}

void tree_open(tree *t, int index, bool all)
{
    if(!t->nodes[index].has_children) return;

    if(t->nodes[index].open)
    {
        // Already open: with all, its subfolders open too, all the way down, those already open among them.
        if(all)
            for(int i = index + 1; i < subtree_end(t, index); i++)
                if(t->nodes[i].depth == t->nodes[index].depth + 1) tree_open(t, i, true);

        return;
    }

    char path[1024];
    char (*names)[ITEM_NAME] = malloc(sizeof(char[ITEM_NAME]) * MAX_CHILDREN);

    if(!names) return;

    tree_path(t, index, path, sizeof(path));

    int n = t->list(t->context, path, names, MAX_CHILDREN);

    if(n <= 0 || !reserve(t, n))
    {
        t->nodes[index].has_children = n > 0;
        free(names);
        return;
    }

    qsort(names, (size_t)n, sizeof(names[0]), compare_names);
    memmove(&t->nodes[index + 1 + n], &t->nodes[index + 1], (size_t)(t->count - index - 1) * sizeof(tree_node));
    t->count += n;

    for(int k = 0; k < n; k++)
    {
        tree_node *c = &t->nodes[index + 1 + k];
        char       child[1024];

        snprintf(c->name, sizeof(c->name), "%s", names[k]);
        c->depth = t->nodes[index].depth + 1;
        c->open  = false;
        snprintf(child, sizeof(child), "%s%s%s", path, path[strlen(path) - 1] == '\\' ? "" : "\\", names[k]);
        c->has_children = has_subfolders(t, child);

        if(t->show)
            t->show(t->context, child, names[k], c->shown, sizeof(c->shown));
        else
            snprintf(c->shown, sizeof(c->shown), "%s", names[k]);
    }

    t->nodes[index].open = true;
    free(names);

    // With all, each subfolder opens too; from the last, so that the indexes of the others stay.
    if(all)
        for(int k = n - 1; k >= 0; k--) tree_open(t, index + 1 + k, true);
}

int tree_index(const tree *t, const char *path)
{
    char here[1024];

    for(int i = 0; i < t->count; i++)
    {
        tree_path(t, i, here, sizeof(here));

        if(same(here, path, -1)) return i;
    }

    return -1;
}

int tree_find(tree *t, const char *path)
{
    char here[1024];

    for(int i = 0; i < t->count; i++)
    {
        tree_path(t, i, here, sizeof(here));

        size_t n = strlen(here);

        if(same(here, path, -1)) return i;

        // A folder on the way: opened, and the search goes on into it.
        if(n < strlen(path) && same(here, path, (long)n) && (here[n - 1] == '\\' || path[n] == '\\') &&
           !t->nodes[i].open)
            tree_open(t, i, false);
    }

    return -1;
}
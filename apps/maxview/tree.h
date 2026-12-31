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
 * @file tree.h
 * @brief The folder tree of MAXVIEW's split windows: the folders shown, each with [+] or [-], opened and closed.
 *
 * The tree keeps the folders it shows in the order they are drawn; reading a folder's subfolders is the caller's,
 * through @c list, so that the tests give it folders of their own.
 */

#ifndef MAXVIEW_TREE_H
#define MAXVIEW_TREE_H

#include <stdbool.h>
#include <stddef.h>

#include "items.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        char name[ITEM_NAME];
        char shown[ITEM_NAME];  ///< As the tree shows it, in the screen's code page.
        int  depth;             ///< 0 for the drive's root.
        bool open;              ///< Its subfolders are shown: [-].
        bool has_children;      ///< [+] or [-]; none when it has no subfolders.
    } tree_node;

    /** Puts the names of the subfolders of @p path, up to @p max, in @p names; returns how many there are. */
    typedef int (*tree_lister)(void *context, const char *path, char (*names)[ITEM_NAME], int max);

    /** Puts how the folder @p path, named @p name, is shown in @p out; without one, a folder is shown by its name. */
    typedef void (*tree_shower)(void *context, const char *path, const char *name, char *out, size_t size);

    typedef struct
    {
        tree_node  *nodes;
        int         count, capacity;
        tree_lister list;
        void       *context;
        tree_shower show;
    } tree;

    /** A tree of the drive @p root names, as "C:\\", its first level shown. */
    bool tree_load(tree *t, const char *root);
    void tree_free(tree *t);

    /** The full path of node @p index, as "C:\\DRDOS\\TMP". */
    void tree_path(const tree *t, int index, char *out, size_t size);

    /** Shows node @p index's subfolders, and with @p all theirs too, all the way down. */
    void tree_open(tree *t, int index, bool all);

    /** Hides node @p index's subfolders. */
    void tree_close(tree *t, int index);

    /** The node whose path is @p path, or -1: shown, once the folders on the way to it are opened. */
    int tree_find(tree *t, const char *path);

    /** The node whose path is @p path among those shown, or -1 when it is not shown: no folder is opened. */
    int tree_index(const tree *t, const char *path);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_TREE_H
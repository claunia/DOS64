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
 * @file fs.h
 * @brief What MAXVIEW reads of the disks: the drives there are, a folder's items, and a folder's subfolders.
 */

#ifndef MAXVIEW_FS_H
#define MAXVIEW_FS_H

#include "items.h"

/** The drives there are, as their icons: A: to Z:. */
void fs_drives(item_list *out);

/** A folder's items, New Folder first, the files matching @p wildcard; false when it cannot be read. */
bool fs_folder(const char *path, const char *wildcard, item_list *out);

/** The subfolders of @p path, for the tree. */
int fs_subfolders(void *context, const char *path, char (*names)[ITEM_NAME], int max);

/**
 * How the folder @p path, named @p name, is shown in the tree: in the screen's code page, by its 8.3 alias where the
 * code page does not spell the name, as DIR lists it, rather than with ? for what it lacks.
 */
void fs_shown_folder(void *context, const char *path, const char *name, char *out, size_t size);

/** A full path as it is shown, in the screen's code page, each name the code page does not spell by its alias. */
void fs_shown_path(const char *path, char *out, size_t size);

/**
 * The last name of @p path, which is there, as it is shown: in the screen's code page, by its alias where the code page
 * does not spell it.
 */
void fs_shown_name(const char *path, char *out, size_t size);

/** What was typed in a field, in the screen's code page, in UTF-8, as names are given to DOS64. */
void fs_typed_text(const char *typed, char *out, size_t size);

/**
 * The name a field gives, which showed @p shown for @p name: @p name itself when it was left as it was, though it may
 * hold characters the code page lacks and the field showed its alias; otherwise what was typed, in UTF-8.
 */
void fs_field_name(const char *typed, const char *shown, const char *name, char *out, size_t size);

/** UTF-8 @p text in the screen's code page, which the font draws; a character it lacks as ?. */
void fs_screen_text(const char *text, char *out, size_t size);

/** "C:\\" for the current drive, or the current directory of drive @p drive (1 for A:) when it is not 0. */
void fs_current(int drive, char *out, size_t size);

/** Where program @p name is: in @p folder, else in a folder of the search path, PATH; false when nowhere. */
bool fs_find_program(const char *folder, const char *name, char *out, size_t size);

#endif  // MAXVIEW_FS_H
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

/** "C:\\" for the current drive, or the current directory of drive @p drive (1 for A:) when it is not 0. */
void fs_current(int drive, char *out, size_t size);

/** Where program @p name is: in @p folder, else in a folder of the search path, PATH; false when nowhere. */
bool fs_find_program(const char *folder, const char *name, char *out, size_t size);

#endif  // MAXVIEW_FS_H
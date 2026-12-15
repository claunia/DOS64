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
 * @file aliases.h
 * @brief Short names for the entries of filesystems that have none on disk.
 *
 * ISO9660 and exFAT keep no 8.3 names, but DOS programs need them. A listing gives each entry, in directory order, its
 *  * own name when that is a valid 8.3 name not given yet, or else an alias with a numeric tail; the names given so far
 *  * are kept for the rest of the listing. Directories read in the same order give the same names.
 */

#ifndef DOS64_FS_ALIASES_H
#define DOS64_FS_ALIASES_H

#include <fs/fs.h>

/** The short names given so far in one directory listing. Starts zeroed. */
typedef struct
{
    uint8_t *names;  ///< FS_SHORT_NAME bytes each.
    uint32_t count;
    uint32_t capacity;
} fs_alias_list;

/**
 * Gives @p entry its short name from @p candidate, or an alias of its long name, and remembers it. "." and ".." get
 * none, and neither does an entry when every alias is taken.
 */
fs_status fs_alias_give(fs_alias_list *list, const fs_device *device, fs_entry *entry, const char *candidate);

void fs_alias_list_free(fs_alias_list *list, const fs_device *device);

#endif  // DOS64_FS_ALIASES_H
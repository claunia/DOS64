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
 * @file dbgfind.h
 * @brief Where DEBUG finds an image's debugging information (D379): in the image, in a debug file or the PDB beside it,
 * in the symbol tree, or in the directories DBGPATH names, always matched by the image's GUID and age.
 */

#ifndef DOS64_DEBUG_DBGFIND_H
#define DOS64_DEBUG_DBGFIND_H

#include <stdbool.h>
#include <stddef.h>

#include "dbginfo.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Where the information came from. */
    typedef enum
    {
        DBG_FOUND_NONE,     ///< Nowhere: only the image's exports.
        DBG_FOUND_IMAGE,    ///< DWARF in the image itself.
        DBG_FOUND_BESIDE,   ///< NAME.DBG beside the image.
        DBG_FOUND_PDB,      ///< The PDB beside the image that its debug directory names.
        DBG_FOUND_TREE,     ///< The symbol tree.
        DBG_FOUND_DBGPATH,  ///< A directory DBGPATH names.
    } dbg_found;

    /**
     * Loads the debugging information of the image at @p image_path into @p info: its own DWARF; else NAME.DBG beside
     * it; else the PDB beside it of the file name its debug directory gives; else the symbol tree at @p tree
     * (\DOS64\SYMBOLS, or NULL); else each directory of @p search (DBGPATH's value, separated by ';', or NULL), as a
     * symbol tree or a plain directory. A debug file or a PDB is taken only when its GUID and age are the image's; the
     * image's exports are added to it. When none is found, @p info has the image's
     * exports alone. The path of the file used is put in @p used, of @p used_size bytes, when not NULL. False when the
     * image cannot be read.
     */
    bool dbg_find(dbg_info *info, const char *image_path, const char *tree, const char *search, dbg_found *found,
                  char *used, size_t used_size);

#ifdef __cplusplus
}
#endif

#endif
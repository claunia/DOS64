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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file peicon.h
 * @brief Reads the .icon section of a PE file, to show a program's icon in the file manager (D344).
 */

#ifndef MAXVIEW_PEICON_H
#define MAXVIEW_PEICON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Icon kinds in the .icon section (D344). */
#define PE_ICON_KIND_SVG 1
#define PE_ICON_KIND_PNG 2

    /** One icon entry from a program's .icon section. */
    typedef struct
    {
        uint16_t kind;            ///< PE_ICON_KIND_SVG or PE_ICON_KIND_PNG.
        uint16_t width, height;   ///< The picture's own size in pixels.
        unsigned char *data;      ///< The SVG text or PNG bytes.
        int      size;            ///< The data's length in bytes.
    } pe_icon_entry;

    /** All icons loaded from a program's .icon section. */
    typedef struct
    {
        pe_icon_entry entries[8]; ///< At most 8 icons per program.
        int           count;
    } pe_icon_set;

    /** Reads all icons of the PE file at @p path.
     *  Returns true when at least one icon was found and loaded into @p set
     *  (which the caller frees with pe_icon_set_free()).
     *  Returns false when the file has no .icon section, is not a PE, or cannot be read. */
    bool pe_icon_load(const char *path, pe_icon_set *set);

    /** Frees all icon data in a set. */
    void pe_icon_set_free(pe_icon_set *set);

    /**
     * Selects the best icon for a target size (D344): a PNG of the exact size
     * asked for, then an SVG (drawn at any size), then the nearest PNG scaled.
     * Returns the entry, or NULL when the set is empty.
     */
    const pe_icon_entry *pe_icon_select(const pe_icon_set *set, int width, int height);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_PEICON_H

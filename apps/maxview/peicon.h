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

    /** A loaded icon: SVG data ready to render, or NULL when the file has none. */
    typedef struct
    {
        char     *svg_data;   ///< The SVG text, null-terminated; NULL when none.
        int       svg_size;   ///< Its length, without the null.
        uint16_t  width;      ///< The SVG's own width.
        uint16_t  height;     ///< The SVG's own height.
    } pe_icon;

    /** Reads the first SVG icon of the PE file at @p path.
     *  Returns true when an icon was found and loaded into @p icon (which the caller frees with pe_icon_free()).
     *  Returns false when the file has no .icon section, is not a PE, or cannot be read. */
    bool pe_icon_load(const char *path, pe_icon *icon);

    /** Frees an icon's data. */
    void pe_icon_free(pe_icon *icon);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_PEICON_H

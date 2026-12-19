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
 * @file schemes.h
 * @brief MAXVIEW's colour schemes: DR DOS 6's colour sets in GEM's colours and fill patterns, GEM's palette, and
 *        the Color Schemes dialog.
 */

#ifndef MAXVIEW_SCHEMES_H
#define MAXVIEW_SCHEMES_H

#include "ui.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A fill as GEM's VDI gives it: colours 0 to 15, an interior (hollow, solid, pattern or hatch) and its style. */
    typedef struct
    {
        uint8_t foreground, background;
        uint8_t interior;  ///< SCHEME_HOLLOW, SCHEME_SOLID, SCHEME_PATTERN or SCHEME_HATCH.
        uint8_t style;     ///< A pattern's density, 1 to 8.
    } scheme_fill;

#define SCHEME_HOLLOW  0
#define SCHEME_SOLID   1
#define SCHEME_PATTERN 2
#define SCHEME_HATCH   3

    /** A colour set, its parts named as ViewMAX's own INI file names them. */
    typedef struct
    {
        char        name[32];
        scheme_fill title;     ///< Name: an active window's title bar.
        scheme_fill info;      ///< Info: information lines.
        scheme_fill inactive;  ///< Slctdname: other windows' title bars, which are dimmed.
        scheme_fill desktop;   ///< Desktop: between the windows.
        scheme_fill track;     ///< Slider: scroll bars, under the slider.
        scheme_fill face;      ///< Button: raised things.
    } scheme;

#define SCHEMES_MAX 10  ///< ViewMAX's limit.

    typedef struct
    {
        scheme sets[SCHEMES_MAX];
        int    count;
        int    current;
    } scheme_list;

    /** The eight colour sets DR DOS 6 came with, Color the current one. */
    void schemes_defaults(scheme_list *l);

    /** The colour MAXVIEW draws with for GEM's colour @p vdi. */
    uint8_t schemes_colour(int vdi);

    /** GEM's pattern of density @p style, 1 (lightest) to 8 (solid). */
    const gfx_pattern *schemes_pattern(int style);

    /** A GEM fill as MAXVIEW draws it. */
    ui_fill schemes_fill(scheme_fill f);

    /** Gives @p t the colour set's fills. */
    void schemes_apply(const scheme *s, ui_theme *t);

    /** GEM's palette, 8 bits a component, for MAXVIEW's colours 0 to 15. */
    void schemes_palette(uint8_t rgb[16][3]);

    /** The Color Schemes dialog, which previews the set chosen; true when one was chosen with OK. */
    bool schemes_dialog(ui *u, scheme_list *l);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_SCHEMES_H
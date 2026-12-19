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
 * @file settings.h
 * @brief MAXVIEW.INI: the preferences, the windows, the programs list and the colour sets, in the layout of
 *        ViewMAX's VIEWMAX.INI.
 */

#ifndef MAXVIEW_SETTINGS_H
#define MAXVIEW_SETTINGS_H

#include "apps.h"
#include "schemes.h"
#include "view.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What MAXVIEW.INI holds. */
    typedef struct
    {
        view_prefs   prefs;
        bool         click_menus;
        bool         have_windows;  ///< The file gave the windows.
        view_state   windows[2];
        app_list    *apps;     ///< Replaced when the file has a [Programs] section.
        scheme_list *schemes;  ///< Replaced when the file has colour sets; its current set too.
    } settings;

    /** Reads MAXVIEW.INI's @p text into @p s, which keeps what the file does not give. */
    void settings_read(const char *text, size_t length, settings *s);

    /** Writes @p s as MAXVIEW.INI; its length, or 0 when @p size is too small. */
    size_t settings_write(const settings *s, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_SETTINGS_H
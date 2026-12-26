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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file theme.h
 * @brief CPANEL's Theme category: presets and the system theme's seventeen colours (D409).
 */

#ifndef CPANEL_THEME_H
#define CPANEL_THEME_H

#include "cpanel.h"

#define CP_THEME_COLOUR_COUNT 17

/** The Theme dialog's tabs, in the category descriptor's order. */
enum
{
    CP_THEME_TAB_PRESET,
    CP_THEME_TAB_TEXT,
    CP_THEME_TAB_PARTS,
    CP_THEME_TAB_LINES
};

/** The working theme and the host-edited controls, kept while the modal tabs are rebuilt. */
typedef struct
{
    sap_theme theme;
    sap_field fields[CP_THEME_COLOUR_COUNT];
    char      hex[CP_THEME_COLOUR_COUNT][7];
    sap_list  list;
    char      names[16 * 40];
    int       preset;
} cp_theme_state;

extern cp_theme_state theme_state;

int  cp_theme_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
void cp_theme_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
int  cp_theme_apply(sap_handle *h, const cpanel_category *cat);
void cp_theme_open(sap_handle *h, const cpanel_category *cat);

#endif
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
 * @file display.h
 * @brief CPANEL's Display category: Sapphire's scale and the loader's resolution (D409).
 */

#ifndef CPANEL_DISPLAY_H
#define CPANEL_DISPLAY_H

#include "cpanel.h"

#define CP_DISPLAY_RESOLUTION_CAP 17 /* Keep, fifteen usual sizes, and one custom size already in LOADER.INI. */

/** The Display dialog's working state, kept while its modal controls are rebuilt. */
typedef struct
{
    int  current;   ///< The Scale key when the dialog opened; positive values above 4 get their own choice.
    int  scale;     ///< The scale OK will write.
    int  selected;  ///< The checked radio: 0 automatic, 1 to 4 fixed, 5 the current value above 4.
    char custom[64];

    int      resolution_selected;
    int      resolution_was;     ///< The resolution chosen when the dialog opened: OK writes LOADER.INI only on a change.
    int      resolution_count;
    char     resolution_names[1024];                            ///< The list's lines, separated by newlines.
    char     resolution_values[CP_DISPLAY_RESOLUTION_CAP][32];  ///< Index 0 is empty: remove resolution=.
    sap_list resolution_list;
    char     resolution_current[96];
} cp_display_state;

extern cp_display_state display_state;

int  cp_display_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
void cp_display_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
int  cp_display_apply(sap_handle *h, const cpanel_category *cat);
void cp_display_open(sap_handle *h, const cpanel_category *cat);

#endif
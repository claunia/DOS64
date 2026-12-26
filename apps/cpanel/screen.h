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
 * @file screen.h
 * @brief CPANEL's Screen category: console lines and ANSI.SYS (D409).
 */

#ifndef CPANEL_SCREEN_H
#define CPANEL_SCREEN_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    enum
    {
        CP_SCREEN_TAB_LINES,
        CP_SCREEN_TAB_ANSI
    };

    typedef struct
    {
        cp_text_file config, autoexec;
        char         directory[300];
        unsigned     lines, was_lines;
        bool         ansi, was_ansi;
    } cp_screen_state;

    extern cp_screen_state screen_state;

    bool cp_screen_open_paths(cp_screen_state *state, const char *config, const char *config_backup,
                              const char *autoexec, const char *autoexec_backup, const char *directory);
    void cp_screen_close(cp_screen_state *state);

    int  cp_screen_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_screen_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_screen_apply(sap_handle *h, const cpanel_category *cat);
    void cp_screen_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
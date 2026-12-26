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
 * @file mouse.h
 * @brief CPANEL's Mouse category: the pointer's speed and acceleration, CONFIG.SYS's MOUSE= (D409).
 */

#ifndef CPANEL_MOUSE_H
#define CPANEL_MOUSE_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Mouse dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_MOUSE_TAB_SPEED,
        CP_MOUSE_TAB_ACCELERATION
    };

    /** The settings, as typed or chosen: "" for a sensitivity left at its default, 50. */
    typedef struct
    {
        char     mouse[3][4];  ///< MOUSE='s sensitivities across, down and of the threshold; "" for 50.
        unsigned profile;      ///< MOUSE='s acceleration profile, 0 to 3 for 1 to 4.
    } cp_mouse_settings;

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file      config;
        cp_mouse_settings cur, was;
        sap_field         fields[3];
        char              shown[3][80];  ///< The texts the fields were last filled or synced with.
        char              alert[120];    ///< The validation message being shown.
    } cp_mouse_state;

    extern cp_mouse_state mouse_state;

    /** Opens explicit paths, for the host's tests. */
    bool cp_mouse_open_paths(cp_mouse_state *state, const char *config, const char *config_backup);

    /** Frees the open file. */
    void cp_mouse_close(cp_mouse_state *state);

    int  cp_mouse_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_mouse_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_mouse_apply(sap_handle *h, const cpanel_category *cat);
    void cp_mouse_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
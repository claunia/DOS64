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
 * @file regional.h
 * @brief CPANEL's Regional settings: country, code page and keyboard layout (D409).
 */

#ifndef CPANEL_REGIONAL_H
#define CPANEL_REGIONAL_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define CP_REGIONAL_MAX_COUNTRIES 256
#define CP_REGIONAL_MAX_LAYOUTS   256
#define CP_REGIONAL_MAX_CODEPAGES 16

    /** The Regional settings dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_REGIONAL_TAB_COUNTRY,
        CP_REGIONAL_TAB_CODEPAGE,
        CP_REGIONAL_TAB_KEYBOARD
    };

    /** The working settings and list data, kept while the modal tabs are rebuilt. Zero-initialize before first use. */
    typedef struct
    {
        cp_text_file config, autoexec;

        void    *country_file;
        size_t   country_size;
        uint16_t countries[CP_REGIONAL_MAX_COUNTRIES];
        unsigned country_count;
        char     layout_codes[CP_REGIONAL_MAX_LAYOUTS][9];
        unsigned layout_count;
        uint16_t codepages[CP_REGIONAL_MAX_CODEPAGES];
        unsigned codepage_count;

        uint16_t country, codepage, was_country, was_codepage;
        char     layout[9], was_layout[9];
        sap_list list;

        char country_items[CP_REGIONAL_MAX_COUNTRIES * 64];
        char codepage_items[CP_REGIONAL_MAX_CODEPAGES * 40];
        char layout_items[CP_REGIONAL_MAX_LAYOUTS * 32];
    } cp_regional_state;

    extern cp_regional_state regional_state;

    /** Opens explicit paths, for the host's tests; missing COUNTRY.SYS or KEYBOARD.SYS simply offers no choices. */
    bool cp_regional_open_paths(cp_regional_state *state, const char *config, const char *config_backup,
                                const char *autoexec, const char *autoexec_backup, const char *country_sys,
                                const char *keyboard_sys);

    /** Frees the open files and country data. */
    void cp_regional_close(cp_regional_state *state);

    int  cp_regional_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_regional_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_regional_apply(sap_handle *h, const cpanel_category *cat);
    void cp_regional_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
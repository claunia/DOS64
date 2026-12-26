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
 * @file loader.h
 * @brief CPANEL's Loader category: LOADER.INI's log, logo, runtime services, EDID and USB quirks (D409).
 */

#ifndef CPANEL_LOADER_H
#define CPANEL_LOADER_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Loader dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_LOADER_TAB_LOG,
        CP_LOADER_TAB_LOGO,
        CP_LOADER_TAB_PICTURE,
        CP_LOADER_TAB_RUNTIME,
        CP_LOADER_TAB_EDID,
        CP_LOADER_TAB_QUIRKS
    };

    /** The start-up log's destinations, as log_values[] in loader.c. */
    enum
    {
        CP_LOADER_LOG_SERIAL,  ///< The default.
        CP_LOADER_LOG_SCREEN,
        CP_LOADER_LOG_BOTH,
        CP_LOADER_LOG_NONE
    };

    /** The start-up logo's choices. */
    enum
    {
        CP_LOADER_LOGO_DOS64,  ///< C:\LOGO.SYS, the default.
        CP_LOADER_LOGO_NONE,
        CP_LOADER_LOGO_OTHER
    };

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        uint8_t    *data;  ///< The original LOADER.INI's bytes, for the backup; NULL when there is none.
        size_t      size;
        config_text original, text;
        bool        exists;

        unsigned log, was_log;                    ///< CP_LOADER_LOG_*.
        unsigned runtime, was_runtime;            ///< 0 use them (the default), 1 off.
        unsigned edid, was_edid;                  ///< 0 no (the default), 1 dump.
        unsigned logo, was_logo;                  ///< CP_LOADER_LOGO_*.
        char     picture[128], was_picture[128];  ///< LOGO_OTHER's file, as C:\PATH.
        char     quirks[256], was_quirks[256];    ///< usb-storage.quirks=, as written; empty for none.
        char     boot;                            ///< The drive DOS64 started from, for the picture's validation.

        sap_field picture_field, quirks_field;
        char      picture_shown[80], quirks_shown[80];  ///< The texts the fields were last filled or synced with.
        char      alert[160];                           ///< The validation message being shown.
    } cp_loader_state;

    extern cp_loader_state loader_state;

    /** Opens LOADER.INI's bytes, for the host's tests and the program's open; NULL @p data is an absent file. */
    bool cp_loader_open_data(cp_loader_state *state, const void *data, size_t size, char boot);

    /** Frees the open file and its texts. */
    void cp_loader_close(cp_loader_state *state);

    int  cp_loader_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_loader_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_loader_apply(sap_handle *h, const cpanel_category *cat);
    void cp_loader_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
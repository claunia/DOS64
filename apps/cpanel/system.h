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
 * @file system.h
 * @brief CPANEL's System category: the kernel's settings that CONFIG.SYS gives as directives (D409).
 */

#ifndef CPANEL_SYSTEM_H
#define CPANEL_SYSTEM_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The System dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_SYSTEM_TAB_BREAK,
        CP_SYSTEM_TAB_BUFFERS,
        CP_SYSTEM_TAB_FILES,
        CP_SYSTEM_TAB_HOSTNAME,
        CP_SYSTEM_TAB_LASTDRIVE,
        CP_SYSTEM_TAB_MOUSE,
        CP_SYSTEM_TAB_ACCELERATION,
        CP_SYSTEM_TAB_NUMLOCK,
        CP_SYSTEM_TAB_POWER,
        CP_SYSTEM_TAB_SHELL,
        CP_SYSTEM_TAB_SWITCHES,
        CP_SYSTEM_TAB_IGNORED
    };

    /** The editable fields, in their state array's order. */
    enum
    {
        CP_SYSTEM_FIELD_BUFFERS,
        CP_SYSTEM_FIELD_FILES,
        CP_SYSTEM_FIELD_HOSTNAME,
        CP_SYSTEM_FIELD_MOUSE_ACROSS,
        CP_SYSTEM_FIELD_MOUSE_DOWN,
        CP_SYSTEM_FIELD_MOUSE_THRESHOLD,
        CP_SYSTEM_FIELD_POWER_DISK,
        CP_SYSTEM_FIELD_POWER_MONITOR,
        CP_SYSTEM_FIELD_POWER_SLEEP,
        CP_SYSTEM_FIELD_POWER_OFF,
        CP_SYSTEM_FIELD_SHELL,
        CP_SYSTEM_FIELD_COUNT
    };

    /** The settings, as typed or chosen: "" for a directive that is not there, the kernel's default then. */
    typedef struct
    {
        char     break_[8];  ///< ON or OFF.
        char     buffers[8], files[8], hostname[64], lastdrive[4], numlock[8], shell[200];
        bool     fast, no_prompt, conventional;  ///< SWITCHES' /F, /N and /K.
        char     mouse[3][4];     ///< MOUSE='s sensitivities across, down and of the threshold; "" for 50.
        unsigned profile;         ///< MOUSE='s acceleration profile, 0 to 3 for 1 to 4.
        char     power[4][6];     ///< POWERSAVE='s DISK, MONITOR, SLEEP and OFF minutes; "" for never.
        bool     remove_ignored;  ///< DOS= and STACKS= taken out.
    } cp_system_settings;

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file       config;
        cp_system_settings cur, was;
        bool               ignored_present;  ///< CONFIG.SYS has DOS= or STACKS=.
        bool               can_sleep;        ///< The kernel says this computer can sleep.

        sap_field fields[CP_SYSTEM_FIELD_COUNT];
        char      shown[CP_SYSTEM_FIELD_COUNT][80];  ///< The texts the fields were last filled or synced with.
        sap_list  list;
        char      lastdrive_items[26 * 32];
        char      alert[200];  ///< The validation message being shown.
    } cp_system_state;

    extern cp_system_state system_state;

    /** Opens explicit paths, for the host's tests. */
    bool cp_system_open_paths(cp_system_state *state, const char *config, const char *config_backup);

    /** Frees the open file. */
    void cp_system_close(cp_system_state *state);

    int  cp_system_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_system_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_system_apply(sap_handle *h, const cpanel_category *cat);
    void cp_system_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
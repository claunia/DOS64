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
 * @file startup.h
 * @brief CPANEL's Start-up category: MIXER /LOAD, JOYSTICK /LOAD and Sapphire at the end of AUTOEXEC.BAT (D409).
 */

#ifndef CPANEL_STARTUP_H
#define CPANEL_STARTUP_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Start-up dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_START_TAB_VOLUMES,
        CP_START_TAB_JOYSTICK,
        CP_START_TAB_SAPPHIRE
    };

    /** The working settings, kept while the modal tabs are rebuilt. Zero-initialize before use. */
    typedef struct
    {
        cp_text_file autoexec, config;

        unsigned mixer, was_mixer;        ///< MIXER /LOAD in AUTOEXEC.BAT.
        unsigned joystick, was_joystick;  ///< JOYSTICK /LOAD in AUTOEXEC.BAT.
        unsigned sapphire, was_sapphire;  ///< SAPPHIRE, or a legacy MAXVIEW line, in AUTOEXEC.BAT.
        bool     sound;                   ///< A sound card's driver (AC97, HDA) is loaded in CONFIG.SYS.
    } cp_startup_state;

    extern cp_startup_state startup_state;

    /** Opens AUTOEXEC.BAT and CONFIG.SYS; reads nothing else, so the host's tests can hand the state its files. */
    bool cp_startup_open_files(cp_startup_state *state, const char *autoexec, const char *autoexec_backup,
                               const char *config, const char *config_backup);

    /** Reads the three choices from AUTOEXEC.BAT and the sound card from CONFIG.SYS. Pure: no kernel calls. */
    void cp_startup_read_settings(cp_startup_state *state);

    /** Frees the open files' texts. */
    void cp_startup_close(cp_startup_state *state);

    int  cp_startup_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_startup_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_startup_apply(sap_handle *h, const cpanel_category *cat);
    void cp_startup_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
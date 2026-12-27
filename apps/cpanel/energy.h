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
 * @file energy.h
 * @brief CPANEL's Energy category: the power management times, CONFIG.SYS's POWERSAVE= (D409).
 */

#ifndef CPANEL_ENERGY_H
#define CPANEL_ENERGY_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The editable fields, in their state array's order: DISK, MONITOR, SLEEP and OFF. */
    enum
    {
        CP_ENERGY_FIELD_DISK,
        CP_ENERGY_FIELD_MONITOR,
        CP_ENERGY_FIELD_SLEEP,
        CP_ENERGY_FIELD_OFF,
        CP_ENERGY_FIELD_COUNT
    };

    /** The working settings and the dialog's data, kept while the modal dialog is rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file config;
        char         power[4][6], was_power[4][6];  ///< POWERSAVE='s minutes; "" for never.
        bool         can_sleep;                     ///< The kernel says this computer can sleep.
        sap_field    fields[CP_ENERGY_FIELD_COUNT];
        char         shown[CP_ENERGY_FIELD_COUNT][80];  ///< The texts the fields were last filled or synced with.
        char         alert[120];                        ///< The validation message being shown.
    } cp_energy_state;

    extern cp_energy_state energy_state;

    /** Opens explicit paths, for the host's tests. */
    bool cp_energy_open_paths(cp_energy_state *state, const char *config, const char *config_backup);

    /** Frees the open file. */
    void cp_energy_close(cp_energy_state *state);

    int  cp_energy_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_energy_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_energy_apply(sap_handle *h, const cpanel_category *cat);
    void cp_energy_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif
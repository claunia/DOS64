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
 * @file display.c
 * @brief CPANEL's Display category, starting with SAPPHIRE.INI's Scale key (D409).
 *
 * Scale is read only when SAPPHIRE.EXE starts, so the dialog says that a change takes effect at the next start.
 * The working selection changes nothing until OK writes it.
 */

#include "display.h"

#include <stdio.h>
#include <string.h>

#include "settings.h"

cp_display_state display_state;

void cp_display_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    memset(&display_state, 0, sizeof(display_state));
    display_state.current = cp_settings_scale_read(CP_SAPPHIRE_INI);
    display_state.scale   = display_state.current;

    if(display_state.current > 4)
    {
        display_state.selected = 5;
        snprintf(display_state.custom, sizeof(display_state.custom), CP_STR(CP_STR_DISPLAY_SCALE_CUSTOM),
                 display_state.current);
    }
    else
        display_state.selected = display_state.current > 0 ? display_state.current : 0;
}

int cp_display_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;
    (void)tab;

    int radios = display_state.current > 4 ? 6 : 5;

    if(cap < 4 + radios) return -1;

    cpanel_set_object(&objs[0], SAP_OBJ_TEXT, 0, 0, 460, 16, CP_STR(CP_STR_DISPLAY_SCALE_LINE1), 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, 18, 460, 16, CP_STR(CP_STR_DISPLAY_SCALE_LINE2), 0, 0);
    cpanel_set_object(&objs[2], SAP_OBJ_TEXT, 0, 36, 460, 16, CP_STR(CP_STR_DISPLAY_SCALE_LINE3), 0, 0);
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, 64, 100, 22, CP_STR(CP_STR_DISPLAY_SCALE_LABEL), 0, 0);

    static const int labels[] = {
        CP_STR_DISPLAY_SCALE_AUTO, CP_STR_DISPLAY_SCALE_1, CP_STR_DISPLAY_SCALE_2,
        CP_STR_DISPLAY_SCALE_3,    CP_STR_DISPLAY_SCALE_4,
    };

    for(int i = 0; i < radios; i++)
    {
        const char *label = i < 5 ? CP_STR(labels[i]) : display_state.custom;
        int         flags = SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0);

        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, 88 + i * 24, 440, 22, label, (uintptr_t)i, flags);

        if(i == display_state.selected) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    (void)cat;
    return 4 + radios;
}

void cp_display_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;
    (void)tab;

    for(int i = 4; i < count; i++)
        if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
        {
            int choice = i - 4;

            display_state.selected = choice;
            display_state.scale    = choice < 5 ? choice : display_state.current;
        }
}

int cp_display_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    if(cp_settings_scale_write(CP_SAPPHIRE_INI, display_state.scale)) return 0;

    sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_DISPLAY_SAVE_FAILED), CP_STR(CP_STR_BTN_OK), 0);
    return 1;
}
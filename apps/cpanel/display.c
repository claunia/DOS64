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
 * @brief CPANEL's Display category: SAPPHIRE.INI's Scale key and LOADER.INI's resolution (D409).
 *
 * Scale is read only when SAPPHIRE.EXE starts, and the loader chooses the resolution before DOS64 starts. The
 * dialog therefore explains which restart each change needs. Its working selections change nothing until OK;
 * OK never reboots the computer.
 */

#include "display.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <efiboot/efiboot.h>

#include "settings.h"

cp_display_state display_state;

static void open_scale(void)
{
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

static int add_resolution(const char *value)
{
    for(int i = 1; i < display_state.resolution_count; i++)
        if(!dos64_stricmp(display_state.resolution_values[i], value)) return i;

    int index = display_state.resolution_count;

    if(index >= CP_DISPLAY_RESOLUTION_CAP) return -1;

    size_t used = strlen(display_state.resolution_names);
    int written = snprintf(display_state.resolution_names + used, sizeof(display_state.resolution_names) - used, "%s%s",
                           used ? "\n" : "", value);

    if(written < 0 || (size_t)written >= sizeof(display_state.resolution_names) - used) return -1;

    snprintf(display_state.resolution_values[index], sizeof(display_state.resolution_values[index]), "%s", value);
    display_state.resolution_count++;
    return index;
}

static void open_resolution(sap_handle *h)
{
    (void)h;

    display_state.resolution_count    = 1;
    display_state.resolution_selected = 0; /* Keep, until LOADER.INI names a size */
    snprintf(display_state.resolution_names, sizeof(display_state.resolution_names), "%s",
             CP_STR(CP_STR_DISPLAY_RESOLUTION_KEEP));

    static const unsigned sizes[][2] = {
        { 640,  480},
        { 800,  600},
        {1024,  768},
        {1280,  720},
        {1280,  800},
        {1280, 1024},
        {1366,  768},
        {1440,  900},
        {1600,  900},
        {1600, 1200},
        {1680, 1050},
        {1920, 1080},
        {1920, 1200},
        {2560, 1440},
        {3840, 2160},
    };

    for(size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
    {
        char value[32];

        snprintf(value, sizeof(value), "%ux%u", sizes[i][0], sizes[i][1]);
        add_resolution(value);
    }

    size_t   size = 0;
    uint8_t *data = efiboot_read_file(CP_LOADER_INI, &size);
    char     current[32];

    if(data && cp_settings_resolution_read(data, size, current, sizeof(current)))
    {
        if(!dos64_stricmp(current, "keep"))
            display_state.resolution_selected = 0;
        else
        {
            int selected = add_resolution(current);

            if(selected >= 0) display_state.resolution_selected = selected;
        }
    }

    free(data);

    display_state.resolution_was           = display_state.resolution_selected;
    display_state.resolution_list.selected = display_state.resolution_selected;
    display_state.resolution_list.top =
        display_state.resolution_selected > 5 ? display_state.resolution_selected - 5 : 0;

    char        mode[32];
    const char *now = CP_STR(CP_STR_DISPLAY_RESOLUTION_UNKNOWN);

    for(int64_t m = dos64_video_next_mode(-1); m >= 0; m = dos64_video_next_mode(m))
    {
        dos64_video_mode info;

        if(dos64_video_mode_info((unsigned)m, &info) >= 0 && info.graphics && info.native)
        {
            snprintf(mode, sizeof(mode), "%ux%u", info.width, info.height);
            now = mode;
        }
    }

    snprintf(display_state.resolution_current, sizeof(display_state.resolution_current),
             CP_STR(CP_STR_DISPLAY_RESOLUTION_NOW), now);
}

void cp_display_open(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    memset(&display_state, 0, sizeof(display_state));
    open_scale();
    open_resolution(h);
}

static int build_scale(const cpanel_category *cat, sap_object *objs, int cap)
{
    int radios = display_state.current > 4 ? 6 : 5;

    if(cap < 4 + radios) return -1;

    int y = CP_BODY_Y(cat);

    cpanel_set_object(&objs[0], SAP_OBJ_TEXT, 0, y, 460, 16, CP_STR(CP_STR_DISPLAY_SCALE_LINE1), 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, y + 18, 460, 16, CP_STR(CP_STR_DISPLAY_SCALE_LINE2), 0, 0);
    cpanel_set_object(&objs[2], SAP_OBJ_TEXT, 0, y + 36, 460, 16, CP_STR(CP_STR_DISPLAY_SCALE_LINE3), 0, 0);
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 100, 22, CP_STR(CP_STR_DISPLAY_SCALE_LABEL), 0, 0);

    static const int labels[] = {
        CP_STR_DISPLAY_SCALE_AUTO, CP_STR_DISPLAY_SCALE_1, CP_STR_DISPLAY_SCALE_2,
        CP_STR_DISPLAY_SCALE_3,    CP_STR_DISPLAY_SCALE_4,
    };

    for(int i = 0; i < radios; i++)
    {
        const char *label = i < 5 ? CP_STR(labels[i]) : display_state.custom;
        int         flags = SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0);

        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 88 + i * 24, 440, 22, label, (uintptr_t)i, flags);

        if(i == display_state.selected) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 4 + radios;
}

static int build_resolution(const cpanel_category *cat, sap_object *objs, int cap)
{
    if(cap < 7) return -1;

    int y = CP_BODY_Y(cat);

    cpanel_set_object(&objs[0], SAP_OBJ_TEXT, 0, y, 460, 16, CP_STR(CP_STR_DISPLAY_RESOLUTION_LINE1), 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, y + 18, 460, 16, CP_STR(CP_STR_DISPLAY_RESOLUTION_LINE2), 0, 0);
    cpanel_set_object(&objs[2], SAP_OBJ_TEXT, 0, y + 36, 460, 16, CP_STR(CP_STR_DISPLAY_RESOLUTION_LINE3), 0, 0);
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 54, 460, 16, display_state.resolution_current, 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_TEXT, 0, y + 72, 460, 16, CP_STR(CP_STR_DISPLAY_RESOLUTION_REBOOT), 0, 0);
    cpanel_set_object(&objs[5], SAP_OBJ_TEXT, 0, y + 98, 100, 22, CP_STR(CP_STR_DISPLAY_RESOLUTION_LABEL), 0, 0);
    cpanel_set_object(&objs[6], SAP_OBJ_LIST, 0, y + 122, 440, 140, display_state.resolution_names,
                      (uintptr_t)&display_state.resolution_list, SAP_OBJ_FLAG_SELECTABLE);
    return 7;
}

int cp_display_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(tab == 0) return build_scale(cat, objs, cap);

    if(tab == 1) return build_resolution(cat, objs, cap);

    return -1;
}

void cp_display_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    if(tab == 1)
    {
        int selected = display_state.resolution_list.selected;

        if(selected >= 0 && selected < display_state.resolution_count) display_state.resolution_selected = selected;

        return;
    }

    if(tab != 0) return;

    for(int i = 4; i < count; i++)
        if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
        {
            int choice = i - 4;

            display_state.selected = choice;
            display_state.scale    = choice < 5 ? choice : display_state.current;
        }
}

static bool save_resolution(void)
{
    /* Nothing chosen differently: LOADER.INI and its backup stay as they are. */
    if(display_state.resolution_selected == display_state.resolution_was) return true;

    size_t   old_size = 0;
    uint8_t *old      = efiboot_read_file(CP_LOADER_INI, &old_size);

    /* With no file, the default is already in effect and there is nothing to create or back up. */
    if(!old && display_state.resolution_selected == 0) return true;

    const char *value    = display_state.resolution_selected > 0
                               ? display_state.resolution_values[display_state.resolution_selected]
                               : NULL;
    size_t      new_size = 0;
    uint8_t    *new_data = cp_settings_resolution_write(old, old_size, value, &new_size);

    if(!new_data)
    {
        free(old);
        return false;
    }

    bool ok = !old || efiboot_write_file(CP_LOADER_BAK, old, old_size);

    if(ok) ok = efiboot_write_file(CP_LOADER_INI, new_data, new_size);

    free(new_data);
    free(old);
    return ok;
}

int cp_display_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    if(display_state.scale != display_state.current && !cp_settings_scale_write(CP_SAPPHIRE_INI, display_state.scale))
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_DISPLAY_SAVE_FAILED), CP_STR(CP_STR_BTN_OK), 0);
        return 1;
    }

    if(!save_resolution())
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_DISPLAY_RESOLUTION_SAVE_FAILED), CP_STR(CP_STR_BTN_OK), 0);
        return 1;
    }

    /* What OK wrote is what a second OK compares with. */
    display_state.resolution_was = display_state.resolution_selected;

    return 0;
}
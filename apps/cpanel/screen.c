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
 * @file screen.c
 * @brief CPANEL's console lines and ANSI.SYS: AUTOEXEC.BAT's MODE CON and CONFIG.SYS's DEVICE (D409).
 */

#include "screen.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_screen_state screen_state;

static void read_settings(cp_screen_state *state)
{
    state->lines = 25;

    long mode = config_find_command_for(&state->autoexec.original, "MODE", "CON");

    if(mode >= 0)
    {
        const char *line = state->autoexec.original.lines[mode];

        for(const char *p = line; *p; p++)
            if(!strncmp(p, "LINES=", 6) || !strncmp(p, "lines=", 6) || !strncmp(p, "Lines=", 6))
            {
                unsigned lines = (unsigned)strtoul(p + 6, NULL, 10);

                state->lines = lines >= 50 ? 50 : lines >= 43 ? 43 : 25;
            }
    }

    state->ansi      = config_find_device(&state->config.original, "ANSI") >= 0;
    state->was_lines = state->lines;
    state->was_ansi  = state->ansi;
}

bool cp_screen_open_paths(cp_screen_state *state, const char *config, const char *config_backup, const char *autoexec,
                          const char *autoexec_backup, const char *directory)
{
    cp_screen_close(state);

    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);
    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);

    snprintf(state->directory, sizeof(state->directory), "%s", directory);
    read_settings(state);
    return config_ok && autoexec_ok;
}

void cp_screen_close(cp_screen_state *state)
{
    cp_settings_text_close(&state->config);
    cp_settings_text_close(&state->autoexec);
    memset(state, 0, sizeof(*state));
}

void cp_screen_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char config[300], config_backup[300], autoexec[300], autoexec_backup[300], directory[300];

    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);
    snprintf(directory, sizeof(directory), "%c:\\DOS64", boot);
    cp_screen_open_paths(&screen_state, config, config_backup, autoexec, autoexec_backup, directory);
}

int cp_screen_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 7 || tab < CP_SCREEN_TAB_LINES || tab > CP_SCREEN_TAB_ANSI) return -1;

    static const int lines[2][3] = {
        {CP_STR_SCREEN_LINE1, CP_STR_SCREEN_LINE2, CP_STR_SCREEN_LINE3},
        {  CP_STR_ANSI_LINE1,   CP_STR_ANSI_LINE2,   CP_STR_ANSI_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    if(tab == CP_SCREEN_TAB_LINES)
    {
        static const int labels[] = {CP_STR_SCREEN_25, CP_STR_SCREEN_43, CP_STR_SCREEN_50};
        int              selected = screen_state.lines == 50 ? 2 : screen_state.lines == 43 ? 1 : 0;

        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SCREEN_LABEL), 0, 0);

        for(int i = 0; i < 3; i++)
        {
            cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                              SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

            if(i == selected) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
        }

        return 7;
    }

    static const int labels[] = {CP_STR_ANSI_LOAD, CP_STR_ANSI_DONT};
    int              selected = screen_state.ansi ? 0 : 1;

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_ANSI_LABEL), 0, 0);

    for(int i = 0; i < 2; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if(i == selected) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 6;
}

void cp_screen_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    for(int i = 4; i < count; i++)
        if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
        {
            if(tab == CP_SCREEN_TAB_LINES)
                screen_state.lines = i == 6 ? 50 : i == 5 ? 43 : 25;
            else
                screen_state.ansi = i == 4;
        }
}

int cp_screen_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    if(screen_state.lines != screen_state.was_lines)
    {
        if(screen_state.lines == 25)
            config_remove_command_for(&screen_state.autoexec.text, "MODE", "CON");
        else
        {
            char line[32];

            snprintf(line, sizeof(line), "MODE CON LINES=%u", screen_state.lines);

            if(!config_set_command_for(&screen_state.autoexec.text, "MODE", "CON", line)) return -1;
        }

        if(!cp_settings_autoexec_echo_off(&screen_state.autoexec)) return -1;
    }

    if(screen_state.ansi != screen_state.was_ansi)
    {
        if(!screen_state.ansi)
            config_remove_device(&screen_state.config.text, "ANSI");
        else
        {
            char line[300];

            snprintf(line, sizeof(line), "DEVICE=%s\\ANSI.SYS", screen_state.directory);

            if(!config_set_device(&screen_state.config.text, "ANSI", line)) return -1;
        }
    }

    if(!cp_settings_text_write(&screen_state.config)) return -1;

    if(!cp_settings_text_write(&screen_state.autoexec)) return -1;

    return 0;
}
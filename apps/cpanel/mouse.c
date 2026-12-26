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
 * @file mouse.c
 * @brief CPANEL's Mouse category: MOUSE='s sensitivities across, down and of the double-speed threshold, and its
 * acceleration profile, on two tabs (D409).
 *
 * The values and the write are CONFIGURE's: a sensitivity left empty is 50, the profile 1 is Normal, and the line
 * carries only up to the last field not left at its default. The tabs keep their state in memory until OK; Cancel
 * changes no file. OK validates every field before writing anything.
 */

#include "mouse.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_mouse_state mouse_state;

static void read_settings(cp_mouse_state *state)
{
    char mouse[32] = "";

    config_directive_value(&state->config.original, "MOUSE", mouse, sizeof(mouse));

    // MOUSE=across,down,threshold,profile, any of them left out (D272).
    char *field = mouse;

    for(int i = 0; i < 4; i++)
    {
        size_t length = strcspn(field, ",");
        char   value[8];

        snprintf(value, sizeof(value), "%.*s", (int)(length < 7 ? length : 7), field);

        for(char *p = value; *p == ' ';) memmove(p, p + 1, strlen(p));

        value[strcspn(value, " ")] = 0;

        if(i < 3)
            snprintf(state->cur.mouse[i], sizeof(state->cur.mouse[i]), "%s", strcmp(value, "50") ? value : "");
        else
            state->cur.profile = atoi(value) >= 1 && atoi(value) <= 4 ? (unsigned)atoi(value) - 1 : 0;

        field += length;

        if(*field) field++;
    }

    state->was = state->cur;
}

/** Fills the speed fields from the working settings, called when the dialog opens. */
static void fill_fields(cp_mouse_state *state)
{
    for(int i = 0; i < 3; i++)
    {
        snprintf(state->shown[i], sizeof(state->shown[i]), "%s", state->cur.mouse[i]);

        sap_field *field = &state->fields[i];

        memset(field, 0, sizeof(*field));
        snprintf(field->text, sizeof(field->text), "%s", state->shown[i]);
        field->length = (int)strlen(field->text);
        field->cursor = field->length;
        field->max    = 3;
    }
}

bool cp_mouse_open_paths(cp_mouse_state *state, const char *config, const char *config_backup)
{
    cp_mouse_close(state);

    bool ok = cp_settings_text_open(&state->config, config, config_backup);

    read_settings(state);
    fill_fields(state);
    return ok;
}

void cp_mouse_close(cp_mouse_state *state)
{
    cp_settings_text_close(&state->config);
    memset(state, 0, sizeof(*state));
}

void cp_mouse_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char config[300], config_backup[300];

    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    cp_mouse_open_paths(&mouse_state, config, config_backup);
}

static int build_speed(cp_mouse_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_MOUSE_ACROSS_LABEL, CP_STR_MOUSE_DOWN_LABEL, CP_STR_MOUSE_THRESHOLD_LABEL};

    for(int i = 0; i < 3; i++)
    {
        cpanel_set_object(&objs[3 + i], SAP_OBJ_TEXT, 0, y + 64 + i * 26, 200, 22, CP_STR(labels[i]), 0, 0);
        cpanel_set_object(&objs[6 + i], SAP_OBJ_FIELD, 210, y + 64 + i * 26, 60, 22, NULL, (uintptr_t)&state->fields[i],
                          SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    }

    return 9;
}

static int build_acceleration(cp_mouse_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_MOUSE_ACCEL_NORMAL, CP_STR_MOUSE_ACCEL_MODERATE, CP_STR_MOUSE_ACCEL_FAST,
                                 CP_STR_MOUSE_ACCEL_FASTEST};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_MOUSE_ACCEL_LABEL), 0, 0);

    for(int i = 0; i < 4; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if(state->cur.profile == (unsigned)i) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 8;
}

int cp_mouse_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 9 || tab < CP_MOUSE_TAB_SPEED || tab > CP_MOUSE_TAB_ACCELERATION) return -1;

    static const int lines[2][3] = {
        {      CP_STR_MOUSE_LINE1,       CP_STR_MOUSE_LINE2,       CP_STR_MOUSE_LINE3},
        {CP_STR_MOUSE_ACCEL_LINE1, CP_STR_MOUSE_ACCEL_LINE2, CP_STR_MOUSE_ACCEL_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    if(tab == CP_MOUSE_TAB_SPEED) return build_speed(&mouse_state, objs, y);

    return build_acceleration(&mouse_state, objs, y);
}

void cp_mouse_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    if(tab == CP_MOUSE_TAB_SPEED)
    {
        for(int k = 0; k < 3; k++)
            for(int i = 0; i < count; i++)
                if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)&mouse_state.fields[k])
                {
                    const sap_field *field = (const sap_field *)objs[i].value;

                    if(strcmp(field->text, mouse_state.shown[k]))
                    {
                        snprintf(mouse_state.shown[k], sizeof(mouse_state.shown[k]), "%s", field->text);
                        snprintf(mouse_state.cur.mouse[k], sizeof(mouse_state.cur.mouse[k]), "%s", field->text);
                    }

                    break;
                }

        return;
    }

    for(int i = 4; i < count; i++)
        if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
            mouse_state.cur.profile = (unsigned)(i - 4);
}

/** Whether @p value is empty or a whole number from 1 to 100. */
static bool sensitivity_valid(const char *value)
{
    char *end;

    if(!*value) return true;

    long n = strtol(value, &end, 10);

    return !*end && isdigit((unsigned char)*value) && n >= 1 && n <= 100;
}

int cp_mouse_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_mouse_state *state = &mouse_state;

    static const int names[] = {CP_STR_MOUSE_ACROSS_NAME, CP_STR_MOUSE_DOWN_NAME, CP_STR_MOUSE_THRESHOLD_NAME};

    state->alert[0] = 0;

    for(int i = 0; i < 3 && !state->alert[0]; i++)
        if(!sensitivity_valid(state->cur.mouse[i]))
            snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_MOUSE_INVALID), CP_STR(names[i]));

    if(state->alert[0])
    {
        sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
        state->alert[0] = 0;
        return 1;
    }

    // MOUSE=, without the trailing fields left at their defaults, or no line at all.
    if(memcmp(state->cur.mouse, state->was.mouse, sizeof(state->cur.mouse)) || state->cur.profile != state->was.profile)
    {
        char mouse[32];
        int  last = state->cur.profile       ? 3
                    : state->cur.mouse[2][0] ? 2
                    : state->cur.mouse[1][0] ? 1
                    : state->cur.mouse[0][0] ? 0
                                             : -1;

        mouse[0] = 0;

        for(int i = 0; i <= last; i++)
        {
            char field[8];

            if(i < 3)
                snprintf(field, sizeof(field), "%s", state->cur.mouse[i]);
            else
                snprintf(field, sizeof(field), "%u", state->cur.profile + 1);

            snprintf(mouse + strlen(mouse), sizeof(mouse) - strlen(mouse), "%s%s", i ? "," : "", field);
        }

        if(mouse[0])
            config_set_directive(&state->config.text, "MOUSE", mouse);
        else
            config_remove_directive(&state->config.text, "MOUSE");
    }

    if(!cp_settings_text_write(&state->config)) return -1;

    return 0;
}
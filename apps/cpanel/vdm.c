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
 * @file vdm.c
 * @brief CPANEL's VDM category: the VDM's settings, VDM.INI's value or its default, each changed with what it does
 *        and what each of its choices does in view (D409).
 *
 * The settings are apps/configure/vdmtable.c's, made from what VDM /SETTINGS lists (D263), as CONFIGURE's are. The
 * main dialog lists them all, VDM.INI's marked *; Change opens a setting's own dialog, whose What it does button
 * shows its help and the selected choice's in an alert, since a dialog's text does not wrap. OK writes VDM.INI: a
 * changed setting takes its line, one set back to its default loses it.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include "cpanel.h"
#include "settings.h"
#include "vdm.h"

#include "../configure/vdmtable.h"

cp_vdm_state vdm_state;

/** The setting's list line: its mark, [section], name and value, cut to the line's slot. */
static void label(cp_vdm_state *state, unsigned i)
{
    const vdm_setting *s = &vdm_settings[i];

    snprintf(state->lines[i], sizeof(state->lines[0]), "%c [%s] %s = %s", state->in_ini[i] ? '*' : ' ', s->section,
             s->name, state->values[i]);
}

/** Joins the list's lines with \n into the list object's text. */
static void rebuild_list_text(cp_vdm_state *state)
{
    char *p = state->list_text;

    for(unsigned i = 0; i < state->count; i++)
    {
        size_t len = strlen(state->lines[i]);

        memcpy(p, state->lines[i], len);
        p += len;

        if(i + 1 < state->count) *p++ = '\n';
    }

    *p = 0;
}

bool cp_vdm_open_files(cp_vdm_state *state, const char *ini, const char *backup, const char *directory)
{
    cp_vdm_close(state);

    snprintf(state->directory, sizeof(state->directory), "%s", directory);

    return cp_settings_text_open(&state->ini, ini, backup);
}

void cp_vdm_close(cp_vdm_state *state)
{
    cp_settings_text_close(&state->ini);
    memset(state, 0, sizeof(*state));
}

void cp_vdm_read_settings(cp_vdm_state *state)
{
    state->count = vdm_setting_count < CP_VDM_SETTINGS ? vdm_setting_count : CP_VDM_SETTINGS;

    for(unsigned i = 0; i < state->count; i++)
    {
        const vdm_setting *s = &vdm_settings[i];

        state->in_ini[i] =
            config_ini_value(&state->ini.original, s->section, s->name, state->values[i], sizeof(state->values[0]));

        if(!state->in_ini[i]) snprintf(state->values[i], sizeof(state->values[0]), "%s", s->default_value);

        snprintf(state->was[i], sizeof(state->was[0]), "%s", state->values[i]);
        label(state, i);
    }

    state->selected        = state->count ? 0 : -1;
    state->list.top        = 0;
    state->list.selected   = state->selected;
    state->list.paint      = NULL;
    state->list.paint_data = NULL;

    rebuild_list_text(state);
}

int cp_vdm_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;
    (void)tab;

    if(cap < 8) return -1;

    cp_vdm_state *state = &vdm_state;

    static const int lines[] = {CP_STR_VDM_LINE1, CP_STR_VDM_LINE2, CP_STR_VDM_LINE3, CP_STR_VDM_LINE4,
                                CP_STR_VDM_LINE5};
    int              y       = CP_BODY_Y(cat);

    for(unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + 4 + (int)i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

    cpanel_set_object(&objs[5], SAP_OBJ_TEXT, 0, y + 100, 200, 22, CP_STR(CP_STR_VDM_SETTINGS_LABEL), 0, 0);
    cpanel_set_object(&objs[6], SAP_OBJ_BUTTON, 380, y + 98, 80, 24, CP_STR(CP_STR_VDM_CHANGE), CP_CMD_BASE,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[7], SAP_OBJ_LIST, 0, y + 126, 460, cat->h - 126 - 34, state->list_text,
                      (uintptr_t)&state->list, SAP_OBJ_FLAG_SELECTABLE);

    return 8;
}

void cp_vdm_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;
    (void)tab;
    (void)objs;
    (void)count;

    /* The host edits the list's sap_list in the state's memory, so the selection is already here. */
    vdm_state.selected = vdm_state.list.selected;
}

int cp_vdm_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    cp_vdm_state *state = &vdm_state;

    for(unsigned i = 0; i < state->count; i++)
    {
        const vdm_setting *s = &vdm_settings[i];

        if(!strcmp(state->values[i], state->was[i])) continue;

        if(!dos64_stricmp(state->values[i], s->default_value ? s->default_value : ""))
            config_ini_remove(&state->ini.text, s->section, s->name);
        else
            config_ini_set(&state->ini.text, s->section, s->name, state->values[i]);
    }

    if(!cp_settings_text_write(&state->ini)) return -1;

    return 0;
}

void cp_vdm_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char directory[300], ini[300], backup[300];

    snprintf(directory, sizeof(directory), "%c:\\DOS64", boot);
    snprintf(ini, sizeof(ini), "%s\\VDM\\VDM.INI", directory);
    snprintf(backup, sizeof(backup), "%s\\VDM\\VDM.BAK", directory);

    if(!cp_vdm_open_files(&vdm_state, ini, backup, directory)) return;

    cp_vdm_read_settings(&vdm_state);
}

/** The change dialog's working value follows its editor: the choice list's selection or the field's text. */
static void change_sync(cp_vdm_state *state)
{
    const vdm_setting *s = &vdm_settings[state->editing];

    if(s->choice_count)
    {
        int sel = state->choice_list.selected;

        if(sel >= 0 && (unsigned)sel < s->choice_count && (unsigned)sel < CP_VDM_CHOICES)
            snprintf(state->edit, sizeof(state->edit), "%s", s->choices[sel].value);
    }
    else
        snprintf(state->edit, sizeof(state->edit), "%s", state->field.text);
}

/** Starts changing setting @p i: the working value, the field and the choice list are initialized from its current
 *  value. Returns false when a free value is too long for a field (79 characters at most). */
bool cp_vdm_change_begin(cp_vdm_state *state, unsigned i)
{
    const vdm_setting *s = &vdm_settings[i];

    if(!s->choice_count && strlen(state->values[i]) >= sizeof(state->field.text)) return false;

    state->editing = i;

    snprintf(state->edit, sizeof(state->edit), "%s", state->values[i]);

    memset(&state->field, 0, sizeof(state->field));
    snprintf(state->field.text, sizeof(state->field.text), "%s", state->edit);
    state->field.length = (int)strlen(state->field.text);
    state->field.cursor = state->field.length;
    state->field.max    = (int)sizeof(state->field.text) - 1;

    if(s->choice_count)
    {
        unsigned n = s->choice_count < CP_VDM_CHOICES ? s->choice_count : CP_VDM_CHOICES;
        char    *p = state->choice_text;

        for(unsigned k = 0; k < n; k++)
        {
            snprintf(state->choice_lines[k], sizeof(state->choice_lines[0]), "%s", s->choices[k].value);

            size_t len = strlen(state->choice_lines[k]);

            memcpy(p, state->choice_lines[k], len);
            p += len;

            if(k + 1 < n) *p++ = '\n';
        }

        *p = 0;

        int chosen = 0;

        for(unsigned k = 0; k < n; k++)
            if(!dos64_stricmp(s->choices[k].value, state->values[i])) chosen = (int)k;

        state->choice_list.selected   = n ? chosen : -1;
        state->choice_list.top        = chosen > 2 ? chosen - 2 : 0;
        state->choice_list.paint      = NULL;
        state->choice_list.paint_data = NULL;
    }

    return true;
}

void cp_vdm_change_default(cp_vdm_state *state)
{
    const vdm_setting *s   = &vdm_settings[state->editing];
    const char        *def = s->default_value ? s->default_value : "";

    snprintf(state->edit, sizeof(state->edit), "%s", def);

    if(s->choice_count)
    {
        state->choice_list.selected = -1;

        for(unsigned k = 0; k < s->choice_count && k < CP_VDM_CHOICES; k++)
            if(!dos64_stricmp(s->choices[k].value, def)) state->choice_list.selected = (int)k;

        if(state->choice_list.selected > 4)
            state->choice_list.top = state->choice_list.selected - 4;
        else if(state->choice_list.selected >= 0)
            state->choice_list.top = 0;
    }
    else
    {
        snprintf(state->field.text, sizeof(state->field.text), "%s", def);
        state->field.length = (int)strlen(state->field.text);
        state->field.cursor = state->field.length;
    }
}

void cp_vdm_change_accept(cp_vdm_state *state)
{
    snprintf(state->values[state->editing], sizeof(state->values[0]), "%s", state->edit);
    label(state, state->editing);
    rebuild_list_text(state);
}

void cp_vdm_help_text(cp_vdm_state *state)
{
    const vdm_setting *s = &vdm_settings[state->editing];

    snprintf(state->alert, sizeof(state->alert), "%s", s->help ? s->help : "");

    if(s->choice_count)
    {
        int sel = state->choice_list.selected;

        if(sel >= 0 && (unsigned)sel < s->choice_count && (unsigned)sel < CP_VDM_CHOICES && s->choices[sel].help &&
           *s->choices[sel].help)
        {
            size_t used = strlen(state->alert);

            snprintf(state->alert + used, sizeof(state->alert) - used, "\n\n%s", s->choices[sel].help);
        }
    }
}

int cp_vdm_build_change(cp_vdm_state *state, sap_object *objs, int cap)
{
    const vdm_setting *s = &vdm_settings[state->editing];

    if(cap < 8) return -1;

    snprintf(state->title, sizeof(state->title), CP_STR(CP_STR_VDM_TITLE), s->section, s->name);
    snprintf(state->default_line, sizeof(state->default_line), CP_STR(CP_STR_VDM_DEFAULT_LINE),
             s->default_value && *s->default_value ? s->default_value : CP_STR(CP_STR_VDM_NOTHING));

    cpanel_set_object(&objs[0], SAP_OBJ_BOX, 0, 0, 480, 340, state->title, 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, 8, 460, 18, state->default_line, 0, 0);
    cpanel_set_object(&objs[2], SAP_OBJ_TEXT, 0, 34, 80, 22, CP_STR(CP_STR_VDM_VALUE_LABEL), 0, 0);

    if(s->choice_count)
        cpanel_set_object(&objs[3], SAP_OBJ_LIST, 90, 32, 370, 240, state->choice_text, (uintptr_t)&state->choice_list,
                          SAP_OBJ_FLAG_SELECTABLE);
    else
        cpanel_set_object(&objs[3], SAP_OBJ_FIELD, 90, 32, 370, 24, NULL, (uintptr_t)&state->field,
                          SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);

    cpanel_set_object(&objs[4], SAP_OBJ_BUTTON, 0, 284, 150, 24, CP_STR(CP_STR_VDM_WHAT), CP_VDM_CMD_WHAT,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[5], SAP_OBJ_BUTTON, 160, 284, 90, 24, CP_STR(CP_STR_VDM_DEFAULT_BUTTON), CP_VDM_CMD_DEFAULT,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[6], SAP_OBJ_BUTTON, 280, 284, 80, 24, CP_STR(CP_STR_BTN_OK), CP_VDM_CMD_OK,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[7], SAP_OBJ_BUTTON, 368, 284, 80, 24, CP_STR(CP_STR_BTN_CANCEL), CP_VDM_CMD_CANCEL,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);

    return 8;
}

/** Links the flat objects after the root as its children, in their array order, as the framework's dialogs do. */
static void link_children(sap_object *objects, int count)
{
    sap_object *root = &objects[0];

    root->child = count > 1 ? &objects[1] : NULL;
    root->last  = count > 1 ? &objects[count - 1] : NULL;

    for(int i = 1; i < count; i++)
    {
        objects[i].next  = i + 1 < count ? &objects[i + 1] : NULL;
        objects[i].child = NULL;
        objects[i].last  = NULL;
    }
}

/** The dialog that changes one setting: its choices or a field, What it does, Default, OK and Cancel. */
static void change_dialog(sap_handle *h, cp_vdm_state *state, unsigned i)
{
    if(!cp_vdm_change_begin(state, i))
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_VDM_TOO_LONG), CP_STR(CP_STR_BTN_OK), 0);
        return;
    }

    for(;;)
    {
        sap_object objs[8];
        int        n = cp_vdm_build_change(state, objs, 8);

        if(n < 0) return;

        link_children(objs, n);

        int r = sap_dialog_run(h, &objs[0]);

        change_sync(state);

        if(r == CP_VDM_CMD_CANCEL || r == -1) return;

        if(r == CP_VDM_CMD_WHAT)
        {
            cp_vdm_help_text(state);
            sap_dialog_alert(h, SAP_ICON_READ, state->alert, CP_STR(CP_STR_BTN_OK), 0);
            continue;
        }

        if(r == CP_VDM_CMD_DEFAULT)
        {
            cp_vdm_change_default(state);
            cp_vdm_change_accept(state);
            return;
        }

        if(r == CP_VDM_CMD_OK)
        {
            cp_vdm_change_accept(state);
            return;
        }

        return;
    }
}

void cp_vdm_command(sap_handle *h, const cpanel_category *cat, int tab, int command)
{
    (void)cat;
    (void)tab;

    cp_vdm_state *state = &vdm_state;

    if(command != CP_CMD_BASE) return;

    if(state->selected < 0 || (unsigned)state->selected >= state->count)
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_VDM_NO_SELECTION), CP_STR(CP_STR_BTN_OK), 0);
        return;
    }

    change_dialog(h, state, (unsigned)state->selected);
}
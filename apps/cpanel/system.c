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
 * @file system.c
 * @brief CPANEL's System category: BREAK, BUFFERS, FILES, HOSTNAME, LASTDRIVE, MOUSE, NUMLOCK, POWERSAVE, SHELL
 * and SWITCHES in CONFIG.SYS, each on a tab of its own (D409).
 *
 * The values and the writes are CONFIGURE's: a setting left at its default has no line, and DOS= and STACKS=,
 * which DOS64 accepts and ignores, offer their removal only when CONFIG.SYS has them. The tabs keep their state
 * in memory until OK; Cancel changes no file. OK validates every field before writing anything.
 */

#include "system.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_system_state system_state;

static const char *const power_names[4] = {"DISK", "MONITOR", "SLEEP", "OFF"};

static int stricmp_local(const char *a, const char *b)
{
    while(*a && *b)
    {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);

        if(ca != cb) return ca - cb;

        a++;
        b++;
    }

    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/** What a directive is set to, in upper case for the words of BREAK and NUMLOCK; "" when it is not there. */
static void value_of(const cp_system_state *state, const char *name, char *value, size_t size, bool upper)
{
    if(!config_directive_value(&state->config.original, name, value, size)) value[0] = 0;

    for(char *p = value; upper && *p; p++) *p = (char)toupper((unsigned char)*p);
}

static void read_settings(cp_system_state *state)
{
    cp_system_settings *c = &state->cur;
    char                switches[64];

    value_of(state, "BREAK", c->break_, sizeof(c->break_), true);
    value_of(state, "BUFFERS", c->buffers, sizeof(c->buffers), false);
    value_of(state, "FILES", c->files, sizeof(c->files), false);
    value_of(state, "HOSTNAME", c->hostname, sizeof(c->hostname), false);
    value_of(state, "LASTDRIVE", c->lastdrive, sizeof(c->lastdrive), true);
    value_of(state, "NUMLOCK", c->numlock, sizeof(c->numlock), true);

    // MOUSE=across,down,threshold,profile, any of them left out (D272).
    char mouse[32];

    value_of(state, "MOUSE", mouse, sizeof(mouse), false);

    char *field = mouse;

    for(int i = 0; i < 4; i++)
    {
        size_t length = strcspn(field, ",");
        char   value[8];

        snprintf(value, sizeof(value), "%.*s", (int)(length < 7 ? length : 7), field);

        for(char *p = value; *p == ' ';) memmove(p, p + 1, strlen(p));

        value[strcspn(value, " ")] = 0;

        if(i < 3)
            snprintf(c->mouse[i], sizeof(c->mouse[i]), "%s", strcmp(value, "50") ? value : "");
        else
            c->profile = atoi(value) >= 1 && atoi(value) <= 4 ? (unsigned)atoi(value) - 1 : 0;

        field += length;

        if(*field) field++;
    }

    // POWERSAVE=DISK:m,MONITOR:m,SLEEP:m,OFF:m, in any order, commas or blanks between (D406).
    char power[96];

    value_of(state, "POWERSAVE", power, sizeof(power), false);

    for(char *item = strtok(power, ", \t"); item; item = strtok(NULL, ", \t"))
    {
        char *colon = strchr(item, ':');

        if(!colon) continue;

        *colon = 0;

        for(int i = 0; i < 4; i++)
            if(!stricmp_local(item, power_names[i]))
                snprintf(c->power[i], sizeof(c->power[i]), "%s",
                         !stricmp_local(colon + 1, "OFF") || !strcmp(colon + 1, "0") ? "" : colon + 1);
    }

    value_of(state, "SHELL", c->shell, sizeof(c->shell), false);
    value_of(state, "SWITCHES", switches, sizeof(switches), true);

    // BUFFERS=n,m: the secondary cache's number is ignored; LASTDRIVE=x: without its colon.
    c->buffers[strcspn(c->buffers, ",")]     = 0;
    c->lastdrive[strcspn(c->lastdrive, ":")] = 0;
    c->fast                                  = strstr(switches, "/F") || strstr(switches, "-F");
    c->no_prompt                             = strstr(switches, "/N") || strstr(switches, "-N");
    c->conventional                          = strstr(switches, "/K") || strstr(switches, "-K");

    state->ignored_present = config_find_directive(&state->config.original, "DOS") >= 0 ||
                             config_find_directive(&state->config.original, "STACKS") >= 0;

    dos64_power_timers t = {.size = sizeof(t)};

    state->can_sleep = dos64_set_power_timers(NULL, &t) >= 0 && (t.flags & DOS64_POWER_CAN_SLEEP);

    state->was = state->cur;
}

/** The field's working value and its size, for the sync and the fill. */
static char *field_value(cp_system_state *state, int index, size_t *size)
{
    cp_system_settings *c = &state->cur;

    switch(index)
    {
        case CP_SYSTEM_FIELD_BUFFERS:
            *size = sizeof(c->buffers);
            return c->buffers;
        case CP_SYSTEM_FIELD_FILES:
            *size = sizeof(c->files);
            return c->files;
        case CP_SYSTEM_FIELD_HOSTNAME:
            *size = sizeof(c->hostname);
            return c->hostname;
        case CP_SYSTEM_FIELD_MOUSE_ACROSS:
            *size = sizeof(c->mouse[0]);
            return c->mouse[0];
        case CP_SYSTEM_FIELD_MOUSE_DOWN:
            *size = sizeof(c->mouse[1]);
            return c->mouse[1];
        case CP_SYSTEM_FIELD_MOUSE_THRESHOLD:
            *size = sizeof(c->mouse[2]);
            return c->mouse[2];
        case CP_SYSTEM_FIELD_POWER_DISK:
            *size = sizeof(c->power[0]);
            return c->power[0];
        case CP_SYSTEM_FIELD_POWER_MONITOR:
            *size = sizeof(c->power[1]);
            return c->power[1];
        case CP_SYSTEM_FIELD_POWER_SLEEP:
            *size = sizeof(c->power[2]);
            return c->power[2];
        case CP_SYSTEM_FIELD_POWER_OFF:
            *size = sizeof(c->power[3]);
            return c->power[3];
        default:
            *size = sizeof(c->shell);
            return c->shell;
    }
}

static int field_max(int index)
{
    switch(index)
    {
        case CP_SYSTEM_FIELD_BUFFERS:
            return 5;
        case CP_SYSTEM_FIELD_FILES:
            return 4;
        case CP_SYSTEM_FIELD_HOSTNAME:
            return 63;
        case CP_SYSTEM_FIELD_MOUSE_ACROSS:
        case CP_SYSTEM_FIELD_MOUSE_DOWN:
        case CP_SYSTEM_FIELD_MOUSE_THRESHOLD:
            return 3;
        case CP_SYSTEM_FIELD_POWER_DISK:
        case CP_SYSTEM_FIELD_POWER_MONITOR:
        case CP_SYSTEM_FIELD_POWER_SLEEP:
        case CP_SYSTEM_FIELD_POWER_OFF:
            return 4;
        default:
            return 79;  // SHELL: sap_field's text holds 80 bytes; longer lines keep their unedited value.
    }
}

/** Fills the fields from the working settings, called when the dialog opens. */
static void fill_fields(cp_system_state *state)
{
    for(int i = 0; i < CP_SYSTEM_FIELD_COUNT; i++)
    {
        size_t size  = 0;
        char  *value = field_value(state, i, &size);
        int    max   = field_max(i);

        snprintf(state->shown[i], sizeof(state->shown[i]), "%.*s", max, value);

        sap_field *field = &state->fields[i];

        memset(field, 0, sizeof(*field));
        snprintf(field->text, sizeof(field->text), "%s", state->shown[i]);
        field->length = (int)strlen(field->text);
        field->cursor = field->length;
        field->max    = max;
    }
}

bool cp_system_open_paths(cp_system_state *state, const char *config, const char *config_backup)
{
    cp_system_close(state);

    bool ok = cp_settings_text_open(&state->config, config, config_backup);

    read_settings(state);
    fill_fields(state);
    return ok;
}

void cp_system_close(cp_system_state *state)
{
    cp_settings_text_close(&state->config);
    memset(state, 0, sizeof(*state));
}

void cp_system_open(sap_handle *h, const cpanel_category *cat)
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
    cp_system_open_paths(&system_state, config, config_backup);
}

static void set_field(sap_object *obj, cp_system_state *state, int index, int x, int y, int w)
{
    cpanel_set_object(obj, SAP_OBJ_FIELD, x, y, w, 22, NULL, (uintptr_t)&state->fields[index],
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
}

static int build_radios(sap_object *objs, int y, const int *labels, int count, int selected)
{
    for(int i = 0; i < count; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if(i == selected) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 4 + count;
}

static int build_lastdrive(cp_system_state *state, sap_object *objs, int y)
{
    size_t used     = 0;
    int    selected = 0;

    for(int i = 0; i < 26; i++)
    {
        char letter = (char)('Z' - i);
        char item[32];

        if(i == 0)
            snprintf(item, sizeof(item), "%s", CP_STR(CP_STR_SYSTEM_LASTDRIVE_DEFAULT));
        else
            snprintf(item, sizeof(item), "%c:", letter);

        int written = snprintf(state->lastdrive_items + used, sizeof(state->lastdrive_items) - used, "%s%s",
                               used ? "\n" : "", item);

        if(written > 0 && (size_t)written < sizeof(state->lastdrive_items) - used) used += (size_t)written;

        if(state->cur.lastdrive[0] == letter) selected = i;
    }

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SYSTEM_LASTDRIVE_LABEL), 0, 0);

    state->list.selected = selected;
    state->list.top      = selected > 5 ? selected - 5 : 0;
    cpanel_set_object(&objs[4], SAP_OBJ_LIST, 0, y + 88, 440, 180, state->lastdrive_items, (uintptr_t)&state->list,
                      SAP_OBJ_FLAG_SELECTABLE);
    return 5;
}

static int build_mouse(cp_system_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_SYSTEM_MOUSE_ACROSS_LABEL, CP_STR_SYSTEM_MOUSE_DOWN_LABEL,
                                 CP_STR_SYSTEM_MOUSE_THRESHOLD_LABEL};

    for(int i = 0; i < 3; i++)
    {
        cpanel_set_object(&objs[3 + i], SAP_OBJ_TEXT, 0, y + 64 + i * 26, 200, 22, CP_STR(labels[i]), 0, 0);
        set_field(&objs[6 + i], state, CP_SYSTEM_FIELD_MOUSE_ACROSS + i, 210, y + 64 + i * 26, 60);
    }

    return 9;
}

static int build_power(cp_system_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_SYSTEM_POWER_DISK_LABEL, CP_STR_SYSTEM_POWER_MONITOR_LABEL,
                                 CP_STR_SYSTEM_POWER_SLEEP_LABEL, CP_STR_SYSTEM_POWER_OFF_LABEL};

    for(int i = 0; i < 4; i++)
    {
        cpanel_set_object(&objs[3 + i], SAP_OBJ_TEXT, 0, y + 64 + i * 26, 220, 22, CP_STR(labels[i]), 0, 0);
        set_field(&objs[7 + i], state, CP_SYSTEM_FIELD_POWER_DISK + i, 230, y + 64 + i * 26, 60);
    }

    return 11;
}

static int build_switches(cp_system_state *state, sap_object *objs, int y)
{
    static const int labels[]  = {CP_STR_SYSTEM_SWITCH_F, CP_STR_SYSTEM_SWITCH_N, CP_STR_SYSTEM_SWITCH_K};
    const bool       checked[] = {state->cur.fast, state->cur.no_prompt, state->cur.conventional};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SYSTEM_SWITCHES_LABEL), 0, 0);

    for(int i = 0; i < 3; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_CHECK, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE);

        if(checked[i]) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 7;
}

int cp_system_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 11 || tab < CP_SYSTEM_TAB_BREAK || tab > CP_SYSTEM_TAB_IGNORED) return -1;

    static const int lines[12][3] = {
        {    CP_STR_SYSTEM_BREAK_LINE1,     CP_STR_SYSTEM_BREAK_LINE2,     CP_STR_SYSTEM_BREAK_LINE3},
        {  CP_STR_SYSTEM_BUFFERS_LINE1,   CP_STR_SYSTEM_BUFFERS_LINE2,   CP_STR_SYSTEM_BUFFERS_LINE3},
        {    CP_STR_SYSTEM_FILES_LINE1,     CP_STR_SYSTEM_FILES_LINE2,     CP_STR_SYSTEM_FILES_LINE3},
        { CP_STR_SYSTEM_HOSTNAME_LINE1,  CP_STR_SYSTEM_HOSTNAME_LINE2,  CP_STR_SYSTEM_HOSTNAME_LINE3},
        {CP_STR_SYSTEM_LASTDRIVE_LINE1, CP_STR_SYSTEM_LASTDRIVE_LINE2, CP_STR_SYSTEM_LASTDRIVE_LINE3},
        {    CP_STR_SYSTEM_MOUSE_LINE1,     CP_STR_SYSTEM_MOUSE_LINE2,     CP_STR_SYSTEM_MOUSE_LINE3},
        {    CP_STR_SYSTEM_ACCEL_LINE1,     CP_STR_SYSTEM_ACCEL_LINE2,     CP_STR_SYSTEM_ACCEL_LINE3},
        {  CP_STR_SYSTEM_NUMLOCK_LINE1,   CP_STR_SYSTEM_NUMLOCK_LINE2,   CP_STR_SYSTEM_NUMLOCK_LINE3},
        {    CP_STR_SYSTEM_POWER_LINE1,     CP_STR_SYSTEM_POWER_LINE2,     CP_STR_SYSTEM_POWER_LINE3},
        {    CP_STR_SYSTEM_SHELL_LINE1,     CP_STR_SYSTEM_SHELL_LINE2,     CP_STR_SYSTEM_SHELL_LINE3},
        { CP_STR_SYSTEM_SWITCHES_LINE1,  CP_STR_SYSTEM_SWITCHES_LINE2,  CP_STR_SYSTEM_SWITCHES_LINE3},
        {  CP_STR_SYSTEM_IGNORED_LINE1,   CP_STR_SYSTEM_IGNORED_LINE2,   CP_STR_SYSTEM_IGNORED_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    switch(tab)
    {
        case CP_SYSTEM_TAB_BREAK:
        {
            static const int labels[] = {CP_STR_SYSTEM_BREAK_OFF, CP_STR_SYSTEM_BREAK_ON};

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SYSTEM_BREAK_LABEL), 0, 0);
            return build_radios(objs, y, labels, 2, !strcmp(system_state.cur.break_, "ON") ? 1 : 0);
        }

        case CP_SYSTEM_TAB_BUFFERS:
        case CP_SYSTEM_TAB_FILES:
        case CP_SYSTEM_TAB_HOSTNAME:
        case CP_SYSTEM_TAB_SHELL:
        {
            static const int label_ids[] = {
                0, CP_STR_SYSTEM_BUFFERS_LABEL, CP_STR_SYSTEM_FILES_LABEL, CP_STR_SYSTEM_HOSTNAME_LABEL, 0, 0, 0, 0,
                0, CP_STR_SYSTEM_SHELL_LABEL};
            static const int field_ids[] = {
                0, CP_SYSTEM_FIELD_BUFFERS, CP_SYSTEM_FIELD_FILES, CP_SYSTEM_FIELD_HOSTNAME, 0, 0, 0, 0,
                0, CP_SYSTEM_FIELD_SHELL};
            int label_id = label_ids[tab];
            int field_id = field_ids[tab];
            int x        = tab == CP_SYSTEM_TAB_HOSTNAME ? 310 : tab == CP_SYSTEM_TAB_SHELL ? 230 : 220;
            int w        = tab == CP_SYSTEM_TAB_HOSTNAME ? 150 : tab == CP_SYSTEM_TAB_SHELL ? 230 : 80;

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 320, 22, CP_STR(label_id), 0, 0);
            set_field(&objs[4], &system_state, field_id, x, y + 64, w);
            return 5;
        }

        case CP_SYSTEM_TAB_LASTDRIVE:
            return build_lastdrive(&system_state, objs, y);

        case CP_SYSTEM_TAB_MOUSE:
            return build_mouse(&system_state, objs, y);

        case CP_SYSTEM_TAB_ACCELERATION:
        {
            static const int labels[] = {CP_STR_SYSTEM_ACCEL_NORMAL, CP_STR_SYSTEM_ACCEL_MODERATE,
                                         CP_STR_SYSTEM_ACCEL_FAST, CP_STR_SYSTEM_ACCEL_FASTEST};

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SYSTEM_ACCEL_LABEL), 0, 0);
            return build_radios(objs, y, labels, 4, (int)system_state.cur.profile);
        }

        case CP_SYSTEM_TAB_NUMLOCK:
        {
            static const int labels[] = {CP_STR_SYSTEM_NUMLOCK_LEAVE, CP_STR_SYSTEM_NUMLOCK_ON,
                                         CP_STR_SYSTEM_NUMLOCK_OFF};
            int              selected = !strcmp(system_state.cur.numlock, "ON")    ? 1
                                        : !strcmp(system_state.cur.numlock, "OFF") ? 2
                                                                                   : 0;

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SYSTEM_NUMLOCK_LABEL), 0, 0);
            return build_radios(objs, y, labels, 3, selected);
        }

        case CP_SYSTEM_TAB_POWER:
            return build_power(&system_state, objs, y);

        case CP_SYSTEM_TAB_SWITCHES:
            return build_switches(&system_state, objs, y);

        default:
        {
            if(!system_state.ignored_present)
            {
                cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_SYSTEM_IGNORED_NONE), 0, 0);
                return 4;
            }

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SYSTEM_IGNORED_LABEL), 0, 0);
            cpanel_set_object(&objs[4], SAP_OBJ_CHECK, 0, y + 92, 440, 22, CP_STR(CP_STR_SYSTEM_IGNORED_REMOVE), 0,
                              SAP_OBJ_FLAG_SELECTABLE);

            if(system_state.cur.remove_ignored) objs[4].state = SAP_OBJ_STATE_CHECKED;

            return 5;
        }
    }
}

/** Copies the host-edited fields of one tab into the working settings. */
static void sync_fields(cp_system_state *state, const sap_object *objs, int count, const int *indices, int n)
{
    for(int k = 0; k < n; k++)
    {
        int index = indices[k];

        for(int i = 0; i < count; i++)
            if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)&state->fields[index])
            {
                const sap_field *field = (const sap_field *)objs[i].value;

                if(strcmp(field->text, state->shown[index]))
                {
                    size_t size  = 0;
                    char  *value = field_value(state, index, &size);

                    snprintf(state->shown[index], sizeof(state->shown[index]), "%s", field->text);
                    snprintf(value, size, "%s", field->text);
                }

                break;
            }
    }
}

void cp_system_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    switch(tab)
    {
        case CP_SYSTEM_TAB_BUFFERS:
        {
            const int indices[] = {CP_SYSTEM_FIELD_BUFFERS};
            sync_fields(&system_state, objs, count, indices, 1);
            return;
        }

        case CP_SYSTEM_TAB_FILES:
        {
            const int indices[] = {CP_SYSTEM_FIELD_FILES};
            sync_fields(&system_state, objs, count, indices, 1);
            return;
        }

        case CP_SYSTEM_TAB_HOSTNAME:
        {
            const int indices[] = {CP_SYSTEM_FIELD_HOSTNAME};
            sync_fields(&system_state, objs, count, indices, 1);
            return;
        }

        case CP_SYSTEM_TAB_SHELL:
        {
            const int indices[] = {CP_SYSTEM_FIELD_SHELL};
            sync_fields(&system_state, objs, count, indices, 1);
            return;
        }

        case CP_SYSTEM_TAB_MOUSE:
        {
            const int indices[] = {CP_SYSTEM_FIELD_MOUSE_ACROSS, CP_SYSTEM_FIELD_MOUSE_DOWN,
                                   CP_SYSTEM_FIELD_MOUSE_THRESHOLD};
            sync_fields(&system_state, objs, count, indices, 3);
            return;
        }

        case CP_SYSTEM_TAB_POWER:
        {
            const int indices[] = {CP_SYSTEM_FIELD_POWER_DISK, CP_SYSTEM_FIELD_POWER_MONITOR,
                                   CP_SYSTEM_FIELD_POWER_SLEEP, CP_SYSTEM_FIELD_POWER_OFF};
            sync_fields(&system_state, objs, count, indices, 4);
            return;
        }

        case CP_SYSTEM_TAB_LASTDRIVE:
        {
            for(int i = 0; i < count; i++)
                if(objs[i].kind == SAP_OBJ_LIST && objs[i].value)
                {
                    const sap_list *list = (const sap_list *)objs[i].value;

                    if(list->selected < 0 || list->selected > 25) return;

                    if(list->selected == 0)
                        system_state.cur.lastdrive[0] = 0;
                    else
                        snprintf(system_state.cur.lastdrive, sizeof(system_state.cur.lastdrive), "%c",
                                 'Z' - list->selected);

                    return;
                }

            return;
        }

        case CP_SYSTEM_TAB_SWITCHES:
            for(int i = 4; i < count && i < 7; i++)
                if(objs[i].kind == SAP_OBJ_CHECK)
                {
                    bool checked = (objs[i].state & SAP_OBJ_STATE_CHECKED) != 0;

                    if(i == 4) system_state.cur.fast = checked;
                    if(i == 5) system_state.cur.no_prompt = checked;
                    if(i == 6) system_state.cur.conventional = checked;
                }

            return;

        case CP_SYSTEM_TAB_IGNORED:
            for(int i = 0; i < count; i++)
                if(objs[i].kind == SAP_OBJ_CHECK)
                    system_state.cur.remove_ignored = (objs[i].state & SAP_OBJ_STATE_CHECKED) != 0;

            return;

        default:
            for(int i = 4; i < count; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                {
                    if(tab == CP_SYSTEM_TAB_BREAK)
                        snprintf(system_state.cur.break_, sizeof(system_state.cur.break_), "%s", i == 5 ? "ON" : "OFF");
                    else if(tab == CP_SYSTEM_TAB_ACCELERATION)
                        system_state.cur.profile = (unsigned)(i - 4);
                    else if(tab == CP_SYSTEM_TAB_NUMLOCK)
                        snprintf(system_state.cur.numlock, sizeof(system_state.cur.numlock), "%s",
                                 i == 4   ? ""
                                 : i == 5 ? "ON"
                                          : "OFF");
                }

            return;
    }
}

/** Whether @p value is empty or a whole number from @p low to @p high. */
static bool number_in(const char *value, unsigned long low, unsigned long high)
{
    char *end;

    if(!*value) return true;

    unsigned long n = strtoul(value, &end, 10);

    return !*end && isdigit((unsigned char)*value) && n >= low && n <= high;
}

/** Whether @p value is empty or a name the kernel takes: a DNS label, 1 to 63 letters, digits and hyphens (D390). */
static bool valid_hostname(const char *value)
{
    size_t length = strlen(value);
    bool   ok     = length <= 63 && (!length || (value[0] != '-' && value[length - 1] != '-'));

    for(const char *p = value; ok && *p; p++)
        ok = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-';

    return ok;
}

/** Validates every field, reporting through @p state's alert; returns false when one is not valid. */
static bool validate(cp_system_state *state, sap_handle *h)
{
    const cp_system_settings *c = &state->cur;

    state->alert[0] = 0;

    if(!number_in(c->buffers, 1, 16384))
        snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_SYSTEM_NUMBER_INVALID), "BUFFERS", 1ul, 16384ul);
    else if(!number_in(c->files, 8, 4096))
        snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_SYSTEM_NUMBER_INVALID), "FILES", 8ul, 4096ul);
    else if(!valid_hostname(c->hostname))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SYSTEM_HOSTNAME_INVALID));
    else
    {
        static const int mouse_name_ids[] = {CP_STR_SYSTEM_MOUSE_ACROSS_NAME, CP_STR_SYSTEM_MOUSE_DOWN_NAME,
                                             CP_STR_SYSTEM_MOUSE_THRESHOLD_NAME};
        static const int power_name_ids[] = {CP_STR_SYSTEM_POWER_DISK_NAME, CP_STR_SYSTEM_POWER_MONITOR_NAME,
                                             CP_STR_SYSTEM_POWER_SLEEP_NAME, CP_STR_SYSTEM_POWER_OFF_NAME};

        for(int i = 0; i < 3 && !state->alert[0]; i++)
            if(!number_in(c->mouse[i], 1, 100))
                snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_SYSTEM_MOUSE_INVALID),
                         CP_STR(mouse_name_ids[i]));

        for(int i = 0; i < 4 && !state->alert[0]; i++)
            if(!number_in(c->power[i], 1, 1440))
                snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_SYSTEM_POWER_INVALID),
                         CP_STR(power_name_ids[i]));

        // power[2] is SLEEP: only a computer the kernel says can sleep may take a time.
        if(!state->alert[0] && c->power[2][0] && !state->can_sleep)
            snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SYSTEM_CANNOT_SLEEP));
    }

    if(state->alert[0])
    {
        sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
        state->alert[0] = 0;
        return false;
    }

    return true;
}

/** Sets @p name to @p value when it changed, or takes its line out for its default, an empty value. */
static void put(cp_system_state *state, const char *name, const char *value, const char *old)
{
    if(!strcmp(value, old)) return;

    if(*value)
        config_set_directive(&state->config.text, name, value);
    else
        config_remove_directive(&state->config.text, name);
}

int cp_system_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_system_state    *state = &system_state;
    cp_system_settings *c     = &state->cur;
    cp_system_settings *was   = &state->was;

    if(!validate(state, h)) return 1;

    // BREAK=OFF is the default: no line for it.
    put(state, "BREAK", strcmp(c->break_, "ON") ? "" : "ON", strcmp(was->break_, "ON") ? "" : "ON");
    put(state, "BUFFERS", c->buffers, was->buffers);
    put(state, "FILES", c->files, was->files);
    put(state, "HOSTNAME", c->hostname, was->hostname);
    put(state, "LASTDRIVE", c->lastdrive, was->lastdrive);
    put(state, "NUMLOCK", c->numlock, was->numlock);

    // MOUSE=, without the trailing fields left at their defaults, or no line at all.
    if(memcmp(c->mouse, was->mouse, sizeof(c->mouse)) || c->profile != was->profile)
    {
        char mouse[32];
        int  last = c->profile ? 3 : c->mouse[2][0] ? 2 : c->mouse[1][0] ? 1 : c->mouse[0][0] ? 0 : -1;

        mouse[0] = 0;

        for(int i = 0; i <= last; i++)
        {
            char field[8];

            if(i < 3)
                snprintf(field, sizeof(field), "%s", c->mouse[i]);
            else
                snprintf(field, sizeof(field), "%u", c->profile + 1);

            snprintf(mouse + strlen(mouse), sizeof(mouse) - strlen(mouse), "%s%s", i ? "," : "", field);
        }

        put(state, "MOUSE", mouse, "-");
    }

    // POWERSAVE=, with only the times set, or no line at all.
    if(memcmp(c->power, was->power, sizeof(c->power)))
    {
        char power[96] = "";

        for(int i = 0; i < 4; i++)
            if(c->power[i][0])
                snprintf(power + strlen(power), sizeof(power) - strlen(power), "%s%s:%s", power[0] ? "," : "",
                         power_names[i], c->power[i]);

        put(state, "POWERSAVE", power, "-");
    }

    put(state, "SHELL", c->shell, was->shell);

    if(c->fast != was->fast || c->no_prompt != was->no_prompt || c->conventional != was->conventional)
    {
        char switches[16] = "";

        if(c->fast) strcat(switches, " /F");

        if(c->no_prompt) strcat(switches, " /N");

        if(c->conventional) strcat(switches, " /K");

        put(state, "SWITCHES", switches[0] ? switches + 1 : "", "-");
    }

    if(c->remove_ignored)
    {
        config_remove_directive(&state->config.text, "DOS");
        config_remove_directive(&state->config.text, "STACKS");
    }

    if(!cp_settings_text_write(&state->config)) return -1;

    return 0;
}
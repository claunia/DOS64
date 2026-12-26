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
 * @file energy.c
 * @brief CPANEL's Energy category: POWERSAVE='s minutes for the disks, the monitor, sleep and switch-off (D409).
 *
 * The values and the write are CONFIGURE's: a time left empty is never, OFF:0 reads as never, and the line carries
 * only the times set. A sleep time is refused when the kernel says the computer cannot sleep. The dialog keeps its
 * state in memory until OK; Cancel changes no file. OK validates every field before writing anything.
 */

#include "energy.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_energy_state energy_state;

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

static void read_settings(cp_energy_state *state)
{
    char power[96] = "";

    config_directive_value(&state->config.original, "POWERSAVE", power, sizeof(power));

    // POWERSAVE=DISK:m,MONITOR:m,SLEEP:m,OFF:m, in any order, commas or blanks between (D406).
    for(char *item = strtok(power, ", \t"); item; item = strtok(NULL, ", \t"))
    {
        char *colon = strchr(item, ':');

        if(!colon) continue;

        *colon = 0;

        for(int i = 0; i < 4; i++)
            if(!stricmp_local(item, power_names[i]))
                snprintf(state->power[i], sizeof(state->power[i]), "%s",
                         !stricmp_local(colon + 1, "OFF") || !strcmp(colon + 1, "0") ? "" : colon + 1);
    }

    dos64_power_timers t = {.size = sizeof(t)};

    state->can_sleep = dos64_set_power_timers(NULL, &t) >= 0 && (t.flags & DOS64_POWER_CAN_SLEEP);

    memcpy(state->was_power, state->power, sizeof(state->power));
}

/** Fills the fields from the working settings, called when the dialog opens. */
static void fill_fields(cp_energy_state *state)
{
    for(int i = 0; i < CP_ENERGY_FIELD_COUNT; i++)
    {
        snprintf(state->shown[i], sizeof(state->shown[i]), "%s", state->power[i]);

        sap_field *field = &state->fields[i];

        memset(field, 0, sizeof(*field));
        snprintf(field->text, sizeof(field->text), "%s", state->shown[i]);
        field->length = (int)strlen(field->text);
        field->cursor = field->length;
        field->max    = 4;
    }
}

bool cp_energy_open_paths(cp_energy_state *state, const char *config, const char *config_backup)
{
    cp_energy_close(state);

    bool ok = cp_settings_text_open(&state->config, config, config_backup);

    read_settings(state);
    fill_fields(state);
    return ok;
}

void cp_energy_close(cp_energy_state *state)
{
    cp_settings_text_close(&state->config);
    memset(state, 0, sizeof(*state));
}

void cp_energy_open(sap_handle *h, const cpanel_category *cat)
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
    cp_energy_open_paths(&energy_state, config, config_backup);
}

int cp_energy_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;
    (void)tab;

    if(cap < 11) return -1;

    static const int lines[]  = {CP_STR_ENERGY_LINE1, CP_STR_ENERGY_LINE2, CP_STR_ENERGY_LINE3};
    static const int labels[] = {CP_STR_ENERGY_DISK_LABEL, CP_STR_ENERGY_MONITOR_LABEL, CP_STR_ENERGY_SLEEP_LABEL,
                                 CP_STR_ENERGY_OFF_LABEL};
    int              y        = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

    for(int i = 0; i < 4; i++)
    {
        cpanel_set_object(&objs[3 + i], SAP_OBJ_TEXT, 0, y + 64 + i * 26, 220, 22, CP_STR(labels[i]), 0, 0);
        cpanel_set_object(&objs[7 + i], SAP_OBJ_FIELD, 230, y + 64 + i * 26, 60, 22, NULL,
                          (uintptr_t)&energy_state.fields[i], SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    }

    return 11;
}

void cp_energy_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;
    (void)tab;

    for(int k = 0; k < CP_ENERGY_FIELD_COUNT; k++)
        for(int i = 0; i < count; i++)
            if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)&energy_state.fields[k])
            {
                const sap_field *field = (const sap_field *)objs[i].value;

                if(strcmp(field->text, energy_state.shown[k]))
                {
                    snprintf(energy_state.shown[k], sizeof(energy_state.shown[k]), "%s", field->text);
                    snprintf(energy_state.power[k], sizeof(energy_state.power[k]), "%s", field->text);
                }

                break;
            }
}

/** Whether @p value is empty or a whole number from 1 to 1440. */
static bool minutes_valid(const char *value)
{
    char *end;

    if(!*value) return true;

    long n = strtol(value, &end, 10);

    return !*end && isdigit((unsigned char)*value) && n >= 1 && n <= 1440;
}

int cp_energy_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_energy_state *state = &energy_state;

    static const int names[] = {CP_STR_ENERGY_DISK_NAME, CP_STR_ENERGY_MONITOR_NAME, CP_STR_ENERGY_SLEEP_NAME,
                                CP_STR_ENERGY_OFF_NAME};

    state->alert[0] = 0;

    for(int i = 0; i < 4 && !state->alert[0]; i++)
        if(!minutes_valid(state->power[i]))
            snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_ENERGY_INVALID), CP_STR(names[i]));

    // power[2] is SLEEP: only a computer the kernel says can sleep may take a time.
    if(!state->alert[0] && state->power[CP_ENERGY_FIELD_SLEEP][0] && !state->can_sleep)
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_ENERGY_CANNOT_SLEEP));

    if(state->alert[0])
    {
        sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
        state->alert[0] = 0;
        return 1;
    }

    // POWERSAVE=, with only the times set, or no line at all.
    if(memcmp(state->power, state->was_power, sizeof(state->power)))
    {
        char power[96] = "";

        for(int i = 0; i < 4; i++)
            if(state->power[i][0])
                snprintf(power + strlen(power), sizeof(power) - strlen(power), "%s%s:%s", power[0] ? "," : "",
                         power_names[i], state->power[i]);

        if(power[0])
            config_set_directive(&state->config.text, "POWERSAVE", power);
        else
            config_remove_directive(&state->config.text, "POWERSAVE");
    }

    if(!cp_settings_text_write(&state->config)) return -1;

    return 0;
}
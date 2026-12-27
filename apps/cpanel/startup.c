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
 * @file startup.c
 * @brief CPANEL's Start-up category, the last: MIXER /LOAD, when a sound card's driver is chosen, JOYSTICK /LOAD,
 *        and Sapphire at the end of AUTOEXEC.BAT (D409).
 *
 * Sapphire stays until it is left, so it must be AUTOEXEC.BAT's last line: the lines after it would wait for it.
 * The category comes last so that it applies last, after every other category has added its lines. The sound
 * card is read from CONFIG.SYS at open, as CONFIGURE's configure_sound() checks it.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include "cpanel.h"
#include "settings.h"
#include "startup.h"

cp_startup_state startup_state;

bool cp_startup_open_files(cp_startup_state *state, const char *autoexec, const char *autoexec_backup,
                           const char *config, const char *config_backup)
{
    cp_startup_close(state);

    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);
    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);

    return autoexec_ok && config_ok;
}

void cp_startup_close(cp_startup_state *state)
{
    cp_settings_text_close(&state->autoexec);
    cp_settings_text_close(&state->config);
    memset(state, 0, sizeof(*state));
}

void cp_startup_read_settings(cp_startup_state *state)
{
    const config_text *autoexec = &state->autoexec.original;
    const config_text *config   = &state->config.original;

    state->mixer    = config_find_command_for(autoexec, "MIXER", "/LOAD") >= 0;
    state->joystick = config_find_command_for(autoexec, "JOYSTICK", "/LOAD") >= 0;

    // A legacy MAXVIEW line counts too: MAXVIEW.EXE starts SAPPHIRE with MAXVIEW.APP.
    state->sapphire = config_find_command(autoexec, "SAPPHIRE") >= 0 || config_find_command(autoexec, "MAXVIEW") >= 0;

    state->was_mixer    = state->mixer;
    state->was_joystick = state->joystick;
    state->was_sapphire = state->sapphire;

    // DOS64's sound card drivers, as CONFIGURE's configure_sound() checks them.
    state->sound = config_find_device(config, "AC97") >= 0 || config_find_device(config, "HDA") >= 0;
}

void cp_startup_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char autoexec[300], autoexec_backup[300], config[300], config_backup[300];

    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);
    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);

    if(!cp_startup_open_files(&startup_state, autoexec, autoexec_backup, config, config_backup)) return;

    cp_startup_read_settings(&startup_state);
}

/** A label and two radios, No then Yes, the first starting the radio group. */
static int build_choice(sap_object *objs, int y, int label_id, int no_id, int yes_id, unsigned value, int index)
{
    cpanel_set_object(&objs[index], SAP_OBJ_TEXT, 0, y, 460, 22, CP_STR(label_id), 0, 0);
    cpanel_set_object(&objs[index + 1], SAP_OBJ_RADIO, 0, y + 28, 460, 22, CP_STR(no_id), 0,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_RADIO_GROUP);
    cpanel_set_object(&objs[index + 2], SAP_OBJ_RADIO, 0, y + 54, 460, 22, CP_STR(yes_id), 0, SAP_OBJ_FLAG_SELECTABLE);

    objs[index + (value ? 2 : 1)].state = SAP_OBJ_STATE_CHECKED;

    return index + 3;
}

int cp_startup_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    cp_startup_state *state = &startup_state;
    int               y     = CP_BODY_Y(cat);

    if(tab == CP_START_TAB_VOLUMES)
    {
        static const int lines[] = {CP_STR_START_MIXER_LINE1, CP_STR_START_MIXER_LINE2, CP_STR_START_MIXER_LINE3,
                                    CP_STR_START_MIXER_LINE4, CP_STR_START_MIXER_LINE5};

        if(cap < 8) return -1;

        for(unsigned i = 0; i < 5; i++)
            cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + (int)i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

        if(!state->sound)
        {
            cpanel_set_object(&objs[5], SAP_OBJ_TEXT, 0, y + 96, 460, 22, CP_STR(CP_STR_START_NO_SOUND), 0, 0);
            return 6;
        }

        return build_choice(objs, y + 96, CP_STR_START_MIXER_LABEL, CP_STR_START_MIXER_NO, CP_STR_START_MIXER_YES,
                            state->mixer, 5);
    }

    if(tab == CP_START_TAB_JOYSTICK)
    {
        static const int lines[] = {CP_STR_START_JOY_LINE1, CP_STR_START_JOY_LINE2, CP_STR_START_JOY_LINE3,
                                    CP_STR_START_JOY_LINE4, CP_STR_START_JOY_LINE5, CP_STR_START_JOY_LINE6};

        if(cap < 9) return -1;

        for(unsigned i = 0; i < 6; i++)
            cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + (int)i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

        return build_choice(objs, y + 112, CP_STR_START_JOY_LABEL, CP_STR_START_JOY_NO, CP_STR_START_JOY_YES,
                            state->joystick, 6);
    }

    static const int lines[] = {CP_STR_START_SAPPHIRE_LINE1, CP_STR_START_SAPPHIRE_LINE2, CP_STR_START_SAPPHIRE_LINE3,
                                CP_STR_START_SAPPHIRE_LINE4, CP_STR_START_SAPPHIRE_LINE5, CP_STR_START_SAPPHIRE_LINE6};

    if(cap < 9) return -1;

    for(unsigned i = 0; i < 6; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + (int)i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

    return build_choice(objs, y + 112, CP_STR_START_SAPPHIRE_LABEL, CP_STR_START_SAPPHIRE_NO, CP_STR_START_SAPPHIRE_YES,
                        state->sapphire, 6);
}

/** Copies the tab's checked radio into its choice: 0 for No, 1 for Yes. */
static void sync_choice(const sap_object *objs, int count, int first, unsigned *value)
{
    for(int i = first; i < count && i < first + 2; i++)
        if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED)) *value = (unsigned)(i - first);
}

void cp_startup_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    cp_startup_state *state = &startup_state;

    switch(tab)
    {
        case CP_START_TAB_VOLUMES:
            if(state->sound) sync_choice(objs, count, 6, &state->mixer);
            return;

        case CP_START_TAB_JOYSTICK:
            sync_choice(objs, count, 7, &state->joystick);
            return;

        default:
            sync_choice(objs, count, 7, &state->sapphire);
            return;
    }
}

int cp_startup_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    cp_startup_state *state    = &startup_state;
    config_text      *autoexec = &state->autoexec.text;

    if(state->mixer != state->was_mixer)
    {
        if(state->mixer)
            config_set_command_for(autoexec, "MIXER", "/LOAD", "MIXER /LOAD");
        else
            config_remove_command_for(autoexec, "MIXER", "/LOAD");
    }

    if(state->joystick != state->was_joystick)
    {
        if(state->joystick)
            config_set_command_for(autoexec, "JOYSTICK", "/LOAD", "JOYSTICK /LOAD");
        else
            config_remove_command_for(autoexec, "JOYSTICK", "/LOAD");
    }

    // Sapphire goes last, after what the other categories added; a line of its own as the user wrote it is kept.
    long line = config_find_command(autoexec, "SAPPHIRE");

    if(line < 0) line = config_find_command(autoexec, "MAXVIEW");

    if(!state->sapphire)
    {
        if(state->was_sapphire)
        {
            config_remove_command(autoexec, "SAPPHIRE");
            config_remove_command(autoexec, "MAXVIEW");
        }
    }
    else if(line < 0 || (size_t)line != autoexec->count - 1)
    {
        char kept[200] = "SAPPHIRE";

        if(line >= 0)
        {
            snprintf(kept, sizeof(kept), "%s", autoexec->lines[line]);
            config_text_remove(autoexec, (size_t)line, (size_t)line + 1);
        }

        config_text_append(autoexec, kept);
    }

    if(!cp_settings_text_write(&state->autoexec)) return -1;

    return 0;
}
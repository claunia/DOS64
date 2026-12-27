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
 * @file disks.c
 * @brief CPANEL's Disks category: the file system drivers of CONFIG.SYS's IFS= lines, delete protection (UNDELETE.INI
 * and UNDELETE /LOAD), MIRROR at start-up, XDF diskettes, and DR-DOS's disk security (D409, D242).
 *
 * The drivers are the .IFS files of \DOS64 but SMB.IFS, the Network category's, each checked when an IFS= line loads
 * it, listed with "[X]"/"[ ]" marks and a Check/clear button as Hardware's drivers are; the boot drive's driver,
 * which DOS64 loads before CONFIG.SYS is read, stays checked: clearing it changes nothing. Delete protection is
 * chosen for a set of drives, the Delete Sentry or the Delete Tracker, with the Sentry's days and space; UNDELETE.INI
 * can give each drive its own, which is kept until the choice here changes. MIRROR and XDF are commands of
 * AUTOEXEC.BAT, XDF offered only when the computer has a floppy controller's drive. Disk security's keys are set as
 * soon as OK is pressed, before any file is written, as CONFIGURE does it: when the action fails, no file is
 * written, as the files may count on it. Its key fields are secret, a star per character as CONFIGURE shows
 * (D431), and are wiped once OK has passed validation. LOGIN in CONFIG.SYS asks for the User Key at each start while
 * security is on.
 */

#include "disks.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_disks_state disks_state;

/** The letters of the drives @p text names, as "C: d", in @p letters: false when it names something else. */
static bool drive_letters(const char *text, char letters[27])
{
    size_t n = 0;

    letters[0] = 0;

    while(*text)
    {
        while(*text == ' ' || *text == ',' || *text == '\t') text++;

        if(!*text) break;

        if(!isalpha((unsigned char)text[0])) return false;

        char letter = (char)toupper((unsigned char)text[0]);

        text++;

        if(*text == ':') text++;

        if(*text && *text != ' ' && *text != ',' && *text != '\t') return false;

        if(!strchr(letters, letter) && n < 26)
        {
            letters[n++] = letter;
            letters[n]   = 0;
        }
    }

    return true;
}

/** @p letters as drives typed: "C: D:". */
static void drives_text(const char *letters, char *text, size_t size)
{
    size_t used = 0;

    text[0] = 0;

    for(const char *l = letters; *l && used + 4 < size; l++)
        used += (size_t)snprintf(text + used, size - used, "%s%c:", used ? " " : "", *l);
}

static void read_protection(cp_disks_state *state)
{
    const config_text *ini        = &state->undelete.original;
    char               sentry[27] = "", tracker[27] = "", value[16];

    for(char letter = 'A'; letter <= 'Z'; letter++)
    {
        char key[2] = {letter, 0};

        if(config_ini_value(ini, "sentry.drives", key, value, sizeof(value)))
            strncat(sentry, key, 1);
        else if(config_ini_value(ini, "mirror.drives", key, value, sizeof(value)))
            strncat(tracker, key, 1);
    }

    // UNDELETE /LOAD in AUTOEXEC.BAT is what turns it on at start-up.
    if(config_find_command_for(&state->autoexec.original, "UNDELETE", "/LOAD") < 0)
        state->protect = CP_DISK_PROTECT_NONE;
    else if(sentry[0])
        state->protect = CP_DISK_PROTECT_SENTRY;
    else if(tracker[0])
        state->protect = CP_DISK_PROTECT_TRACKER;

    drives_text(state->protect == CP_DISK_PROTECT_TRACKER ? tracker
                : sentry[0]                               ? sentry
                                                          : "C",
                state->drives, sizeof(state->drives));

    if(!config_ini_value(ini, "configuration", "days", state->days, sizeof(state->days))) strcpy(state->days, "7");

    if(!config_ini_value(ini, "configuration", "percentage", state->percent, sizeof(state->percent)))
        strcpy(state->percent, "20");
}

static void read_mirror(cp_disks_state *state)
{
    long line        = config_find_command(&state->autoexec.original, "MIRROR");
    char letters[27] = "";

    state->mirror = 0;

    if(line >= 0)
    {
        char        copy[200];
        const char *l = state->autoexec.original.lines[line];

        // MIRROR's own word, then its drives and its switches.
        while(*l == ' ' || *l == '\t' || *l == '@') l++;

        l += strcspn(l, " \t/");
        snprintf(copy, sizeof(copy), "%s", l);
        state->mirror = 1;

        for(char *token = strtok(copy, " \t"); token; token = strtok(NULL, " \t"))
        {
            char one[27];

            if(strlen(token) == 2 && drive_letters(token, one))
                strncat(letters, one, 1);
            else
            {
                size_t used = strlen(state->mirror_rest);

                snprintf(state->mirror_rest + used, sizeof(state->mirror_rest) - used, "%s%s", used ? " " : "", token);
            }
        }
    }

    drives_text(letters[0] ? letters : "C", state->mirror_drives, sizeof(state->mirror_drives));
}

/** Fills one field from its value; the field takes at most @p max characters, as its value holds. */
static void fill_field(sap_field *field, const char *value, int max)
{
    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%s", value);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = max;
}

void cp_disks_read_settings(cp_disks_state *state)
{
    // Each driver checked when an IFS= line loads it; the boot drive's stays checked.
    for(unsigned i = 0; i < state->fsd_count; i++)
    {
        char name[13];

        snprintf(name, sizeof(name), "%.*s", (int)strcspn(state->fsd_names[i], "."), state->fsd_names[i]);

        state->fsd_checks[i] = state->was_fsd_checks[i] = config_find_ifs(&state->config.original, name) >= 0;

        if(!dos64_stricmp(state->fsd_names[i], state->boot_fsd))
        {
            snprintf(state->fsd_labels[i], sizeof(state->fsd_labels[0]), "%s (%s)", state->fsd_names[i],
                     CP_STR(CP_STR_DISK_BOOT_SUFFIX));
            state->fsd_checks[i] = state->was_fsd_checks[i] = true;
        }
        else
            snprintf(state->fsd_labels[i], sizeof(state->fsd_labels[0]), "%s", state->fsd_names[i]);
    }

    state->fsd_selected = -1;

    read_protection(state);
    read_mirror(state);

    // The floppy controller's drives are A: and B:, and have a CMOS drive type; USB floppy drives have none.
    state->floppy = false;

    for(int drive = 1; drive <= 2; drive++)
    {
        dos64_floppy_info info;

        if(dos64_ioctl(drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&info) >= 0 && info.drive_type) state->floppy = true;
    }

    state->xdf = config_find_command(&state->autoexec.original, "XDF") >= 0;

    dos64_security_info security;

    state->secured  = dos64_security_get(&security) >= 0 && security.on;
    state->security = CP_DISK_SECURITY_KEEP;

    state->was_protect = state->protect;
    strcpy(state->was_drives, state->drives);
    strcpy(state->was_days, state->days);
    strcpy(state->was_percent, state->percent);
    state->was_mirror = state->mirror;
    strcpy(state->was_mirror_drives, state->mirror_drives);
    state->was_xdf = state->xdf;

    fill_field(&state->fields[CP_DISK_FIELD_DRIVES], state->drives, (int)sizeof(state->drives) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_DAYS], state->days, (int)sizeof(state->days) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_PERCENT], state->percent, (int)sizeof(state->percent) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_MIRROR_DRIVES], state->mirror_drives,
               (int)sizeof(state->mirror_drives) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_MASTER], "", (int)sizeof(state->master) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_NEW_MASTER], "", (int)sizeof(state->new_master) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_AGAIN_MASTER], "", (int)sizeof(state->again_master) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_NEW_USER], "", (int)sizeof(state->new_user) - 1);
    fill_field(&state->fields[CP_DISK_FIELD_AGAIN_USER], "", (int)sizeof(state->again_user) - 1);
}

bool cp_disks_open_files(cp_disks_state *state, const char *config, const char *config_backup, const char *autoexec,
                         const char *autoexec_backup, const char *undelete, const char *undelete_backup,
                         const char *directory)
{
    cp_disks_close(state);

    snprintf(state->directory, sizeof(state->directory), "%s", directory);

    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);
    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);
    bool undelete_ok = cp_settings_text_open(&state->undelete, undelete, undelete_backup);

    return config_ok && autoexec_ok && undelete_ok;
}

void cp_disks_close(cp_disks_state *state)
{
    cp_settings_text_close(&state->config);
    cp_settings_text_close(&state->autoexec);
    cp_settings_text_close(&state->undelete);
    memset(state, 0, sizeof(*state));
}

static int compare_names(const void *a, const void *b) { return dos64_stricmp((const char *)a, (const char *)b); }

/** The .IFS files of \DOS64, in the order of their names, and the boot drive's file system's driver. */
static void enumerate_fsds(cp_disks_state *state)
{
    char            pattern[300];
    dos64_find_data found;

    snprintf(pattern, sizeof(pattern), "%s\\*.IFS", state->directory);

    int64_t search = dos64_find_first(pattern, 0, &found);

    if(search >= 0)
    {
        do
        {
            // The network client is the Network category's to offer, with the network.
            if(!dos64_stricmp(found.name, "SMB.IFS")) continue;

            if(state->fsd_count < CP_DISK_FSDS && strlen(found.name) < sizeof(state->fsd_names[0]))
                snprintf(state->fsd_names[state->fsd_count++], sizeof(state->fsd_names[0]), "%s", found.name);
        } while(dos64_find_next(search, &found) >= 0);

        dos64_find_close(search);
    }

    qsort(state->fsd_names, state->fsd_count, sizeof(state->fsd_names[0]), compare_names);

    // The boot drive's file system, which its mini driver starts DOS64 from: CDs are CDFS's.
    dos64_drive_info boot;

    if(dos64_get_drive_info(toupper((unsigned char)state->directory[0]) - 'A' + 1, &boot) >= 0)
        snprintf(state->boot_fsd, sizeof(state->boot_fsd), "%s.IFS",
                 !dos64_strnicmp(boot.filesystem, "FAT", 3) ? "FAT"
                 : !dos64_stricmp(boot.filesystem, "exFAT") ? "EXFAT"
                                                            : "CDFS");
}

void cp_disks_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char directory[300], config[300], config_backup[300], autoexec[300], autoexec_backup[300], undelete[300],
        undelete_backup[300];

    snprintf(directory, sizeof(directory), "%c:\\DOS64", boot);
    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);
    snprintf(undelete, sizeof(undelete), "%s\\UNDELETE.INI", directory);
    snprintf(undelete_backup, sizeof(undelete_backup), "%s\\UNDELETE.BAK", directory);

    if(!cp_disks_open_files(&disks_state, config, config_backup, autoexec, autoexec_backup, undelete, undelete_backup,
                            directory))
        return;

    enumerate_fsds(&disks_state);
    cp_disks_read_settings(&disks_state);
}

/// The tabs.

static int build_note(sap_object *objs, int y, int note_id)
{
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 460, 22, CP_STR(note_id), 0, 0);
    return 4;
}

static int build_fsds(cp_disks_state *state, sap_object *objs, int y)
{
    size_t used = 0;

    state->fsd_list_text[0] = 0;

    for(unsigned i = 0; i < state->fsd_count; i++)
    {
        int written = snprintf(
            state->fsd_list_text + used, sizeof(state->fsd_list_text) - used, "%s%s %s", used ? "\n" : "",
            state->fsd_checks[i] ? CP_STR(CP_STR_HW_MARK_SET) : CP_STR(CP_STR_HW_MARK_CLEAR), state->fsd_labels[i]);

        if(written > 0 && (size_t)written < sizeof(state->fsd_list_text) - used) used += (size_t)written;
    }

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 220, 22, CP_STR(CP_STR_DISK_FSDS_LABEL), 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_BUTTON, 240, y + 64, CP_BUTTON_FIT(13), CP_BUTTON_H, CP_STR(CP_STR_HW_TOGGLE),
                      CP_CMD_BASE, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);

    state->fsd_list.selected = state->fsd_selected;
    state->fsd_list.top      = state->fsd_selected > 5 ? state->fsd_selected - 5 : 0;

    cpanel_set_object(&objs[5], SAP_OBJ_LIST, 0, y + 88, 440, 150, state->fsd_list_text, (uintptr_t)&state->fsd_list,
                      SAP_OBJ_FLAG_SELECTABLE);
    return 6;
}

/** A label and its field, one row of a tab: the label at @p index, the field right after it, both at @p row_y. */
static void build_row(sap_object *objs, int index, int row_y, int label_id, sap_field *field)
{
    cpanel_set_object(&objs[index], SAP_OBJ_TEXT, 0, row_y, 170, 22, CP_STR(label_id), 0, 0);
    cpanel_set_object(&objs[index + 1], SAP_OBJ_FIELD, 180, row_y, 260, 22, NULL, (uintptr_t)field,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
}

static int build_protect(cp_disks_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_DISK_PROTECT_NONE, CP_STR_DISK_PROTECT_SENTRY, CP_STR_DISK_PROTECT_TRACKER};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_DISK_PROTECT_LABEL), 0, 0);

    for(int i = 0; i < 3; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if((unsigned)i == state->protect) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    build_row(objs, 7, y + 176, CP_STR_DISK_DRIVES_LABEL, &state->fields[CP_DISK_FIELD_DRIVES]);
    build_row(objs, 9, y + 206, CP_STR_DISK_DAYS_LABEL, &state->fields[CP_DISK_FIELD_DAYS]);
    build_row(objs, 11, y + 236, CP_STR_DISK_PERCENT_LABEL, &state->fields[CP_DISK_FIELD_PERCENT]);
    return 13;
}

static int build_mirror(cp_disks_state *state, sap_object *objs, int y)
{
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_DISK_MIRROR_LABEL), 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_RADIO, 0, y + 92, 440, 22, CP_STR(CP_STR_NET_NO), 0,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_RADIO_GROUP);
    cpanel_set_object(&objs[5], SAP_OBJ_RADIO, 0, y + 118, 440, 22, CP_STR(CP_STR_DISK_MIRROR_YES), 0,
                      SAP_OBJ_FLAG_SELECTABLE);

    objs[state->mirror ? 5 : 4].state = SAP_OBJ_STATE_CHECKED;

    build_row(objs, 6, y + 150, CP_STR_DISK_DRIVES_LABEL, &state->fields[CP_DISK_FIELD_MIRROR_DRIVES]);
    return 8;
}

static int build_xdf(cp_disks_state *state, sap_object *objs, int y)
{
    if(!state->floppy) return build_note(objs, y, CP_STR_DISK_NO_FLOPPY);

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_DISK_XDF_LABEL), 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_RADIO, 0, y + 92, 440, 22, CP_STR(CP_STR_NET_NO), 0,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_RADIO_GROUP);
    cpanel_set_object(&objs[5], SAP_OBJ_RADIO, 0, y + 118, 440, 22, CP_STR(CP_STR_DISK_XDF_YES), 0,
                      SAP_OBJ_FLAG_SELECTABLE);

    objs[state->xdf ? 5 : 4].state = SAP_OBJ_STATE_CHECKED;
    return 6;
}

static int build_security(cp_disks_state *state, sap_object *objs, int y)
{
    static const int off[] = {CP_STR_DISK_SEC_OFF_LEAVE, CP_STR_DISK_SEC_OFF_ON};
    static const int on[]  = {CP_STR_DISK_SEC_ON_KEEP, CP_STR_DISK_SEC_ON_CHANGE, CP_STR_DISK_SEC_ON_OFF};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22,
                      CP_STR(state->secured ? CP_STR_DISK_SEC_ON_LABEL : CP_STR_DISK_SEC_OFF_LABEL), 0, 0);

    const int *labels = state->secured ? on : off;
    int        count  = state->secured ? 3 : 2;

    for(int i = 0; i < count; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if((unsigned)i == state->security) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 4 + count;
}

static int build_master(cp_disks_state *state, sap_object *objs, int y)
{
    // Changing the keys, or turning security off, needs the Master Key.
    if(!state->secured || state->security == CP_DISK_SECURITY_KEEP) return build_note(objs, y, CP_STR_DISK_NO_MASTER);

    build_row(objs, 3, y + 64, CP_STR_DISK_MASTER_LABEL, &state->fields[CP_DISK_FIELD_MASTER]);
    objs[4].flags |= SAP_OBJ_FLAG_SECRET;  /* The Master Key is never shown as typed (D431). */
    return 5;
}

static int build_keys(cp_disks_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_DISK_NEW_MASTER_LABEL, CP_STR_DISK_AGAIN_MASTER_LABEL,
                                 CP_STR_DISK_NEW_USER_LABEL, CP_STR_DISK_AGAIN_USER_LABEL};

    if(state->security != CP_DISK_SECURITY_ON) return build_note(objs, y, CP_STR_DISK_NO_KEYS);

    for(int i = 0; i < 4; i++)
    {
        build_row(objs, 3 + i * 2, y + 64 + i * 30, labels[i], &state->fields[CP_DISK_FIELD_NEW_MASTER + i]);
        objs[4 + i * 2].flags |= SAP_OBJ_FLAG_SECRET;  /* The keys are never shown as typed (D431). */
    }

    return 11;
}

int cp_disks_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 13 || tab < CP_DISK_TAB_FSDS || tab > CP_DISK_TAB_KEYS) return -1;

    cp_disks_state *state = &disks_state;

    static const int lines[7][3] = {
        {   CP_STR_DISK_FSDS_LINE1,    CP_STR_DISK_FSDS_LINE2,    CP_STR_DISK_FSDS_LINE3},
        {CP_STR_DISK_PROTECT_LINE1, CP_STR_DISK_PROTECT_LINE2, CP_STR_DISK_PROTECT_LINE3},
        { CP_STR_DISK_MIRROR_LINE1,  CP_STR_DISK_MIRROR_LINE2,  CP_STR_DISK_MIRROR_LINE3},
        {    CP_STR_DISK_XDF_LINE1,     CP_STR_DISK_XDF_LINE2,     CP_STR_DISK_XDF_LINE3},
        {    CP_STR_DISK_SEC_LINE1,     CP_STR_DISK_SEC_LINE2,     CP_STR_DISK_SEC_LINE3},
        { CP_STR_DISK_MASTER_LINE1,  CP_STR_DISK_MASTER_LINE2,  CP_STR_DISK_MASTER_LINE3},
        {   CP_STR_DISK_KEYS_LINE1,    CP_STR_DISK_KEYS_LINE2,    CP_STR_DISK_KEYS_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    switch(tab)
    {
        case CP_DISK_TAB_FSDS:
            return build_fsds(state, objs, y);
        case CP_DISK_TAB_PROTECT:
            return build_protect(state, objs, y);
        case CP_DISK_TAB_MIRROR:
            return build_mirror(state, objs, y);
        case CP_DISK_TAB_XDF:
            return build_xdf(state, objs, y);
        case CP_DISK_TAB_SECURITY:
            return build_security(state, objs, y);
        case CP_DISK_TAB_MASTER:
            return build_master(state, objs, y);
        default:
            return build_keys(state, objs, y);
    }
}

/** Copies a host-edited field into its value, when the tab shows the field. */
static void sync_field(const sap_object *objs, int count, const sap_field *field, char *value, size_t value_size)
{
    for(int i = 0; i < count; i++)
        if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)field)
        {
            snprintf(value, value_size, "%s", field->text);
            return;
        }
}

void cp_disks_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    cp_disks_state *state = &disks_state;

    switch(tab)
    {
        case CP_DISK_TAB_FSDS:
            for(int i = 0; i < count; i++)
                if(objs[i].kind == SAP_OBJ_LIST && objs[i].value == (uintptr_t)&state->fsd_list)
                {
                    const sap_list *list = (const sap_list *)objs[i].value;

                    if(list->selected >= 0 && (unsigned)list->selected < state->fsd_count)
                        state->fsd_selected = list->selected;

                    return;
                }

            return;

        case CP_DISK_TAB_PROTECT:
            for(int i = 4; i < count && i < 7; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                    state->protect = (unsigned)(i - 4);

            sync_field(objs, count, &state->fields[CP_DISK_FIELD_DRIVES], state->drives, sizeof(state->drives));
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_DAYS], state->days, sizeof(state->days));
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_PERCENT], state->percent, sizeof(state->percent));
            return;

        case CP_DISK_TAB_MIRROR:
            for(int i = 4; i < count && i < 6; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                    state->mirror = (unsigned)(i - 4);

            sync_field(objs, count, &state->fields[CP_DISK_FIELD_MIRROR_DRIVES], state->mirror_drives,
                       sizeof(state->mirror_drives));
            return;

        case CP_DISK_TAB_XDF:
            for(int i = 4; i < count && i < 6; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                    state->xdf = (unsigned)(i - 4);

            return;

        case CP_DISK_TAB_SECURITY:
            for(int i = 4; i < count && i < 7; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                    state->security = (unsigned)(i - 4);

            return;

        case CP_DISK_TAB_MASTER:
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_MASTER], state->master, sizeof(state->master));
            return;

        default:
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_NEW_MASTER], state->new_master,
                       sizeof(state->new_master));
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_AGAIN_MASTER], state->again_master,
                       sizeof(state->again_master));
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_NEW_USER], state->new_user, sizeof(state->new_user));
            sync_field(objs, count, &state->fields[CP_DISK_FIELD_AGAIN_USER], state->again_user,
                       sizeof(state->again_user));
            return;
    }
}

void cp_disks_command(sap_handle *h, const cpanel_category *cat, int tab, int command)
{
    (void)h;
    (void)cat;

    cp_disks_state *state = &disks_state;

    if(command == CP_CMD_BASE && tab == CP_DISK_TAB_FSDS && state->fsd_selected >= 0 &&
       (unsigned)state->fsd_selected < state->fsd_count)
        state->fsd_checks[state->fsd_selected] = !state->fsd_checks[state->fsd_selected];
}

/// Writing.

static int fail(sap_handle *h, cp_disks_state *state)
{
    sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
    state->alert[0] = 0;
    return 1;
}

static bool valid_drives(cp_disks_state *state, const char *value)
{
    char letters[27];

    if(drive_letters(value, letters) && letters[0]) return true;

    snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_DRIVES_INVALID));
    return false;
}

static bool valid_days(cp_disks_state *state, const char *value)
{
    char *end;
    long  days = strtol(value, &end, 10);

    if(*value && !*end && days >= 0 && days <= 999) return true;

    snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_DAYS_INVALID));
    return false;
}

static bool valid_percent(cp_disks_state *state, const char *value)
{
    char *end;
    long  percent = strtol(value, &end, 10);

    if(*value && !*end && percent >= 1 && percent <= 100) return true;

    snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_PERCENT_INVALID));
    return false;
}

/** Whether @p key is one: 1 to 12 letters, digits, apostrophes, underscores or hyphens. */
static bool valid_key(const char *key)
{
    size_t length = strlen(key);

    if(!length || length > 12) return false;

    for(const char *k = key; *k; k++)
        if(!isalnum((unsigned char)*k) && *k != '\'' && *k != '_' && *k != '-') return false;

    return true;
}

static bool valid_keys(cp_disks_state *state)
{
    if(!valid_key(state->new_master) || !valid_key(state->new_user))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_KEY_INVALID));
    else if(dos64_stricmp(state->new_master, state->again_master))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_MASTER_AGAIN));
    else if(dos64_stricmp(state->new_user, state->again_user))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_USER_AGAIN));
    else if(!dos64_stricmp(state->new_master, state->new_user))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_USER_MASTER));
    else
        return true;

    return false;
}

/** The keys wiped once OK has passed validation: they are not kept on screen. */
static void wipe_keys(cp_disks_state *state)
{
    memset(state->master, 0, sizeof(state->master));
    memset(state->new_master, 0, sizeof(state->new_master));
    memset(state->again_master, 0, sizeof(state->again_master));
    memset(state->new_user, 0, sizeof(state->new_user));
    memset(state->again_user, 0, sizeof(state->again_user));

    for(int i = CP_DISK_FIELD_MASTER; i < CP_DISK_FIELDS; i++) fill_field(&state->fields[i], "", 15);
}

/** The IFS= lines of each driver whose check changed: a line added, or every line taken out. */
static void apply_fsds(cp_disks_state *state)
{
    for(unsigned i = 0; i < state->fsd_count; i++)
    {
        char name[13], line[300];

        if(state->fsd_checks[i] == state->was_fsd_checks[i]) continue;

        // The boot drive's driver is loaded with or without its line, whose parameters stay.
        if(!state->fsd_checks[i] && !dos64_stricmp(state->fsd_names[i], state->boot_fsd)) continue;

        snprintf(name, sizeof(name), "%.*s", (int)strcspn(state->fsd_names[i], "."), state->fsd_names[i]);

        if(!state->fsd_checks[i])
        {
            config_remove_ifs(&state->config.text, name);
            continue;
        }

        snprintf(line, sizeof(line), "IFS=%s\\%s", state->directory, state->fsd_names[i]);

        // UDF.IFS goes before CDFS.IFS, so that it takes the discs with both file systems (D396).
        if(!dos64_stricmp(name, "UDF"))
            config_set_ifs_before(&state->config.text, name, line, "CDFS");
        else
            config_set_ifs(&state->config.text, name, line);
    }
}

/** Sets @p key of @p section to @p value: every line that set it goes first, so none are duplicated. */
static bool put_ini(cp_disks_state *state, const char *section, const char *key, const char *value)
{
    config_ini_remove(&state->undelete.text, section, key);

    return config_ini_set(&state->undelete.text, section, key, value);
}

static void apply_protection(cp_disks_state *state)
{
    if(state->protect == state->was_protect && !dos64_stricmp(state->drives, state->was_drives) &&
       !strcmp(state->days, state->was_days) && !strcmp(state->percent, state->was_percent))
        return;

    char letters[27];

    drive_letters(state->drives, letters);

    if(state->protect != state->was_protect || dos64_stricmp(state->drives, state->was_drives))
        for(char letter = 'A'; letter <= 'Z'; letter++)
        {
            char key[2] = {letter, 0}, entries[16] = "";
            bool chosen = state->protect != CP_DISK_PROTECT_NONE && strchr(letters, letter);

            // The Tracker's entries of a drive it had already are kept.
            config_ini_value(&state->undelete.original, "mirror.drives", key, entries, sizeof(entries));
            config_ini_remove(&state->undelete.text, "sentry.drives", key);
            config_ini_remove(&state->undelete.text, "mirror.drives", key);

            if(chosen)
                config_ini_set(&state->undelete.text,
                               state->protect == CP_DISK_PROTECT_SENTRY ? "sentry.drives" : "mirror.drives", key,
                               state->protect == CP_DISK_PROTECT_TRACKER ? entries : "");
        }

    if(strcmp(state->days, state->was_days)) put_ini(state, "configuration", "days", state->days);

    if(strcmp(state->percent, state->was_percent)) put_ini(state, "configuration", "percentage", state->percent);

    if(state->protect == CP_DISK_PROTECT_NONE)
        config_remove_command_for(&state->autoexec.text, "UNDELETE", "/LOAD");
    else
        config_set_command_for(&state->autoexec.text, "UNDELETE", "/LOAD", "UNDELETE /LOAD");
}

int cp_disks_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_disks_state *state = &disks_state;

    state->alert[0] = 0;

    // Only what is written is validated: an unchanged setting is not re-checked.
    if((state->protect != state->was_protect || dos64_stricmp(state->drives, state->was_drives)) &&
       !valid_drives(state, state->drives))
        return fail(h, state);

    if(strcmp(state->days, state->was_days) && !valid_days(state, state->days)) return fail(h, state);

    if(strcmp(state->percent, state->was_percent) && !valid_percent(state, state->percent)) return fail(h, state);

    if((state->mirror != state->was_mirror || dos64_stricmp(state->mirror_drives, state->was_mirror_drives)) &&
       state->mirror && !valid_drives(state, state->mirror_drives))
        return fail(h, state);

    if(state->security == CP_DISK_SECURITY_ON && !valid_keys(state)) return fail(h, state);

    if(state->secured && state->security != CP_DISK_SECURITY_KEEP &&
       dos64_security_key(state->master) != DOS64_SECURITY_MASTER)
    {
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_DISK_MASTER_WRONG));
        return fail(h, state);
    }

    // The security action first: when it fails, no file is written, as the files may count on it. The keys are
    // set as soon as OK is pressed, and wiped once validation has passed.
    if(state->security != CP_DISK_SECURITY_KEEP)
    {
        int64_t r = dos64_security_set(state->secured ? state->master : NULL,
                                       state->security == CP_DISK_SECURITY_ON ? state->new_master : NULL,
                                       state->security == CP_DISK_SECURITY_ON ? state->new_user : NULL);

        if(r < 0)
        {
            snprintf(state->alert, sizeof(state->alert), "%s",
                     CP_STR(r == DOS64_E_NOT_SUPPORTED      ? CP_STR_DISK_SEC_NOT_SUPPORTED
                            : r == DOS64_E_INVALID_PASSWORD ? CP_STR_DISK_SEC_WRONG_MASTER
                            : r == DOS64_E_INVALID_NAME     ? CP_STR_DISK_SEC_BAD_KEY
                                                            : CP_STR_DISK_SEC_WRITE_FAILED));
            wipe_keys(state);
            return fail(h, state);
        }

        sap_dialog_alert(h, SAP_ICON_NOTE,
                         CP_STR(state->security == CP_DISK_SECURITY_OFF ? CP_STR_DISK_SEC_OFF_DONE
                                : state->secured                        ? CP_STR_DISK_SEC_KEYS_DONE
                                                                        : CP_STR_DISK_SEC_ON_DONE),
                         CP_STR(CP_STR_BTN_OK), 0);
    }

    wipe_keys(state);

    apply_fsds(state);
    apply_protection(state);

    // LOGIN asks for a key at each start while security is on.
    if(state->security == CP_DISK_SECURITY_ON && config_find_install(&state->config.original, "LOGIN") < 0)
    {
        char line[600];

        snprintf(line, sizeof(line), "INSTALL=%s\\LOGIN.EXE %s", state->directory, state->directory);
        config_set_install(&state->config.text, "LOGIN", line);
    }
    else if(state->security == CP_DISK_SECURITY_OFF)
        config_remove_install(&state->config.text, "LOGIN");

    if(state->mirror != state->was_mirror || dos64_stricmp(state->mirror_drives, state->was_mirror_drives))
    {
        if(!state->mirror)
            config_remove_command(&state->autoexec.text, "MIRROR");
        else
        {
            char letters[27], line[200];

            drive_letters(state->mirror_drives, letters);
            drives_text(letters, line + 7, sizeof(line) - 7);
            memcpy(line, "MIRROR ", 7);

            if(state->mirror_rest[0])
                snprintf(line + strlen(line), sizeof(line) - strlen(line), " %s", state->mirror_rest);

            config_set_command(&state->autoexec.text, "MIRROR", line);
        }
    }

    if(state->xdf != state->was_xdf)
    {
        if(state->xdf)
            config_set_command(&state->autoexec.text, "XDF", "XDF");
        else
            config_remove_command(&state->autoexec.text, "XDF");
    }

    if(!cp_settings_text_write(&state->config)) return -1;
    if(!cp_settings_text_write(&state->autoexec)) return -1;
    if(!cp_settings_text_write(&state->undelete)) return -1;

    return 0;
}
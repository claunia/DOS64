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
 * @file loader.c
 * @brief CPANEL's Loader category: LOADER.INI's log=, logo=, runtime=, edid= and usb-storage.quirks= (D409).
 *
 * LOADER.INI lives on the EFI system partition, so it is read and written through efiboot, as Display's resolution
 * does; the graphics mode itself is Display's Resolution tab, not duplicated here. The values and the writes are
 * CONFIGURE's: a setting at its default has no line, and a written key replaces every line that set it, so no
 * duplicates are left. The tabs keep their state in memory until OK; Cancel changes no file. OK validates the
 * picture and the quirks before writing anything, and keeps the old file as LOADER.BAK.
 */

#include "loader.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <efiboot/efiboot.h>
#include <usb/storage_quirks.h>

cp_loader_state loader_state;

static const char *const log_values[] = {"serial", "screen", "both", "none"};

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

static void read_settings(cp_loader_state *state)
{
    char value[32];

    if(config_ini_value(&state->original, NULL, "log", value, sizeof(value)))
        for(unsigned i = 0; i < 4; i++)
            if(!stricmp_local(value, log_values[i])) state->log = i;

    state->runtime =
        config_ini_value(&state->original, NULL, "runtime", value, sizeof(value)) && !stricmp_local(value, "off");
    state->edid =
        config_ini_value(&state->original, NULL, "edid", value, sizeof(value)) && !stricmp_local(value, "dump");

    // logo= is a file on C:, the drive DOS64 starts from, or off; without it, C:\LOGO.SYS.
    char picture[128];

    snprintf(state->picture, sizeof(state->picture), "C:\\LOGO.SYS");

    if(config_ini_value(&state->original, NULL, "logo", picture, sizeof(picture)))
    {
        const char *path = picture[0] && picture[1] == ':' ? picture + 2 : picture;

        if(!stricmp_local(picture, "off"))
            state->logo = CP_LOADER_LOGO_NONE;
        else if(stricmp_local(path, "\\LOGO.SYS"))
        {
            state->logo = CP_LOADER_LOGO_OTHER;
            snprintf(state->picture, sizeof(state->picture), "C:%s", path);
        }
    }

    config_ini_value(&state->original, NULL, "usb-storage.quirks", state->quirks, sizeof(state->quirks));

    state->was_log     = state->log;
    state->was_runtime = state->runtime;
    state->was_edid    = state->edid;
    state->was_logo    = state->logo;
    snprintf(state->was_picture, sizeof(state->was_picture), "%s", state->picture);
    snprintf(state->was_quirks, sizeof(state->was_quirks), "%s", state->quirks);
}

/** Fills one field from its working value, keeping what does not fit for an unedited OK. */
static void fill_field(sap_field *field, char *shown, size_t shown_size, const char *value)
{
    snprintf(shown, shown_size, "%.79s", value);

    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%s", shown);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = 79;
}

bool cp_loader_open_data(cp_loader_state *state, const void *data, size_t size, char boot)
{
    cp_loader_close(state);

    state->boot = boot;

    if(data && size)
    {
        state->data = malloc(size);

        if(!state->data) return false;

        memcpy(state->data, data, size);
        state->size   = size;
        state->exists = true;
    }

    const char *bytes = data ? (const char *)data : "";

    if(!config_text_read(&state->original, bytes, data ? size : 0) || !config_text_copy(&state->text, &state->original))
        return false;

    read_settings(state);
    fill_field(&state->picture_field, state->picture_shown, sizeof(state->picture_shown), state->picture);
    fill_field(&state->quirks_field, state->quirks_shown, sizeof(state->quirks_shown), state->quirks);
    return true;
}

void cp_loader_close(cp_loader_state *state)
{
    free(state->data);
    config_text_free(&state->original);
    config_text_free(&state->text);
    memset(state, 0, sizeof(*state));
}

void cp_loader_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    size_t   size = 0;
    uint8_t *data = efiboot_read_file(CP_LOADER_INI, &size);

    cp_loader_open_data(&loader_state, data, data ? size : 0, boot);
    free(data);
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

static int build_field(sap_object *objs, int y, int label_id, sap_field *field)
{
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 110, 22, CP_STR(label_id), 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_FIELD, 120, y + 64, 340, 22, NULL, (uintptr_t)field,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    return 5;
}

int cp_loader_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 8 || tab < CP_LOADER_TAB_LOG || tab > CP_LOADER_TAB_QUIRKS) return -1;

    static const int lines[6][3] = {
        {    CP_STR_LOADER_LOG_LINE1,     CP_STR_LOADER_LOG_LINE2,     CP_STR_LOADER_LOG_LINE3},
        {   CP_STR_LOADER_LOGO_LINE1,    CP_STR_LOADER_LOGO_LINE2,    CP_STR_LOADER_LOGO_LINE3},
        {CP_STR_LOADER_PICTURE_LINE1, CP_STR_LOADER_PICTURE_LINE2, CP_STR_LOADER_PICTURE_LINE3},
        {CP_STR_LOADER_RUNTIME_LINE1, CP_STR_LOADER_RUNTIME_LINE2, CP_STR_LOADER_RUNTIME_LINE3},
        {   CP_STR_LOADER_EDID_LINE1,    CP_STR_LOADER_EDID_LINE2,    CP_STR_LOADER_EDID_LINE3},
        { CP_STR_LOADER_QUIRKS_LINE1,  CP_STR_LOADER_QUIRKS_LINE2,  CP_STR_LOADER_QUIRKS_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    switch(tab)
    {
        case CP_LOADER_TAB_LOG:
        {
            static const int labels[] = {CP_STR_LOADER_LOG_SERIAL, CP_STR_LOADER_LOG_SCREEN, CP_STR_LOADER_LOG_BOTH,
                                         CP_STR_LOADER_LOG_NONE};

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_LOADER_LOG_LABEL), 0, 0);
            return build_radios(objs, y, labels, 4, (int)loader_state.log);
        }

        case CP_LOADER_TAB_LOGO:
        {
            static const int labels[] = {CP_STR_LOADER_LOGO_DOS64, CP_STR_LOADER_LOGO_NONE, CP_STR_LOADER_LOGO_OTHER};

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_LOADER_LOGO_LABEL), 0, 0);
            return build_radios(objs, y, labels, 3, (int)loader_state.logo);
        }

        case CP_LOADER_TAB_PICTURE:
            return build_field(objs, y, CP_STR_LOADER_PICTURE_LABEL, &loader_state.picture_field);

        case CP_LOADER_TAB_RUNTIME:
        {
            static const int labels[] = {CP_STR_LOADER_RUNTIME_ON, CP_STR_LOADER_RUNTIME_OFF};

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_LOADER_RUNTIME_LABEL), 0, 0);
            return build_radios(objs, y, labels, 2, (int)loader_state.runtime);
        }

        case CP_LOADER_TAB_EDID:
        {
            static const int labels[] = {CP_STR_LOADER_EDID_NO, CP_STR_LOADER_EDID_YES};

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_LOADER_EDID_LABEL), 0, 0);
            return build_radios(objs, y, labels, 2, (int)loader_state.edid);
        }

        default:
            return build_field(objs, y, CP_STR_LOADER_QUIRKS_LABEL, &loader_state.quirks_field);
    }
}

/** Copies a host-edited field into its shown text and working value. */
static void sync_field(const sap_object *objs, int count, sap_field *field, char *shown, size_t shown_size, char *value,
                       size_t value_size)
{
    for(int i = 0; i < count; i++)
        if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)field)
        {
            const sap_field *edited = (const sap_field *)objs[i].value;

            if(strcmp(edited->text, shown))
            {
                snprintf(shown, shown_size, "%s", edited->text);
                snprintf(value, value_size, "%s", edited->text);
            }

            return;
        }
}

void cp_loader_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    if(tab == CP_LOADER_TAB_PICTURE)
    {
        sync_field(objs, count, &loader_state.picture_field, loader_state.picture_shown,
                   sizeof(loader_state.picture_shown), loader_state.picture, sizeof(loader_state.picture));
        return;
    }

    if(tab == CP_LOADER_TAB_QUIRKS)
    {
        sync_field(objs, count, &loader_state.quirks_field, loader_state.quirks_shown,
                   sizeof(loader_state.quirks_shown), loader_state.quirks, sizeof(loader_state.quirks));
        return;
    }

    for(int i = 4; i < count; i++)
        if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
        {
            if(tab == CP_LOADER_TAB_LOG) loader_state.log = (unsigned)(i - 4);
            if(tab == CP_LOADER_TAB_LOGO) loader_state.logo = (unsigned)(i - 4);
            if(tab == CP_LOADER_TAB_RUNTIME) loader_state.runtime = (unsigned)(i - 4);
            if(tab == CP_LOADER_TAB_EDID) loader_state.edid = (unsigned)(i - 4);
        }
}

/** A picture on C:, the drive DOS64 starts from, which is there; the reason is left in @p state's alert. */
static bool valid_picture(cp_loader_state *state)
{
    const char *value = state->picture;
    const char *path  = value[0] && value[1] == ':' ? value + 2 : value;

    if((value[1] == ':' && (value[0] | 0x20) != 'c') || path[0] != '\\')
    {
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_LOADER_PICTURE_INVALID));
        return false;
    }

    // C: is the drive DOS64 started from, whichever letter it has now.
    char here[160];

    snprintf(here, sizeof(here), "%c:%s", state->boot, path);

    if(dos64_get_attributes(here) < 0)
    {
        snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_LOADER_PICTURE_MISSING), here);
        return false;
    }

    return true;
}

/** The quirks the kernel would accept; the parser's reason is left in @p state's alert, as a sentence. */
static bool valid_quirks(cp_loader_state *state)
{
    usb_quirk_user entries[USB_QUIRK_USER_MAX];
    char           error[72];

    usb_quirk_parse(state->quirks, entries, USB_QUIRK_USER_MAX, error, sizeof(error));

    if(!error[0]) return true;

    error[0] = (char)(error[0] >= 'a' && error[0] <= 'z' ? error[0] - 'a' + 'A' : error[0]);
    snprintf(state->alert, sizeof(state->alert), "%s", error);
    return false;
}

/** Sets @p key to @p value, or takes its lines out for NULL: every line that set it goes, so none are duplicated. */
static bool put(cp_loader_state *state, const char *key, const char *value)
{
    config_ini_remove(&state->text, NULL, key);

    return !value || config_ini_set(&state->text, NULL, key, value);
}

int cp_loader_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_loader_state *state   = &loader_state;
    bool             changed = false;

    state->alert[0] = 0;

    // Only what is written is validated: an unedited picture or quirks line is not re-checked.
    if(state->logo == CP_LOADER_LOGO_OTHER &&
       (state->logo != state->was_logo || stricmp_local(state->picture, state->was_picture)) && !valid_picture(state))
    {
        sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
        state->alert[0] = 0;
        return 1;
    }

    if(strcmp(state->quirks, state->was_quirks) && !valid_quirks(state))
    {
        sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
        state->alert[0] = 0;
        return 1;
    }

    if(state->log != state->was_log)
    {
        if(!put(state, "log", state->log == CP_LOADER_LOG_SERIAL ? NULL : log_values[state->log])) return -1;
        changed = true;
    }

    if(state->runtime != state->was_runtime)
    {
        if(!put(state, "runtime", state->runtime ? "off" : NULL)) return -1;
        changed = true;
    }

    if(state->edid != state->was_edid)
    {
        if(!put(state, "edid", state->edid ? "dump" : NULL)) return -1;
        changed = true;
    }

    if(state->logo != state->was_logo ||
       (state->logo == CP_LOADER_LOGO_OTHER && stricmp_local(state->picture, state->was_picture)))
    {
        char picture[sizeof(state->picture) + 2];

        // Always on C:, the only drive the loader knows; DOS64's own, C:\LOGO.SYS, is the default, needing no line.
        snprintf(picture, sizeof(picture), "C:%s", state->picture[1] == ':' ? state->picture + 2 : state->picture);

        bool other = state->logo == CP_LOADER_LOGO_OTHER && stricmp_local(picture, "C:\\LOGO.SYS");

        if(!put(state, "logo", state->logo == CP_LOADER_LOGO_NONE ? "off" : other ? picture : NULL)) return -1;
        changed = true;
    }

    if(strcmp(state->quirks, state->was_quirks))
    {
        if(!put(state, "usb-storage.quirks", state->quirks[0] ? state->quirks : NULL)) return -1;
        changed = true;
    }

    if(!changed) return 0;

    size_t new_size = 0;
    char  *new_data = config_text_write(&state->text, &new_size);
    bool   ok       = new_data != NULL;

    // The old file becomes LOADER.BAK beside the new one, as Display's resolution does.
    if(ok && state->exists) ok = efiboot_write_file(CP_LOADER_BAK, state->data, state->size);
    if(ok) ok = efiboot_write_file(CP_LOADER_INI, (const uint8_t *)new_data, new_size);

    free(new_data);

    if(!ok)
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_LOADER_SAVE_FAILED), CP_STR(CP_STR_BTN_OK), 0);
        return 1;
    }

    return 0;
}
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
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file password.c
 * @brief MAXVIEW's passwords: the Password, Global password and Password Protected dialogs, and the passwords given.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <sapphire/control.h>

#include "fs.h"
#include "password.h"

#define PATH_BYTES 1024
#define GIVEN_MAX  64
#define CHARS      8  ///< A password's characters that count.

static ui *screen_ui;

/** The passwords given while MAXVIEW runs: each item's, by its path. */
static struct
{
    char path[PATH_BYTES];
    char password[CHARS + 1];
} given[GIVEN_MAX];

static int given_count;

void pw_init(ui *u) { screen_ui = u; }

static int find_given(const char *path, size_t length)
{
    for(int i = 0; i < given_count; i++)
        if(strlen(given[i].path) == length && !dos64_strnicmp(given[i].path, path, length)) return i;

    return -1;
}

static void remember(const char *path, const char *password)
{
    int at = find_given(path, strlen(path));

    if(at < 0 && given_count < GIVEN_MAX) at = given_count++;
    if(at < 0) at = 0;

    snprintf(given[at].path, sizeof(given[at].path), "%s", path);
    snprintf(given[at].password, sizeof(given[at].password), "%.*s", CHARS, password);
}

static void forget(const char *path)
{
    int at = find_given(path, strlen(path));

    if(at < 0) return;

    given[at] = given[--given_count];
}

const char *pw_apply(const char *path)
{
    static char buffers[4][PATH_BYTES + 128];
    static int  next;

    if(!given_count) return path;

    char  *out    = buffers[next];
    size_t length = 0;

    next = (next + 1) % 4;

    for(size_t i = 0;; i++)
    {
        char c = path[i];

        // After each name: its password, when one was given for the path up to it.
        if((c == '\\' || !c) && i && path[i - 1] != '\\' && path[i - 1] != ':')
        {
            int at = find_given(path, i);

            if(at >= 0)
                length += (size_t)snprintf(out + length, sizeof(buffers[0]) - length, ";%s", given[at].password);
        }

        if(length + 1 >= sizeof(buffers[0])) return path;

        out[length++] = c;

        if(!c) break;
    }

    return out;
}

/** The Password Protected File or Folder dialog; false for Cancel. */
static bool ask(const char *path, bool folder, bool wrong, char *out)
{
    ui_field   field;
    char       shown[ITEM_NAME];
    ui_control c[] = {
        {UI_GROUP, 16, 8, 232, 72, shown},
        {UI_TEXT, 72, 26, 0, 16, wrong ? "Wrong Password" : ""},
        {UI_FIELD, 48, 48, 0, 20, "&Password:", 0, 0, 0, &field},
        {UI_BUTTON, 0, 0, 0, 0, "&Cancel"},
        {UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT},
    };
    ui_dialog d = {folder ? "Password Protected Folder" : "Password Protected File",
                   264,
                   88,
                   c,
                   5,
                   folder ? "This folder has a password. Type it to\nopen the folder, or to work on it."
                          : "This file has a password. Type it to\nwork on the file."};

    // The name as the window shows it, by its alias where the code page does not spell it.
    fs_shown_name(path, shown, sizeof(shown));
    ui_field_set(&field, "", CHARS);

    if(!screen_ui || ui_dialog_run(screen_ui, &d) != 4) return false;

    snprintf(out, CHARS + 1, "%s", field.text);
    return true;
}

int64_t pw_run(const char *path, bool folder, int64_t (*op)(void *context, const char *path), void *context)
{
    int64_t result = op(context, pw_apply(path));
    bool    wrong  = false;
    char    typed[CHARS + 1];

    while(result == -DOS64_E_INVALID_PASSWORD)
    {
        if(!ask(path, folder, wrong, typed)) return result;

        remember(path, typed);

        if((result = op(context, pw_apply(path))) == -DOS64_E_INVALID_PASSWORD)
        {
            forget(path);
            wrong = true;
        }
    }

    return result;
}

static int64_t list_folder(void *context, const char *path)
{
    (void)context;

    char            pattern[PATH_BYTES + 128];
    dos64_find_data data;
    size_t          n = strlen(path);

    snprintf(pattern, sizeof(pattern), "%s%s*", path, n && path[n - 1] == '\\' ? "" : "\\");

    int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &data);

    if(search >= 0) dos64_find_close(search);

    return search == -DOS64_E_NO_MORE_FILES || search == -DOS64_E_FILE_NOT_FOUND ? 0 : search;
}

bool pw_folder(const char *path) { return pw_run(path, true, list_folder, NULL) >= 0; }

/** Whether a password can be written after a name: no blanks, and none of the characters that end a name. */
static bool valid(const char *password)
{
    for(const char *p = password; *p; p++)
        if((unsigned char)*p <= ' ' || strchr(";.,\\/:*?\"<>|+=[]", *p)) return false;

    return true;
}

typedef struct
{
    const char *password;  ///< NULL to remove it.
    unsigned    level;
} assignment;

static int64_t set_password(void *context, const char *path)
{
    const assignment *a = context;

    return dos64_password_set(path, a->password, a->password ? a->level : 0);
}

void pw_assign(const char *path, bool folder)
{
    char       name[PATH_BYTES + 16];
    ui_field   field;
    int64_t    rights = dos64_password_get(pw_apply(path));
    int        level  = rights == DOS64_PASSWORD_READ ? 2 : rights == DOS64_PASSWORD_WRITE ? 1 : 0;
    ui_control file[] = {
        {UI_TEXT, 24, 8, 0, 16, name},
        {UI_FIELD, 24, 30, 0, 20, "&Password:", 0, 0, 0, &field},
        {UI_GROUP, 24, 60, 224, 86, "Protection:"},
        {UI_RADIO, 40, 80, 160, 16, "&Delete", level == 0, 0, 1},
        {UI_RADIO, 40, 102, 160, 16, "Delete/&Write", level == 1, 0, 1},
        {UI_RADIO, 40, 124, 180, 16, "Delete/Write/R&ead", level == 2, 0, 1},
        {UI_BUTTON, 0, 0, 0, 0, "&Remove"},
        {UI_BUTTON, 0, 0, 0, 0, "&Cancel"},
        {UI_BUTTON, 0, 0, 0, 0, "&Assign", 0, UI_DEFAULT},
    };
    ui_control folder_c[] = {
        {UI_TEXT, 24, 8, 0, 16, name},
        {UI_FIELD, 24, 30, 0, 20, "&Password:", 0, 0, 0, &field},
        {UI_BUTTON, 0, 0, 0, 0, "&Remove"},
        {UI_BUTTON, 0, 0, 0, 0, "&Cancel"},
        {UI_BUTTON, 0, 0, 0, 0, "&Assign", 0, UI_DEFAULT},
    };
    ui_dialog d =
        folder ? (ui_dialog){"Assign / Remove Folder Password",
                             300,
                             56,
                             folder_c,
                             5,
                             "Type a password and choose Assign to\nprotect the folder: no one can open it,\n"
                             "or anything in it, without the password.\nRemove takes its password away."}
               : (ui_dialog){"Assign / Remove File Password",
                             300,
                             154,
                             file,
                             9,
                             "Type a password, choose what it protects,\nand choose Assign: Delete keeps the file\n"
                             "from being deleted or renamed, Write also\nfrom being changed, Read from being\n"
                             "read at all. Remove takes it away."};

    char shown[ITEM_NAME];

    fs_shown_name(path, shown, sizeof(shown));
    snprintf(name, sizeof(name), "%s %.40s", folder ? "Folder:" : "Name:", shown);
    ui_field_set(&field, "", CHARS);

    int chosen = ui_dialog_run(screen_ui, &d);
    int remove = folder ? 2 : 6, apply = folder ? 4 : 8;

    if(chosen != remove && chosen != apply) return;

    assignment a = {NULL, DOS64_PASSWORD_READ};

    if(chosen == apply)
    {
        if(!field.length || !valid(field.text))
        {
            sap_dialog_alert(screen_ui->g->h, SAP_ICON_STOP,
                     "Type a password of letters, digits\nand signs, without blanks or any of\n; . , \\ / : * ? \" < > "
                     "| + = [ ]",
                     "&OK", 0);
            return;
        }

        a.password = field.text;
        a.level    = folder || file[5].value ? DOS64_PASSWORD_READ
                     : file[4].value         ? DOS64_PASSWORD_WRITE
                                             : DOS64_PASSWORD_DELETE;
    }

    // A password the item has is asked for, in the Password Protected dialog.
    int64_t result = pw_run(path, folder, set_password, &a);

    if(result < 0)
    {
        if(result != -DOS64_E_INVALID_PASSWORD)
            sap_dialog_alert(screen_ui->g->h, SAP_ICON_STOP, "The password cannot be changed here:\nthe disk may not take passwords.",
                     "&OK", 0);
        return;
    }

    // The new one is the one given from now on.
    if(a.password)
        remember(path, a.password);
    else
        forget(path);
}

void pw_global(void)
{
    ui_field   field;
    ui_control c[] = {
        {UI_FIELD, 48, 16, 0, 20, "&Password:", 0, 0, 0, &field},
        {UI_BUTTON, 0, 0, 0, 0, "&Remove"},
        {UI_BUTTON, 0, 0, 0, 0, "&Cancel"},
        {UI_BUTTON, 0, 0, 0, 0, "&Assign", 0, UI_DEFAULT},
    };
    ui_dialog d = {"Assign / Remove Global Password",
                   280,
                   52,
                   c,
                   4,
                   "The global password is tried for every\nfolder and file that has a password,\n"
                   "until it is removed or DOS64 starts again."};

    ui_field_set(&field, "", CHARS);

    int chosen = ui_dialog_run(screen_ui, &d);

    if(chosen == 1) dos64_password_global(NULL);

    if(chosen == 3 && field.length) dos64_password_global(field.text);
}
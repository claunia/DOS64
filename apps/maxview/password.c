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

/** Links @p obj into its parent's child list, after @p prev (NULL for first). */
static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev)
        prev->next = obj;
    else
        parent->child = obj;

    parent->last = obj;
}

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
    static sap_object root, frame, msg_text, field_obj, btn_cancel, btn_ok;
    static sap_field  field;
    char              shown[ITEM_NAME];

    /* The name as the window shows it, by its alias where the code page does not spell it. */
    fs_shown_name(path, shown, sizeof(shown));

    memset(&field, 0, sizeof(field));
    field.max = CHARS;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = folder ? "Password Protected Folder" : "Password Protected File";
    root.w    = 264;
    root.h    = 88;

    sap_object *prev = NULL;

    memset(&frame, 0, sizeof(frame));
    frame.kind = SAP_OBJ_FRAME;
    frame.x = 16; frame.y = 8; frame.w = 232; frame.h = 72;
    frame.text = shown;
    link_child(&root, &frame, prev); prev = &frame;

    memset(&msg_text, 0, sizeof(msg_text));
    msg_text.kind = SAP_OBJ_TEXT;
    msg_text.x = 72; msg_text.y = 26; msg_text.h = 16;
    msg_text.text = wrong ? "Wrong Password" : "";
    link_child(&root, &msg_text, prev); prev = &msg_text;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 48; field_obj.y = 48; field_obj.w = 180; field_obj.h = 20;
    field_obj.text  = "&Password:";
    field_obj.value = (uintptr_t)&field;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 264 - 70 - 80 - 8; btn_cancel.y = 88 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 70; btn_ok.h = 20;
    btn_ok.x = 264 - 70 - 8; btn_ok.y = 88 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(!screen_ui || sap_dialog_run(screen_ui->g->h, &root) != 1) return false;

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
    static sap_object root, name_text, field_obj, frame_prot;
    static sap_object rad_delete, rad_write, rad_read;
    static sap_object btn_remove, btn_cancel, btn_assign;
    static sap_field  field;
    char              name[PATH_BYTES + 16];
    int64_t           rights = dos64_password_get(pw_apply(path));
    int               level  = rights == DOS64_PASSWORD_READ ? 2 : rights == DOS64_PASSWORD_WRITE ? 1 : 0;

    char shown[ITEM_NAME];

    fs_shown_name(path, shown, sizeof(shown));
    snprintf(name, sizeof(name), "%s %.40s", folder ? "Folder:" : "Name:", shown);

    memset(&field, 0, sizeof(field));
    field.max = CHARS;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = folder ? "Assign / Remove Folder Password" : "Assign / Remove File Password";
    root.w    = 300;
    root.h    = folder ? 56 : 154;

    sap_object *prev = NULL;

    memset(&name_text, 0, sizeof(name_text));
    name_text.kind = SAP_OBJ_TEXT;
    name_text.x = 24; name_text.y = 8; name_text.h = 16;
    name_text.text = name;
    link_child(&root, &name_text, prev); prev = &name_text;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 24; field_obj.y = 30; field_obj.w = 240; field_obj.h = 20;
    field_obj.text  = "&Password:";
    field_obj.value = (uintptr_t)&field;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    if(!folder)
    {
        memset(&frame_prot, 0, sizeof(frame_prot));
        frame_prot.kind = SAP_OBJ_FRAME;
        frame_prot.x = 24; frame_prot.y = 60; frame_prot.w = 224; frame_prot.h = 86;
        frame_prot.text = "Protection:";
        link_child(&root, &frame_prot, prev); prev = &frame_prot;

        static struct { sap_object *obj; const char *label; int y; int lvl; } radios[] = {
            {&rad_delete, "&Delete",             80,  0},
            {&rad_write,  "Delete/&Write",       102, 1},
            {&rad_read,   "Delete/Write/R&ead",  124, 2},
        };

        for(int i = 0; i < 3; i++)
        {
            memset(radios[i].obj, 0, sizeof(*radios[i].obj));
            radios[i].obj->kind  = SAP_OBJ_RADIO;
            radios[i].obj->flags = SAP_OBJ_FLAG_SELECTABLE;
            if(i == 0) radios[i].obj->flags |= SAP_OBJ_FLAG_RADIO_GROUP;
            radios[i].obj->x = 40; radios[i].obj->y = radios[i].y;
            radios[i].obj->w = 180; radios[i].obj->h = 16;
            radios[i].obj->text = radios[i].label;
            if(level == radios[i].lvl) radios[i].obj->state |= SAP_OBJ_STATE_CHECKED;
            link_child(&root, radios[i].obj, prev); prev = radios[i].obj;
        }
    }

    int btn_y = folder ? 56 - 28 : 154 - 28;

    memset(&btn_remove, 0, sizeof(btn_remove));
    btn_remove.kind  = SAP_OBJ_BUTTON;
    btn_remove.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_remove.text  = "&Remove";
    btn_remove.w = 70; btn_remove.h = 20;
    btn_remove.x = 8; btn_remove.y = btn_y;
    btn_remove.value = 2;
    link_child(&root, &btn_remove, prev); prev = &btn_remove;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 300 - 70 - 80 - 8; btn_cancel.y = btn_y;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_assign, 0, sizeof(btn_assign));
    btn_assign.kind  = SAP_OBJ_BUTTON;
    btn_assign.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_assign.text  = "&Assign";
    btn_assign.w = 70; btn_assign.h = 20;
    btn_assign.x = 300 - 70 - 8; btn_assign.y = btn_y;
    btn_assign.value = 1;
    link_child(&root, &btn_assign, prev);

    int chosen = sap_dialog_run(screen_ui->g->h, &root);

    if(chosen != 2 && chosen != 1) return;

    assignment a = {NULL, DOS64_PASSWORD_READ};

    if(chosen == 1)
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

        if(folder)
            a.level = DOS64_PASSWORD_READ;
        else if(rad_read.state & SAP_OBJ_STATE_CHECKED)
            a.level = DOS64_PASSWORD_READ;
        else if(rad_write.state & SAP_OBJ_STATE_CHECKED)
            a.level = DOS64_PASSWORD_WRITE;
        else
            a.level = DOS64_PASSWORD_DELETE;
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
    static sap_object root, field_obj, btn_remove, btn_cancel, btn_assign;
    static sap_field  field;

    memset(&field, 0, sizeof(field));
    field.max = CHARS;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Assign / Remove Global Password";
    root.w    = 280;
    root.h    = 52;

    sap_object *prev = NULL;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 48; field_obj.y = 16; field_obj.w = 200; field_obj.h = 20;
    field_obj.text  = "&Password:";
    field_obj.value = (uintptr_t)&field;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&btn_remove, 0, sizeof(btn_remove));
    btn_remove.kind  = SAP_OBJ_BUTTON;
    btn_remove.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_remove.text  = "&Remove";
    btn_remove.w = 70; btn_remove.h = 20;
    btn_remove.x = 8; btn_remove.y = 52 - 28;
    btn_remove.value = 1;
    link_child(&root, &btn_remove, prev); prev = &btn_remove;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 280 - 70 - 80 - 8; btn_cancel.y = 52 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_assign, 0, sizeof(btn_assign));
    btn_assign.kind  = SAP_OBJ_BUTTON;
    btn_assign.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_assign.text  = "&Assign";
    btn_assign.w = 70; btn_assign.h = 20;
    btn_assign.x = 280 - 70 - 8; btn_assign.y = 52 - 28;
    btn_assign.value = 3;
    link_child(&root, &btn_assign, prev);

    int chosen = sap_dialog_run(screen_ui->g->h, &root);

    if(chosen == 1) dos64_password_global(NULL);

    if(chosen == 3 && field.length) dos64_password_global(field.text);
}
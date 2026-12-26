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
 * @file ops.c
 * @brief MAXVIEW's File menu: opening and running, showing a file, finding, copying, deleting, information and
 *        renaming, Undelete, Format diskette, and DOS's prompt.
 *
 * As the ViewMAX User Guide's chapter 8 has them. Programs, Undelete, FORMAT and COMMAND.COM run away from the
 * graphics mode, through the desktop's run (D229).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/selector.h>

#include "commands.h"
#include "event.h"
#include "fs.h"
#include "ops.h"
#include "panes.h"
#include "password.h"

#define MAX_CHOSEN 512
#define PATH_BYTES 1024

/** The transparent colour, for text backgrounds that leave what is under them (sap_draw_text's transparent background). */
#define TRANS ((sap_colour){0, 0, 0, 0})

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

static void join(char *out, size_t size, const char *path, const char *name)
{
    size_t n = strlen(path);

    snprintf(out, size, "%s%s%s", path, n && path[n - 1] == '\\' ? "" : "\\", name);
}

/** What a folder holds, all the way down: folders, files and their bytes. */
typedef struct
{
    long     folders, files;
    uint64_t bytes;
} totals;

static void count(const char *path, totals *t)
{
    dos64_find_data data;
    char            pattern[PATH_BYTES];

    join(pattern, sizeof(pattern), path, "*");

    int64_t search = dos64_find_first(pw_apply(pattern),
                                      DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM |
                                          DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE,
                                      &data);

    if(search < 0) return;

    do
    {
        if(!strcmp(data.name, ".") || !strcmp(data.name, "..") || (data.info.attributes & DOS64_ATTR_VOLUME)) continue;

        if(data.info.attributes & DOS64_ATTR_DIRECTORY)
        {
            char sub[PATH_BYTES];

            t->folders++;
            join(sub, sizeof(sub), path, data.name);
            count(sub, t);
        }
        else
        {
            t->files++;
            t->bytes += data.info.size;
        }
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
}

/** The totals of the chosen items: folders with all they hold. */
static totals count_chosen(const char *folder, item **chosen, int n)
{
    totals t = {0};

    for(int i = 0; i < n; i++)
    {
        if(chosen[i]->kind == ITEM_FOLDER)
        {
            char path[PATH_BYTES];

            t.folders++;
            join(path, sizeof(path), folder, chosen[i]->name);
            count(path, &t);
        }
        else
        {
            t.files++;
            t.bytes += chosen[i]->size;
        }
    }

    return t;
}

/** A dialog that only says how many folders and files an operation takes, with OK and Cancel. */
static bool confirm_counts(view *v, const char *title, const char *what, totals t, const char *help)
{
    (void)help;

    static sap_object root, text_folders, text_files, btn_cancel, btn_ok;
    static char       folders[64], files[64];

    snprintf(folders, sizeof(folders), "Folders to %s: %6ld", what, t.folders);
    snprintf(files, sizeof(files), "Files to %s:   %6ld", what, t.files);

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = title;
    root.w    = 260;
    root.h    = 56;

    sap_object *prev = NULL;

    memset(&text_folders, 0, sizeof(text_folders));
    text_folders.kind = SAP_OBJ_TEXT;
    text_folders.x = 16; text_folders.y = 12; text_folders.h = 16;
    text_folders.text = folders;
    link_child(&root, &text_folders, prev); prev = &text_folders;

    memset(&text_files, 0, sizeof(text_files));
    text_files.kind = SAP_OBJ_TEXT;
    text_files.x = 16; text_files.y = 30; text_files.h = 16;
    text_files.text = files;
    link_child(&root, &text_files, prev); prev = &text_files;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 260 - 70 - 80 - 8; btn_cancel.y = 56 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 70; btn_ok.h = 20;
    btn_ok.x = 260 - 70 - 8; btn_ok.y = 56 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    return sap_dialog_run(v->u->g->h, &root) == 1;
}

// ----- Copying

typedef enum
{
    GO_ON,
    SKIPPED,
    STOPPED
} outcome;

/**
 * The Name Conflict During Copy dialog: @p name is there already in @p folder; the new name for the copy goes in @p
 * name. OK copies under the name given, which may be the same one, over it; Cancel skips this one; Stop stops the copy.
 * The name is shown by its alias where the code page does not spell it, and kept as it is when left as it was.
 */
static outcome name_conflict(view *v, const char *folder, char *name, size_t size)
{
    static sap_object root, text_current, field_obj, btn_stop, btn_cancel, btn_ok;
    static sap_field  field;
    static char       current[96], initial[80];
    char              path[PATH_BYTES], shown[ITEM_NAME];

    join(path, sizeof(path), folder, name);
    fs_shown_name(path, shown, sizeof(shown));
    snprintf(current, sizeof(current), "Current name: %.60s", shown);

    memset(&field, 0, sizeof(field));
    field.max = 28;
    snprintf(field.text, sizeof(field.text), "%s", shown);
    field.length = (int)strlen(field.text);
    field.cursor = field.length;
    memcpy(initial, field.text, sizeof(initial));

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Name Conflict During Copy";
    root.w    = 340;
    root.h    = 62;

    sap_object *prev = NULL;

    memset(&text_current, 0, sizeof(text_current));
    text_current.kind = SAP_OBJ_TEXT;
    text_current.x = 16; text_current.y = 12; text_current.h = 16;
    text_current.text = current;
    link_child(&root, &text_current, prev); prev = &text_current;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 16; field_obj.y = 34; field_obj.w = 300; field_obj.h = 20;
    field_obj.text  = "New name:";
    field_obj.value = (uintptr_t)&field;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&btn_stop, 0, sizeof(btn_stop));
    btn_stop.kind  = SAP_OBJ_BUTTON;
    btn_stop.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_stop.text  = "&Stop";
    btn_stop.w = 60; btn_stop.h = 20;
    btn_stop.x = 8; btn_stop.y = 62 - 28;
    btn_stop.value = 2;
    link_child(&root, &btn_stop, prev); prev = &btn_stop;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 340 - 70 - 70 - 16; btn_cancel.y = 62 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 340 - 60 - 8; btn_ok.y = 62 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    int r = sap_dialog_run(v->u->g->h, &root);

    if(r == 1 && field.length)
    {
        char typed[ITEM_NAME];

        fs_field_name(field.text, initial, name, typed, sizeof(typed));
        snprintf(name, size, "%s", typed);
        return GO_ON;
    }

    return r == 2 ? STOPPED : SKIPPED;
}

/** Opens a file to read it and closes it, to ask for its password before it is read. */
static int64_t probe_read(void *context, const char *path)
{
    (void)context;

    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle >= 0) dos64_close(handle);

    return handle;
}

static bool copy_file(const char *from, const char *to)
{
    if(pw_run(from, false, probe_read, NULL) < 0) return false;

    FILE *in = fopen(pw_apply(from), "rb");

    if(!in) return false;

    FILE *out = fopen(pw_apply(to), "wb");

    if(!out)
    {
        fclose(in);
        return false;
    }

    static char buffer[65536];
    bool        good = true;
    size_t      n;

    while(good && (n = fread(buffer, 1, sizeof(buffer), in)) > 0) good = fwrite(buffer, 1, n, out) == n;

    good = good && !ferror(in);
    fclose(in);

    if(fclose(out)) good = false;

    // The copy keeps the time it was last written and its attributes, as COPY does.
    dos64_file_info info;

    if(good && dos64_get_info(pw_apply(from), &info) >= 0)
    {
        dos64_set_times(pw_apply(to), NULL, &info.modified, NULL);
        dos64_set_attributes(pw_apply(to), info.attributes & (DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE));
    }

    return good;
}

static bool exists(const char *path)
{
    dos64_file_info info;

    return dos64_get_info(pw_apply(path), &info) >= 0;
}

static bool is_folder(const char *path)
{
    dos64_file_info info;

    return dos64_get_info(pw_apply(path), &info) >= 0 && (info.attributes & DOS64_ATTR_DIRECTORY);
}

static outcome copy_tree(view *v, const char *from, const char *to_folder, const char *name);

/** Copies what folder @p from holds into folder @p to. */
static outcome copy_contents(view *v, const char *from, const char *to)
{
    dos64_find_data data;
    char            pattern[PATH_BYTES];
    outcome         result = GO_ON;

    join(pattern, sizeof(pattern), from, "*");

    int64_t search = dos64_find_first(pw_apply(pattern),
                                      DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM |
                                          DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE,
                                      &data);

    if(search < 0) return GO_ON;

    do
    {
        if(!strcmp(data.name, ".") || !strcmp(data.name, "..") || (data.info.attributes & DOS64_ATTR_VOLUME)) continue;

        char source[PATH_BYTES];

        join(source, sizeof(source), from, data.name);
        result = copy_tree(v, source, to, data.name);
    } while(result != STOPPED && dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
    return result;
}

/** Copies @p from, a file or a folder, into folder @p to_folder as @p name. */
static outcome copy_tree(view *v, const char *from, const char *to_folder, const char *name)
{
    char target_name[ITEM_NAME], target[PATH_BYTES];
    bool folder = is_folder(from);

    snprintf(target_name, sizeof(target_name), "%s", name);
    join(target, sizeof(target), to_folder, target_name);

    // A folder onto a folder of the same name takes in its contents; anything onto itself needs another name.
    while(exists(target) && (!folder || !strcmp(target, from) || !is_folder(target)))
    {
        if(!v->prefs.confirm_overwrites && folder == is_folder(target) && strcmp(target, from)) break;

        outcome o = name_conflict(v, to_folder, target_name, sizeof(target_name));

        if(o != GO_ON) return o;

        join(target, sizeof(target), to_folder, target_name);

        // The same name again copies over it.
        if(!folder && strcmp(target, from)) break;
    }

    if(!folder)
    {
        if(!copy_file(from, target))
        {
            char text[160], shown[PATH_BYTES];

            fs_shown_path(from, shown, sizeof(shown));
            snprintf(text, sizeof(text), "%.60s\ncannot be copied.", shown);
            return sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, text, "&Stop|&Go on", 1) == 0 ? STOPPED : SKIPPED;
        }

        return GO_ON;
    }

    // A folder can not go inside itself.
    size_t n = strlen(from);

    if(!strncmp(target, from, n) && (target[n] == '\\' || !target[n]))
    {
        sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, "A folder cannot be copied into itself.", "&OK", 0);
        return STOPPED;
    }

    if(!is_folder(target) && dos64_mkdir(pw_apply(target)) < 0) return SKIPPED;

    return copy_contents(v, from, target);
}

void ops_copy_to(view *v, const char *folder)
{
    item       *chosen[MAX_CHOSEN];
    int         n    = view_chosen(v, chosen, MAX_CHOSEN);
    const char *from = view_folder(v);

    if(!n || !from) return;

    if(!folder)
    {
        sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE, "Open the folder to copy to in the\nother window first.", "&OK", 0);
        return;
    }

    if(v->prefs.confirm_copies &&
       !confirm_counts(v, "Copy Folders / Files", "copy", count_chosen(from, chosen, n),
                       "Use this dialog to confirm copying the\nfolders and files selected."))
        return;

    for(int i = 0; i < n; i++)
    {
        char source[PATH_BYTES];

        if(chosen[i]->kind == ITEM_DRIVE) continue;

        join(source, sizeof(source), from, chosen[i]->name);

        if(copy_tree(v, source, folder, chosen[i]->name) == STOPPED) break;
    }

    view_refresh_all(v);
}

// ----- Deleting

static int64_t remove_file(void *context, const char *path)
{
    (void)context;

    return dos64_delete(path);
}

static int64_t remove_folder(void *context, const char *path)
{
    (void)context;

    return dos64_rmdir(path);
}

static bool delete_tree(view *v, const char *path)
{
    if(!is_folder(path))
    {
        int64_t attributes = dos64_get_attributes(pw_apply(path));

        if(attributes >= 0 && (attributes & DOS64_ATTR_READ_ONLY))
        {
            char text[200], shown[PATH_BYTES];

            fs_shown_path(path, shown, sizeof(shown));
            snprintf(text, sizeof(text), "%.60s is read-only.\nChange it to Read/Write with Info/Rename\nto delete it.",
                     shown);
            sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, text, "&OK", 0);
            return false;
        }

        return pw_run(path, false, remove_file, NULL) >= 0;
    }

    dos64_find_data data;
    char            pattern[PATH_BYTES];
    bool            all = true;

    join(pattern, sizeof(pattern), path, "*");

    int64_t search = dos64_find_first(pw_apply(pattern),
                                      DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM |
                                          DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE,
                                      &data);

    if(search >= 0)
    {
        do
        {
            if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;

            char sub[PATH_BYTES];

            join(sub, sizeof(sub), path, data.name);
            all = delete_tree(v, sub) && all;
        } while(dos64_find_next(search, &data) >= 0);

        dos64_find_close(search);
    }

    return all && pw_run(path, true, remove_folder, NULL) >= 0;
}

static void delete_chosen(view *v)
{
    item       *chosen[MAX_CHOSEN];
    int         n      = view_chosen(v, chosen, MAX_CHOSEN);
    const char *folder = view_folder(v);

    if(!n || !folder) return;

    if(v->prefs.confirm_deletes &&
       !confirm_counts(
           v, "Delete Folders / Files", "delete", count_chosen(folder, chosen, n),
           "Use this dialog to confirm deleting the\nfolders and files selected, and all\nthe folders hold."))
        return;

    for(int i = 0; i < n; i++)
    {
        char path[PATH_BYTES];

        join(path, sizeof(path), folder, chosen[i]->name);
        delete_tree(v, path);
    }

    view_refresh_all(v);
}

// ----- Information and renaming

static void format_time(const dos64_time *t, char *out, size_t size)
{
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    if(!t->year || t->month < 1 || t->month > 12)
    {
        snprintf(out, size, "unknown");
        return;
    }

    snprintf(out, size, "%02u-%s-%02u %02u:%02u %s", t->day, months[t->month - 1], t->year % 100,
             t->hour % 12 ? t->hour % 12 : 12, t->minute, t->hour < 12 ? "am" : "pm");
}

static int64_t rename_item(void *context, const char *path) { return dos64_rename(path, pw_apply(context)); }

static void rename_to(view *v, const char *folder, const char *old, const char *name)
{
    if(!strcmp(old, name) || !*name) return;

    char from[PATH_BYTES], to[PATH_BYTES];

    join(from, sizeof(from), folder, old);
    join(to, sizeof(to), folder, name);

    if(pw_run(from, is_folder(from), rename_item, to) < 0)
        sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, "It cannot be renamed: a folder or file\nof that name may be there.", "&OK", 0);
}

static int64_t set_attributes(void *context, const char *path)
{ return dos64_set_attributes(path, *(const uint8_t *)context); }

static void file_info(view *v, const char *folder, const item *it)
{
    static sap_object root, field_obj, text_size, text_when, frame_attr;
    static sap_object rad_rw, rad_ro, btn_cancel, btn_ok;
    static sap_field  name;
    static char       size_line[80], when_line[80], shown[80];
    char              path[PATH_BYTES], size[48], when[48];
    char              renamed[ITEM_NAME];
    dos64_file_info   info;

    join(path, sizeof(path), folder, it->name);

    if(dos64_get_info(pw_apply(path), &info) < 0) return;

    items_thousands(info.size, size, sizeof(size));
    format_time(&info.modified, when, sizeof(when));
    snprintf(size_line, sizeof(size_line), "Size in bytes: %18s", size);
    snprintf(when_line, sizeof(when_line), "Last modified: %18s", when);

    memset(&name, 0, sizeof(name));
    name.max = 32;
    snprintf(name.text, sizeof(name.text), "%s", it->shown);
    name.length = (int)strlen(name.text);
    name.cursor = name.length;
    memcpy(shown, name.text, sizeof(shown));

    bool read_only = info.attributes & DOS64_ATTR_READ_ONLY;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "File Information / Rename";
    root.w    = 360;
    root.h    = 146;

    sap_object *prev = NULL;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 16; field_obj.y = 8; field_obj.w = 320; field_obj.h = 20;
    field_obj.text  = "Name:";
    field_obj.value = (uintptr_t)&name;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&text_size, 0, sizeof(text_size));
    text_size.kind = SAP_OBJ_TEXT;
    text_size.x = 16; text_size.y = 36; text_size.h = 16;
    text_size.text = size_line;
    link_child(&root, &text_size, prev); prev = &text_size;

    memset(&text_when, 0, sizeof(text_when));
    text_when.kind = SAP_OBJ_TEXT;
    text_when.x = 16; text_when.y = 54; text_when.h = 16;
    text_when.text = when_line;
    link_child(&root, &text_when, prev); prev = &text_when;

    memset(&frame_attr, 0, sizeof(frame_attr));
    frame_attr.kind = SAP_OBJ_FRAME;
    frame_attr.x = 16; frame_attr.y = 76; frame_attr.w = 240; frame_attr.h = 62;
    frame_attr.text = "Attributes:";
    link_child(&root, &frame_attr, prev); prev = &frame_attr;

    memset(&rad_rw, 0, sizeof(rad_rw));
    rad_rw.kind  = SAP_OBJ_RADIO;
    rad_rw.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_RADIO_GROUP;
    rad_rw.x = 32; rad_rw.y = 96; rad_rw.w = 120; rad_rw.h = 16;
    rad_rw.text = "&Read/Write";
    if(!read_only) rad_rw.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &rad_rw, prev); prev = &rad_rw;

    memset(&rad_ro, 0, sizeof(rad_ro));
    rad_ro.kind  = SAP_OBJ_RADIO;
    rad_ro.flags = SAP_OBJ_FLAG_SELECTABLE;
    rad_ro.x = 32; rad_ro.y = 116; rad_ro.w = 120; rad_ro.h = 16;
    rad_ro.text = "Read-O&nly";
    if(read_only) rad_ro.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &rad_ro, prev); prev = &rad_ro;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 360 - 70 - 70 - 16; btn_cancel.y = 146 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 360 - 60 - 8; btn_ok.y = 146 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(sap_dialog_run(v->u->g->h, &root) != 1) return;

    bool now_read_only = (rad_ro.state & SAP_OBJ_STATE_CHECKED) != 0;

    if(now_read_only != read_only)
    {
        uint8_t attributes =
            (uint8_t)((info.attributes & ~DOS64_ATTR_READ_ONLY) | (now_read_only ? DOS64_ATTR_READ_ONLY : 0));

        pw_run(path, false, set_attributes, &attributes);
    }

    fs_field_name(name.text, shown, it->name, renamed, sizeof(renamed));
    rename_to(v, folder, it->name, renamed);
    view_refresh_all(v);
}

static void folder_info(view *v, const char *folder, const item *it)
{
    static sap_object root, field_obj, text_lines[4], btn_cancel, btn_ok;
    static sap_field  name;
    static char       lines[4][80], shown[80];
    char              path[PATH_BYTES], when[48], bytes[48];
    char              renamed[ITEM_NAME];
    dos64_file_info   info;
    totals            t = {0};

    join(path, sizeof(path), folder, it->name);
    dos64_get_info(pw_apply(path), &info);
    count(path, &t);
    format_time(&info.created, when, sizeof(when));
    items_thousands(t.bytes, bytes, sizeof(bytes));
    snprintf(lines[0], sizeof(lines[0]), "Created:           %s", when);
    snprintf(lines[1], sizeof(lines[1]), "Number of folders: %ld", t.folders);
    snprintf(lines[2], sizeof(lines[2]), "Number of files:   %ld", t.files);
    snprintf(lines[3], sizeof(lines[3]), "Bytes used:        %s", bytes);

    memset(&name, 0, sizeof(name));
    name.max = 32;
    snprintf(name.text, sizeof(name.text), "%s", it->shown);
    name.length = (int)strlen(name.text);
    name.cursor = name.length;
    memcpy(shown, name.text, sizeof(shown));

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Folder Information / Rename";
    root.w    = 400;
    root.h    = 114;

    sap_object *prev = NULL;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 16; field_obj.y = 8; field_obj.w = 360; field_obj.h = 20;
    field_obj.text  = "Folder name:";
    field_obj.value = (uintptr_t)&name;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    for(int i = 0; i < 4; i++)
    {
        memset(&text_lines[i], 0, sizeof(text_lines[i]));
        text_lines[i].kind = SAP_OBJ_TEXT;
        text_lines[i].x = 16; text_lines[i].y = 36 + i * 18; text_lines[i].h = 16;
        text_lines[i].text = lines[i];
        link_child(&root, &text_lines[i], prev); prev = &text_lines[i];
    }

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 400 - 70 - 70 - 16; btn_cancel.y = 114 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 400 - 60 - 8; btn_ok.y = 114 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(sap_dialog_run(v->u->g->h, &root) != 1) return;

    fs_field_name(name.text, shown, it->name, renamed, sizeof(renamed));
    rename_to(v, folder, it->name, renamed);
    view_refresh_all(v);
}

static void disk_info(view *v, const item *it)
{
    static sap_object root, text_lines[6], btn_ok;
    static char       lines[6][96];
    char              root_path[4] = {(char)('A' + it->drive - 1), ':', '\\', '\0'};
    char              used[48], free[48], label[96];
    dos64_drive_info  info;
    totals            t = {0};

    memset(&info, 0, sizeof(info));
    dos64_get_drive_info(it->drive, &info);
    count(root_path, &t);
    items_thousands(t.bytes, used, sizeof(used));
    items_thousands(info.free_clusters * info.cluster_size, free, sizeof(free));
    snprintf(lines[0], sizeof(lines[0]), "Drive identifier:  %c:", root_path[0]);
    fs_screen_text(info.label, label, sizeof(label));
    snprintf(lines[1], sizeof(lines[1]), "Disk label:        %.32s", label);
    snprintf(lines[2], sizeof(lines[2]), "Number of folders: %ld", t.folders);
    snprintf(lines[3], sizeof(lines[3]), "Number of files:   %ld", t.files);
    snprintf(lines[4], sizeof(lines[4]), "Bytes used:        %s", used);
    snprintf(lines[5], sizeof(lines[5]), "Bytes available:   %s", free);

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Disk Information";
    root.w    = 400;
    root.h    = 124;

    sap_object *prev = NULL;

    for(int i = 0; i < 6; i++)
    {
        memset(&text_lines[i], 0, sizeof(text_lines[i]));
        text_lines[i].kind = SAP_OBJ_TEXT;
        text_lines[i].x = 16; text_lines[i].y = 10 + i * 18; text_lines[i].h = 16;
        text_lines[i].text = lines[i];
        link_child(&root, &text_lines[i], prev); prev = &text_lines[i];
    }

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = (400 - 60) / 2; btn_ok.y = 124 - 28;
    btn_ok.value = 0;
    link_child(&root, &btn_ok, prev);

    sap_dialog_run(v->u->g->h, &root);
}

static void info(view *v)
{
    item *chosen[1];

    if(view_chosen(v, chosen, 1) < 1) return;

    if(chosen[0]->kind == ITEM_DRIVE)
        disk_info(v, chosen[0]);
    else if(chosen[0]->kind == ITEM_FOLDER)
        folder_info(v, view_folder(v), chosen[0]);
    else
        file_info(v, view_folder(v), chosen[0]);
}

// ----- Find

typedef struct
{
    char **paths;
    char **shown;  ///< The same as the list shows them: in the screen's code page, by the aliases of names not spelled.
    int    count, capacity;
} found;

static void found_clear(found *f)
{
    for(int i = 0; i < f->count; i++)
    {
        free(f->paths[i]);
        free(f->shown[i]);
    }

    f->count = 0;
}

static void find_in(const char *folder, const char *pattern, found *f)
{
    dos64_find_data data;
    char            all[PATH_BYTES];

    join(all, sizeof(all), folder, "*");

    int64_t search =
        dos64_find_first(pw_apply(all), DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE, &data);

    if(search < 0) return;

    do
    {
        if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;

        char path[PATH_BYTES];

        join(path, sizeof(path), folder, data.name);

        if(items_match(pattern, data.name) && f->count < 2000)
        {
            if(f->count == f->capacity)
            {
                int    bigger = f->capacity ? f->capacity * 2 : 64;
                char **grown  = realloc(f->paths, (size_t)bigger * sizeof(char *));

                if(!grown) break;

                f->paths = grown;
                grown    = realloc(f->shown, (size_t)bigger * sizeof(char *));

                if(!grown) break;

                f->shown    = grown;
                f->capacity = bigger;
            }

            char shown[PATH_BYTES];

            fs_shown_path(path, shown, sizeof(shown));
            f->paths[f->count] = strdup(path);
            f->shown[f->count] = strdup(shown);

            if(!f->paths[f->count] || !f->shown[f->count])
            {
                free(f->paths[f->count]);
                free(f->shown[f->count]);
                break;
            }

            f->count++;
        }

        if(data.info.attributes & DOS64_ATTR_DIRECTORY) find_in(path, pattern, f);
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
}

static void find(view *v)
{
    static sap_object root, field_what, field_drive, text_label, list_obj, btn_cancel, btn_goto, btn_find;
    static sap_field  what, drive;
    static sap_list   list_state;
    static char       list_text[65536];  /* Newline-separated lines for the list box. */
    found             f = {0};
    char              root_drive[8];
    const char       *folder = view_folder(v);

    memset(&what, 0, sizeof(what));
    what.max = 28;
    snprintf(what.text, sizeof(what.text), "*.*");
    what.length = (int)strlen(what.text);
    what.cursor = what.length;

    snprintf(root_drive, sizeof(root_drive), "%c:\\", folder ? folder[0] : 'C');
    memset(&drive, 0, sizeof(drive));
    drive.max = 3;
    snprintf(drive.text, sizeof(drive.text), "%s", root_drive);
    drive.length = (int)strlen(drive.text);
    drive.cursor = drive.length;

    memset(&list_state, 0, sizeof(list_state));
    list_state.selected = -1;
    list_state.top = 0;
    list_text[0] = '\0';

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Find File";
    root.w    = 432;
    root.h    = 204;

    sap_object *prev = NULL;

    memset(&field_what, 0, sizeof(field_what));
    field_what.kind  = SAP_OBJ_FIELD;
    field_what.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_what.x = 16; field_what.y = 8; field_what.w = 380; field_what.h = 20;
    field_what.text  = "&File to find:";
    field_what.value = (uintptr_t)&what;
    link_child(&root, &field_what, prev); prev = &field_what;

    memset(&field_drive, 0, sizeof(field_drive));
    field_drive.kind  = SAP_OBJ_FIELD;
    field_drive.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_drive.x = 16; field_drive.y = 34; field_drive.w = 380; field_drive.h = 20;
    field_drive.text  = "&Drive to search:";
    field_drive.value = (uintptr_t)&drive;
    link_child(&root, &field_drive, prev); prev = &field_drive;

    memset(&text_label, 0, sizeof(text_label));
    text_label.kind = SAP_OBJ_TEXT;
    text_label.x = 16; text_label.y = 62; text_label.h = 16;
    text_label.text = "Files Found:";
    link_child(&root, &text_label, prev); prev = &text_label;

    memset(&list_obj, 0, sizeof(list_obj));
    list_obj.kind  = SAP_OBJ_LIST;
    list_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    list_obj.x = 16; list_obj.y = 80; list_obj.w = 400; list_obj.h = 116;
    list_obj.text  = list_text;
    list_obj.value = (uintptr_t)&list_state;
    link_child(&root, &list_obj, prev); prev = &list_obj;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 8; btn_cancel.y = 204 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_goto, 0, sizeof(btn_goto));
    btn_goto.kind  = SAP_OBJ_BUTTON;
    btn_goto.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_goto.text  = "&Go To";
    btn_goto.w = 70; btn_goto.h = 20;
    btn_goto.x = 432 - 70 - 70 - 80 - 16; btn_goto.y = 204 - 28;
    btn_goto.value = 5;
    link_child(&root, &btn_goto, prev); prev = &btn_goto;

    memset(&btn_find, 0, sizeof(btn_find));
    btn_find.kind  = SAP_OBJ_BUTTON;
    btn_find.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_find.text  = "Fi&nd";
    btn_find.w = 60; btn_find.h = 20;
    btn_find.x = 432 - 60 - 8; btn_find.y = 204 - 28;
    btn_find.value = 6;
    link_child(&root, &btn_find, prev);

    for(;;)
    {
        /* Rebuild the list's newline-separated text from the found paths. */
        size_t off = 0;
        list_text[0] = '\0';

        for(int i = 0; i < f.count && off < sizeof(list_text) - 1; i++)
        {
            size_t len = strlen(f.shown[i]);
            if(off + len + 2 >= sizeof(list_text)) break;
            if(i > 0) list_text[off++] = '\n';
            memcpy(list_text + off, f.shown[i], len);
            off += len;
            list_text[off] = '\0';
        }

        int r = sap_dialog_run(v->u->g->h, &root);

        if(r == 6)
        {
            /* Find: the drive searched again. */
            found_clear(&f);
            snprintf(root_drive, sizeof(root_drive), "%c:\\", drive.length ? drive.text[0] : 'C');

            char pattern[ITEM_NAME];
            fs_typed_text(what.length ? what.text : "*.*", pattern, sizeof(pattern));
            find_in(root_drive, pattern, &f);

            list_state.selected = f.count ? 0 : -1;
            list_state.top      = 0;

            if(!f.count) sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE, "No file matches.", "&OK", 0);

            continue;
        }

        if(r == 5 && list_state.selected >= 0 && list_state.selected < f.count)
        {
            char *path  = f.paths[list_state.selected];
            char *slash = strrchr(path, '\\');
            char  in[PATH_BYTES];

            snprintf(in, sizeof(in), "%.*s", (int)(slash - path), path);

            if(strlen(in) == 2) strcat(in, "\\");

            view_go_to(v, in, slash + 1);
        }

        break;
    }

    found_clear(&f);
    free(f.paths);
    free(f.shown);
}

// ----- Show contents

/** Shows a file as text or in hexadecimal, a full screen window, until it is closed. */
static void show_contents(view *v)
{
    item *chosen[1];

    if(view_chosen(v, chosen, 1) < 1 || chosen[0]->kind == ITEM_FOLDER || chosen[0]->kind == ITEM_DRIVE) return;

    char path[PATH_BYTES];

    join(path, sizeof(path), view_folder(v), chosen[0]->name);

    if(pw_run(path, false, probe_read, NULL) < 0) return;

    FILE *file = fopen(pw_apply(path), "rb");

    if(!file) return;

    fseek(file, 0, SEEK_END);

    long size = ftell(file);

    if(size > 16 * 1024 * 1024) size = 16 * 1024 * 1024;

    fseek(file, 0, SEEK_SET);

    char *data = malloc((size_t)size + 1);

    if(!data || fread(data, 1, (size_t)size, file) != (size_t)size)
    {
        fclose(file);
        free(data);
        return;
    }

    fclose(file);

    // The lines' starts, for text.
    long  lines = 1;
    long *starts;

    for(long i = 0; i < size; i++) lines += data[i] == '\n';

    // A last line break ends the last line; it starts none.
    if(size && data[size - 1] == '\n') lines--;

    starts = malloc((size_t)(lines + 1) * sizeof(long));

    if(!starts)
    {
        free(data);
        return;
    }

    long n = 0;

    starts[n++] = 0;

    for(long i = 0; i < size; i++)
        if(data[i] == '\n') starts[n++] = i + 1;

    // A file with bytes no text has is shown in hexadecimal first.
    bool hex = false;

    for(long i = 0; i < size && i < 4096 && !hex; i++)
        hex = !data[i] || ((unsigned char)data[i] < 0x20 && !strchr("\r\n\t\f\x1A", data[i]));

    char info[96], bytes[32], title[PATH_BYTES];
    int  top = 0, left = 0;

    fs_shown_path(path, title, sizeof(title));

    items_thousands((uint64_t)size, bytes, sizeof(bytes));

    surface *g  = v->u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    sap_colour   paper_c = v->u->theme.paper;
    sap_colour   black_c = SAP_BLACK;

    /* The viewer is one of the host's windows (D253): it draws the frame, tracks the drags and sends the
     * scroll and close events; this draws only the text, clipped to the window's content area. */
    sap_rect desk = sap_desktop_rect(sh);

    if(desk.w <= 0 || desk.h <= 0)
        desk = (sap_rect){0, UI_MENU_HEIGHT, SCREEN_WIDTH, SCREEN_HEIGHT - UI_MENU_HEIGHT};

    sap_rect    wr  = {desk.x + 16, desk.y + 8, desk.w - 32, desk.h - 16};
    sap_window *win = sap_window_create(sh, wr, title);

    if(!win)
    {
        free(starts);
        free(data);
        return;
    }

    sap_window_show(sh, win, true);

    for(bool open = true; open;)
    {
        long total = hex ? (size + 15) / 16 : lines;

        snprintf(info, sizeof(info), "%ld lines.  %s bytes.%s", lines, bytes, hex ? "  Hexadecimal." : "");

        /* The content area in desktop coordinates, and the text's page in it. */
        sap_rect c    = sap_window_content(sh, win);
        sap_rect area = {wr.x + c.x, wr.y + c.y, c.w, c.h};
        int      rows = c.h / ui_line_h, columns = c.w / 8;

        if(rows < 1) rows = 1;
        if(columns < 1) columns = 1;

        sap_window_set_info(sh, win, info);
        sap_window_set_vscroll(sh, win, (sap_scroll){(int)total, rows, top});
        sap_window_set_hscroll(sh, win, (sap_scroll){hex ? 78 : 256, columns, left});

        sap_draw_set_window(sh, win);
        sap_draw_fill(sh, ss, area, paper_c);
        sap_draw_clip(sh, ss, area);

        for(int r = 0; r < rows && top + r < total; r++)
        {
            char line[300];
            int  len = 0;

            if(hex)
            {
                long at = (long)(top + r) * 16;

                len = snprintf(line, sizeof(line), "%08lX ", at);

                for(int k = 0; k < 16; k++)
                    len += at + k < size
                               ? snprintf(line + len, sizeof(line) - (size_t)len, " %02X", (unsigned char)data[at + k])
                               : snprintf(line + len, sizeof(line) - (size_t)len, "   ");

                len += snprintf(line + len, sizeof(line) - (size_t)len, "  ");

                for(int k = 0; k < 16 && at + k < size; k++)
                {
                    unsigned char ch = (unsigned char)data[at + k];

                    line[len++] = ch >= 0x20 && ch != 0x7F ? (char)ch : '.';
                }
            }
            else
            {
                long end = top + r + 1 < n ? starts[top + r + 1] : size;

                // Tabs to every eighth column, the line's end left out.
                for(long i = starts[top + r]; i < end && len < (int)sizeof(line) - 8; i++)
                {
                    if(data[i] == '\n' || data[i] == '\r') continue;

                    if(data[i] == '\t') do
                            line[len++] = ' ';
                        while(len % 8);
                    else
                        line[len++] = data[i];
                }
            }

            if(len > left)
                sap_draw_text(sh, ss, NULL, area.x + 2, area.y + r * ui_line_h, line + left,
                              (size_t)(len - left), black_c, TRANS);
        }

        sap_draw_unclip(sh, ss);
        sap_draw_flush(sh, area);
        sap_draw_clear_window(sh);

        int last = (int)total - rows > 0 ? (int)total - rows : 0;

        /* The keys, and the host's window events for the viewer (D253). */
        sap_event e;
        sap_event_wait(sh, &e, 1000);

        switch(e.kind)
        {
            case SAP_EVENT_KEY:
                switch(e.key)
                {
                    case 0x011B:  // Esc
                        open = false;
                        break;
                    case 0x1414:  // Ctrl+T
                        hex = !hex;
                        top = 0;
                        break;
                    case 0x4800:
                        top--;
                        break;
                    case 0x5000:
                        top++;
                        break;
                    case 0x4900:
                        top -= rows;
                        break;
                    case 0x5100:
                        top += rows;
                        break;
                    case 0x4700:
                        top = 0;
                        break;
                    case 0x4F00:
                        top = last;
                        break;
                    case 0x4B00:
                    case 0x7600:  // Ctrl+PgDn
                        left -= e.key == 0x4B00 ? 1 : columns;
                        break;
                    case 0x4D00:
                    case 0x8400:  // Ctrl+PgUp
                        left += e.key == 0x4D00 ? 1 : columns;
                        break;
                }
                break;

            case SAP_EVENT_SCROLLED:
                if(e.window == win)
                {
                    /* The host moved the bar itself and names the part and the new first line (D253). */
                    if(panes_part_vertical(e.rect.x))
                        top = e.rect.y;
                    else
                        left = e.rect.y;
                }
                break;

            case SAP_EVENT_CLOSED:
                /* The close box and Alt+F4 (D253). */
                if(e.window == win) open = false;
                break;

            case SAP_EVENT_MOVED:
            case SAP_EVENT_SIZED:
                if(e.window == win) wr = e.rect;
                break;

            default:
                break;
        }

        if(top > last) top = last;
        if(top < 0) top = 0;
        if(left < 0) left = 0;
    }

    sap_window_destroy(sh, win);
    free(starts);
    free(data);
    view_draw(v);
}

// ----- Running

/** Runs a program or a document: a program with the parameters asked for, a document with the program asked for. */
/**
 * Asks for an application's parameters, @p given filled in, and runs it with them from @p folder. @p shown is the
 * program's name as it is shown, in the screen's code page; @p given is shown by its alias where the code page does not
 * spell it, and given as it is when left so.
 */
static void open_application(view *v, const char *folder, const char *shown, const char *program, const char *given)
{
    static sap_object root, text_title, field_obj, btn_cancel, btn_ok;
    static sap_field  field;
    static char       title[96], initial[80];
    char              command[PATH_BYTES * 2 + 160], listed[PATH_BYTES];
    char              parameters[PATH_BYTES];

    snprintf(title, sizeof(title), "Application: %.60s", shown);

    if(given[0])
    {
        char named[PATH_BYTES];

        if(strchr(given, '\\'))
            fs_screen_text(given, listed, sizeof(listed));
        else
        {
            join(named, sizeof(named), folder, given);
            fs_shown_name(named, listed, sizeof(listed));
        }
    }
    else
        listed[0] = '\0';

    memset(&field, 0, sizeof(field));
    field.max = 42;
    snprintf(field.text, sizeof(field.text), "%s", listed);
    field.length = (int)strlen(field.text);
    field.cursor = field.length;
    memcpy(initial, field.text, sizeof(initial));

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Open Application";
    root.w    = 470;
    root.h    = 62;

    sap_object *prev = NULL;

    memset(&text_title, 0, sizeof(text_title));
    text_title.kind = SAP_OBJ_TEXT;
    text_title.x = 16; text_title.y = 10; text_title.h = 16;
    text_title.text = title;
    link_child(&root, &text_title, prev); prev = &text_title;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 16; field_obj.y = 34; field_obj.w = 430; field_obj.h = 20;
    field_obj.text  = "&Parameters:";
    field_obj.value = (uintptr_t)&field;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 470 - 70 - 70 - 16; btn_cancel.y = 62 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 470 - 60 - 8; btn_ok.y = 62 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(sap_dialog_run(v->u->g->h, &root) != 1) return;

    fs_field_name(field.text, initial, given, parameters, sizeof(parameters));
    snprintf(command, sizeof(command), strchr(program, ' ') ? "\"%s\"%s%s" : "%s%s%s", program,
             parameters[0] ? " " : "", parameters);

    if(v->run) v->run(folder, command, true);

    view_refresh_all(v);
}

/** Runs @p program, with @p given when it is not NULL, from @p folder, with no questions. */
static void run_now(view *v, const char *folder, const char *program, const char *given)
{
    char command[PATH_BYTES * 2 + 8];

    snprintf(command, sizeof(command), strchr(program, ' ') ? "\"%s\"" : "%s", program);

    if(given)
        snprintf(command + strlen(command), sizeof(command) - strlen(command), strchr(given, ' ') ? " \"%s\"" : " %s",
                 given);

    if(v->run) v->run(folder, command, true);

    view_refresh_all(v);
}

/**
 * The name to give COMMAND.COM for item @p name of @p folder: the name itself, or when it or its folder has a password,
 * which the Password Protected dialog asks for, its whole path with the passwords after the names, which the kernel
 * takes (D239). NULL when its password was not given.
 */
static const char *run_name(const char *folder, const char *name, char *out, size_t size)
{
    char path[PATH_BYTES];

    join(path, sizeof(path), folder, name);

    if(pw_run(path, false, probe_read, NULL) == -DOS64_E_INVALID_PASSWORD) return NULL;

    const char *with = pw_apply(path);

    snprintf(out, size, "%s", strcmp(with, path) ? with : name);
    return out;
}

void ops_run_item(view *v, const item *it)
{
    const char *folder = view_folder(v);
    char        named[PATH_BYTES + 128];

    if(!folder) return;

    if(it->kind == ITEM_APPLICATION)
    {
        // A program configured as taking no parameters runs at once; others ask for them.
        const app  *a    = v->apps ? apps_find(v->apps, it->name, true) : NULL;
        const char *name = run_name(folder, it->name, named, sizeof(named));

        if(!name) return;

        if(a && !a->parameters)
            run_now(v, folder, name, NULL);
        else
            open_application(v, folder, it->shown, name, "");

        return;
    }

    // A document with a password is given to its program with it.
    const char *document = run_name(folder, it->name, named, sizeof(named));

    if(!document) return;

    // A document opens with the application configured for its type, found in its folder or on the search path.
    const app *a = v->apps ? apps_for_document(v->apps, it->name) : NULL;
    char       program[PATH_BYTES];

    if(a)
    {
        char application[ITEM_NAME];

        if(!fs_find_program(folder, a->name, program, sizeof(program)))
        {
            char text[PATH_BYTES + 120];

            fs_screen_text(a->name, application, sizeof(application));
            snprintf(text, sizeof(text),
                     "MAXVIEW cannot find %.60s,\nwhich opens %.60s, in this\nfolder or on the search path.",
                     application, it->shown);
            sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, text, "&OK", 0);
            return;
        }

        fs_shown_name(program, application, sizeof(application));

        if(a->parameters)
            open_application(v, folder, application, program, document);
        else
            run_now(v, folder, program, document);

        return;
    }

    // Otherwise, the program to open it with is asked for.
    {
        static sap_object root, text_title, field_obj, btn_cancel, btn_ok;
        static sap_field  field;
        static char       title[96];
        char              command[PATH_BYTES + 160], typed[PATH_BYTES];

        snprintf(title, sizeof(title), "Document: %.60s", it->shown);

        memset(&field, 0, sizeof(field));
        field.max = 40;

        memset(&root, 0, sizeof(root));
        root.kind = SAP_OBJ_BOX;
        root.text = "Open a File";
        root.w    = 470;
        root.h    = 62;

        sap_object *prev = NULL;

        memset(&text_title, 0, sizeof(text_title));
        text_title.kind = SAP_OBJ_TEXT;
        text_title.x = 16; text_title.y = 10; text_title.h = 16;
        text_title.text = title;
        link_child(&root, &text_title, prev); prev = &text_title;

        memset(&field_obj, 0, sizeof(field_obj));
        field_obj.kind  = SAP_OBJ_FIELD;
        field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
        field_obj.x = 16; field_obj.y = 34; field_obj.w = 430; field_obj.h = 20;
        field_obj.text  = "&Program:";
        field_obj.value = (uintptr_t)&field;
        link_child(&root, &field_obj, prev); prev = &field_obj;

        memset(&btn_cancel, 0, sizeof(btn_cancel));
        btn_cancel.kind  = SAP_OBJ_BUTTON;
        btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
        btn_cancel.text  = "&Cancel";
        btn_cancel.w = 70; btn_cancel.h = 20;
        btn_cancel.x = 470 - 70 - 70 - 16; btn_cancel.y = 62 - 28;
        btn_cancel.value = 0;
        link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

        memset(&btn_ok, 0, sizeof(btn_ok));
        btn_ok.kind  = SAP_OBJ_BUTTON;
        btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
        btn_ok.text  = "&OK";
        btn_ok.w = 60; btn_ok.h = 20;
        btn_ok.x = 470 - 60 - 8; btn_ok.y = 62 - 28;
        btn_ok.value = 1;
        link_child(&root, &btn_ok, prev);

        if(sap_dialog_run(v->u->g->h, &root) != 1 || !field.length) return;

        /* The program typed is in the code page; COMMAND.COM takes UTF-8. */
        fs_typed_text(field.text, typed, sizeof(typed));
        snprintf(command, sizeof(command), strchr(document, ' ') ? "%s \"%s\"" : "%s %s", typed, document);

        if(v->run) v->run(folder, command, true);

        view_refresh_all(v);
    }
}

static void open_run(view *v)
{
    item *chosen[1];

    if(view_chosen(v, chosen, 1) < 1)
    {
        /* Nothing is selected: the host's file selector picks any file to open or run (D402). */
        char path[PATH_BYTES];

        if(!sap_file_selector(v->u->g->h, "Open / Run", view_folder(v), NULL, path, sizeof(path)))
            return;

        /* Goes to the chosen file's folder with it selected, and runs it as a chosen item. */
        char *slash = strrchr(path, '\\');

        if(!slash) return;

        char folder[PATH_BYTES];
        snprintf(folder, sizeof(folder), "%.*s", (int)(slash - path), path);

        if(strlen(folder) == 2) strcat(folder, "\\"); /* "C:" gives "C:\". */

        view_go_to(v, folder, slash + 1);

        if(view_chosen(v, chosen, 1) < 1) return;
    }

    if(chosen[0]->kind == ITEM_APPLICATION || chosen[0]->kind == ITEM_DOCUMENT)
        ops_run_item(v, chosen[0]);
    else
    {
        // Drives and folders open as Enter opens them.
        event enter = {.kind = EVENT_KEY, .key = 0x1C0D};

        view_event(v, &enter);
    }
}

static void format_diskette(view *v)
{
    item *chosen[1];

    if(view_chosen(v, chosen, 1) < 1 || chosen[0]->kind != ITEM_DRIVE || chosen[0]->drive_type != DRIVE_DISKETTE)
    {
        sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE,
                 "Select the icon of the diskette drive\nto format. MAXVIEW formats only\ndiskettes.", "&OK", 0);
        return;
    }

    char command[16];

    snprintf(command, sizeof(command), "FORMAT %c:", 'A' + chosen[0]->drive - 1);

    if(v->run) v->run(NULL, command, true);

    view_refresh_all(v);
}

/** File's Password: the chosen folder's or file's. */
static void password(view *v)
{
    item *chosen[1];

    if(view_chosen(v, chosen, 1) < 1 || chosen[0]->kind == ITEM_DRIVE || chosen[0]->kind == ITEM_NEW_FOLDER) return;

    char path[PATH_BYTES];

    join(path, sizeof(path), view_folder(v), chosen[0]->name);
    pw_assign(path, chosen[0]->kind == ITEM_FOLDER);
    view_refresh_all(v);
}

void ops_command(view *v, int command)
{
    const char *folder = view_folder(v);

    switch(command)
    {
        case CMD_OPEN:
            open_run(v);
            break;
        case CMD_SHOW:
            show_contents(v);
            break;
        case CMD_FIND:
            find(v);
            break;
        case CMD_COPY:
            ops_copy_to(v, view_other_folder(v));
            break;
        case CMD_DELETE:
            delete_chosen(v);
            break;
        case CMD_INFO:
            info(v);
            break;
        case CMD_UNDELETE:
            if(v->run) v->run(folder, "UNDELETE", true);
            view_refresh_all(v);
            break;
        case CMD_FORMAT:
            format_diskette(v);
            break;
        case CMD_PASSWORD:
            password(v);
            break;
        case CMD_GLOBAL_PASSWORD:
            pw_global();
            break;
        case CMD_DOS:
            if(v->run) v->run(folder, NULL, false);
            view_refresh_all(v);
            break;
    }

    view_draw(v);
}
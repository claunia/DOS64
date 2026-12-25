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
 * @file dialogs.c
 * @brief EDIT's dialogs: opening and saving files, finding and replacing, settings, colours, printing and help.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/encoding.h>

#include "edit.h"

#define MAX_ENTRIES 1024

/** "Code page" and the number of the screen's, which new files and code page files are written in. */
static const char *codepage_label(const editor *e)
{
    static char label[24];

    snprintf(label, sizeof(label), "Code &page %u", e->codepage ? e->codepage->number : 437);
    return label;
}

// ----- Browsing for a file

typedef struct
{
    char    *items[MAX_ENTRIES];  ///< The names, in UTF-8, each followed by its 8.3 alias after its terminator.
    char    *shown[MAX_ENTRIES];  ///< The same in the screen's code page, as the list shows them.
    unsigned count;
} entries;

static void entries_free(entries *list)
{
    for(unsigned i = 0; i < list->count; i++)
    {
        free(list->items[i]);
        free(list->shown[i]);
        list->shown[i] = NULL;
    }

    list->count = 0;
}

/**
 * Makes the names shown, once the list is complete and sorted: a name the code page does not spell by its alias, as DIR
 * lists it, rather than with ? for what it lacks.
 */
static void entries_show(const editor *e, entries *list)
{
    for(unsigned i = 0; i < list->count; i++)
    {
        const char *item = list->items[i];
        const char *name = shell_listed_name(item, item + strlen(item) + 1, e->codepage);
        size_t      size = strlen(name) + 1;

        list->shown[i] = malloc(size);

        if(list->shown[i])
            screen_text(e, name, list->shown[i], size);
        else
            list->shown[i] = strdup(name);
    }
}

/** Adds @p text, and @p alias after it, which is shown in its place where the code page does not spell it. */
static void entries_add(entries *list, const char *text, const char *alias)
{
    size_t length = strlen(text) + 1, more = strlen(alias) + 1;

    if(list->count >= MAX_ENTRIES || (list->items[list->count] = malloc(length + more)) == NULL) return;

    memcpy(list->items[list->count], text, length);
    memcpy(list->items[list->count] + length, alias, more);
    list->count++;
}

static int compare_entries(const void *a, const void *b)
{ return dos64_stricmp(*(const char *const *)a, *(const char *const *)b); }

/** The files of @p directory matching @p pattern, and its subdirectories and the drives. */
static void list_directory(editor *e, const char *directory, const char *pattern, entries *files, entries *dirs)
{
    char            search_path[PATH_SIZE + 8];
    dos64_find_data found;

    entries_free(files);
    entries_free(dirs);

    // The files.
    snprintf(search_path, sizeof(search_path), "%s%s%s", directory,
             directory[strlen(directory) - 1] == '\\' ? "" : "\\", pattern);

    int64_t search = dos64_find_first(search_path, 0, &found);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &found) >= 0)
        if(!(found.info.attributes & DOS64_ATTR_DIRECTORY))
            entries_add(files, e->short_names && found.short_name[0] ? found.short_name : found.name, found.short_name);

    if(search >= 0) dos64_find_close(search);

    // The directories, then the drives.
    snprintf(search_path, sizeof(search_path), "%s%s*.*", directory,
             directory[strlen(directory) - 1] == '\\' ? "" : "\\");
    search = dos64_find_first(search_path, DOS64_ATTR_DIRECTORY, &found);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &found) >= 0)
        if(found.info.attributes & DOS64_ATTR_DIRECTORY && strcmp(found.name, "."))
            entries_add(dirs, e->short_names && found.short_name[0] ? found.short_name : found.name, found.short_name);

    if(search >= 0) dos64_find_close(search);

    qsort(files->items, files->count, sizeof(char *), compare_entries);
    qsort(dirs->items, dirs->count, sizeof(char *), compare_entries);

    for(int d = 1; d <= 26; d++)
    {
        dos64_disk_info info;
        char            drive[8];

        if(dos64_ioctl(d, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) continue;

        snprintf(drive, sizeof(drive), "[-%c-]", 'A' + d - 1);
        entries_add(dirs, drive, "");
    }

    entries_show(e, files);
    entries_show(e, dirs);
}

/** Joins a directory and a name. */
static void join(char *out, size_t size, const char *directory, const char *name)
{ snprintf(out, size, "%s%s%s", directory, directory[strlen(directory) - 1] == '\\' ? "" : "\\", name); }

static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
}

/** @p path, a full path, in the screen's code page, each name the code page does not spell by its alias, as DIR does.
 */
static void listed_path(const editor *e, const char *path, char *out, size_t size)
{
    char short_path[PATH_SIZE], listed[PATH_SIZE];
    bool has_short = dos64_short_name(path, short_path, sizeof(short_path)) >= 0;

    shell_listed_path(path, has_short ? short_path : NULL, e->codepage, listed, sizeof(listed));
    screen_text(e, listed, out, size);
}

/** @p name, of a file in @p directory, in the screen's code page: by its alias where the code page does not spell it.
 */
static void listed_name(const editor *e, const char *directory, const char *name, char *out, size_t size)
{
    char path[PATH_SIZE], short_path[PATH_SIZE];

    join(path, sizeof(path), directory, name);

    const char *alias = name[0] && dos64_short_name(path, short_path, sizeof(short_path)) >= 0 ? short_path : NULL;
    const char *slash = alias ? strrchr(alias, '\\') : NULL;

    screen_text(e, shell_listed_name(name, slash ? slash + 1 : alias, e->codepage), out, size);
}

/**
 * The Open and Save As dialogs: a name, the files of the directory, its subdirectories and the drives. The path chosen
 * goes to @p out. With @p format, Save As's choice of encoding and line ending, which @p encoding and @p eol give and
 * receive.
 */
static bool browse(editor *e, const char *title, char *out, size_t size, const char *initial, bool format,
                   ed_encoding *encoding, ed_eol *eol)
{
    char    directory[PATH_SIZE], pattern[64] = "*.*", name[PATH_SIZE], shown[PATH_SIZE + 8];
    char    field[PATH_SIZE], field_shown[PATH_SIZE];  // The name as the field shows it, in the screen's code page.
    entries files = {0}, dirs = {0};
    bool    chosen = false;

    if(dos64_truename(".", directory, sizeof(directory)) < 0) snprintf(directory, sizeof(directory), "C:\\");

    snprintf(name, sizeof(name), "%s", initial ? initial : "");

    // An initial name with a directory: start there.
    if(initial && strrchr(initial, '\\'))
    {
        const char *slash = strrchr(initial, '\\');

        snprintf(directory, sizeof(directory), "%.*s", (int)(slash - initial + (slash == initial + 2)), initial);
        snprintf(name, sizeof(name), "%s", slash + 1);
    }

    for(;;)
    {
        list_directory(e, directory, pattern, &files, &dirs);
        listed_path(e, directory, shown, sizeof(shown));

        // The end of a long directory, from a whole character on.
        size_t start = 0, length = strlen(shown);

        while(length - start > 56) start += nls_is_lead_byte(e->codepage, (uint8_t)shown[start]) ? 2 : 1;

        memmove(shown, shown + start, length - start + 1);
        listed_name(e, directory, name, field, sizeof(field));
        memcpy(field_shown, field, sizeof(field));

        int         rows = format ? 22 : 19;  // The buttons below the lists, which end on row 14.
        tui_control c[16];
        unsigned    n = 0;

        memset(c, 0, sizeof(c));
        c[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "File &Name:"};
        c[n++] =
            (tui_control){.kind = TUI_FIELD, .row = 1, .column = 14, .width = 44, .text = field, .size = sizeof(field)};
        c[n++]         = (tui_control){.kind = TUI_LABEL, .row = 2, .column = 2, .label = shown};
        c[n++]         = (tui_control){.kind = TUI_LABEL, .row = 4, .column = 2, .label = "&Files"};
        c[n++]         = (tui_control){.kind = TUI_LIST, .row = 5, .column = 2, .width = 34, .height = 10};
        c[n - 1].items = (const char *const *)files.shown;
        c[n - 1].count = files.count;

        int files_list = (int)n - 1;

        c[n++]         = (tui_control){.kind = TUI_LABEL, .row = 4, .column = 38, .label = "&Dirs/Drives"};
        c[n++]         = (tui_control){.kind = TUI_LIST, .row = 5, .column = 38, .width = 20, .height = 10};
        c[n - 1].items = (const char *const *)dirs.shown;
        c[n - 1].count = dirs.count;

        int dirs_list = (int)n - 1, first_format = (int)n;

        if(format)
        {
            // The code page is the screen's, a double-byte one included, so its number is shown.
            const char *const        encodings[]   = {codepage_label(e), "UTF-&8", "UTF-8 + &BOM", "UTF-1&6"};
            static const int         enc_columns[] = {2, 21, 33, 51};
            static const char *const eols[]        = {"CR+LF (D&OS)", "LF (Uni&x)", "&CR"};
            int                      current       = *encoding >= ED_ENCODING_UTF16LE ? 3 : (int)*encoding;

            for(int i = 0; i < 4; i++)
                c[n++] = (tui_control){.kind    = TUI_RADIO,
                                       .row     = 16,
                                       .column  = enc_columns[i],
                                       .label   = encodings[i],
                                       .group   = 1,
                                       .checked = i == current};

            for(int i = 0; i < 3; i++)
                c[n++] = (tui_control){.kind    = TUI_RADIO,
                                       .row     = 17,
                                       .column  = 2 + i * 19,
                                       .label   = eols[i],
                                       .group   = 2,
                                       .checked = i == (int)*eol};
        }

        int buttons_row = rows - 4;

        c[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = buttons_row, .column = 16, .label = "OK", .id = 1, .is_default = true};
        c[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = buttons_row, .column = 30, .label = "Cancel", .id = 0, .is_cancel = true};

        tui_dialog dialog = {.title    = title,
                             .row      = -1,
                             .column   = -1,
                             .rows     = rows,
                             .columns  = 64,
                             .controls = c,
                             .count    = n,
                             .focus    = 1};

        if(tui_dialog_run(&e->screen, &dialog) != 1) break;

        // A name typed is in the code page; one not changed keeps its characters, those the code page lacks included.
        if(strcmp(field, field_shown)) utf8_text(e, field, name, sizeof(name));

        char target[PATH_SIZE];

        // Enter on a list: into the directory or drive, or the file.
        if(dialog.focus == dirs_list && dirs.count)
        {
            const char *item = dirs.items[c[dirs_list].selected];

            if(item[0] == '[' && item[1] == '-')
                snprintf(directory, sizeof(directory), "%c:\\", item[2]);
            else
            {
                join(target, sizeof(target), directory, item);

                if(dos64_truename(target, directory, sizeof(directory)) < 0) continue;
            }

            continue;
        }

        if(dialog.focus == files_list && files.count)
            snprintf(name, sizeof(name), "%s", files.items[c[files_list].selected]);

        if(!name[0]) continue;

        // A pattern filters the list; a directory or a drive is gone into.
        if(strpbrk(name, "*?"))
        {
            snprintf(pattern, sizeof(pattern), "%s", name);
            name[0] = '\0';
            continue;
        }

        if(isalpha((unsigned char)name[0]) && name[1] == ':' && !name[2])
        {
            snprintf(directory, sizeof(directory), "%c:\\", toupper((unsigned char)name[0]));
            name[0] = '\0';
            continue;
        }

        if(name[1] == ':' || name[0] == '\\')
            snprintf(target, sizeof(target), "%s", name);
        else
            join(target, sizeof(target), directory, name);

        if(is_directory(target))
        {
            dos64_truename(target, directory, sizeof(directory));
            name[0] = '\0';
            continue;
        }

        if(format)
        {
            for(int i = 0; i < 4; i++)
                if(c[first_format + i].checked) *encoding = i == 3 ? ED_ENCODING_UTF16LE : (ed_encoding)i;

            for(int i = 0; i < 3; i++)
                if(c[first_format + 4 + i].checked) *eol = (ed_eol)i;
        }

        snprintf(out, size, "%s", target);
        chosen = true;
        break;
    }

    entries_free(&files);
    entries_free(&dirs);
    return chosen;
}

void dialog_open(editor *e)
{
    char path[PATH_SIZE];

    if(browse(e, "Open", path, sizeof(path), NULL, false, NULL, NULL)) open_file(e, path);
}

bool dialog_save_as(editor *e, int index)
{
    document   *d = &e->documents[index];
    char        path[PATH_SIZE];
    ed_encoding encoding = d->buffer.encoding;
    ed_eol      eol      = d->buffer.eol;

    if(!browse(e, "Save As", path, sizeof(path), d->path[0] ? d->path : NULL, true, &encoding, &eol)) return false;

    FILE *existing = fopen(path, "rb");

    if(existing)
    {
        fclose(existing);

        if(tui_message(&e->screen, "Save As", "The file already exists.\nReplace it?", "&Yes|&No", false) != 0)
            return false;
    }

    ed_encoding was_encoding = d->buffer.encoding;
    ed_eol      was_eol      = d->buffer.eol;

    d->buffer.encoding = encoding;
    d->buffer.eol      = eol;

    if(save_document(e, index, path)) return true;

    d->buffer.encoding = was_encoding;
    d->buffer.eol      = was_eol;
    return false;
}

// ----- Search

/** The Find and Replace dialogs' common part; the button pressed. */
static int search_dialog(editor *e, bool replace)
{
    pane       *p = active_pane(e);
    document   *d = active_document(e);
    tui_control c[12];
    unsigned    n = 0;

    // The selection, or the word at the cursor, is what to find.
    if(has_selection(p))
    {
        ed_pos from, to;

        selection(p, &from, &to);

        if(from.line == to.line)
        {
            size_t length = to.offset - from.offset;

            if(length >= sizeof(e->find_text)) length = sizeof(e->find_text) - 1;

            memcpy(e->find_text, d->buffer.lines[from.line].text + from.offset, length);
            e->find_text[length] = '\0';
        }
    }

    memset(c, 0, sizeof(c));
    c[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Find &What:"};
    c[n++] = (tui_control){
        .kind = TUI_FIELD, .row = 1, .column = 16, .width = 40, .text = e->find_text, .size = sizeof(e->find_text)};

    if(replace)
    {
        c[n++] = (tui_control){.kind = TUI_LABEL, .row = 3, .column = 2, .label = "Re&place With:"};
        c[n++] = (tui_control){.kind   = TUI_FIELD,
                               .row    = 3,
                               .column = 16,
                               .width  = 40,
                               .text   = e->replace_text,
                               .size   = sizeof(e->replace_text)};
    }

    int row = replace ? 5 : 3, checks = (int)n;

    c[n++] = (tui_control){.kind    = TUI_CHECK,
                           .row     = row,
                           .column  = 2,
                           .label   = "&Match Upper/Lowercase",
                           .checked = e->find_flags & ED_FIND_CASE};
    c[n++] = (tui_control){
        .kind = TUI_CHECK, .row = row, .column = 30, .label = "Whole Wor&d", .checked = e->find_flags & ED_FIND_WORD};

    if(!replace)
        c[n++] = (tui_control){.kind    = TUI_CHECK,
                               .row     = row + 1,
                               .column  = 2,
                               .label   = "Search &Backward",
                               .checked = e->find_flags & ED_FIND_BACKWARD};

    if(replace)
    {
        c[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = row + 2, .column = 4, .label = "Find and &Verify", .id = 1, .is_default = true};
        c[n++] = (tui_control){.kind = TUI_BUTTON, .row = row + 2, .column = 26, .label = "&Change All", .id = 2};
        c[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = row + 2, .column = 42, .label = "Cancel", .id = 0, .is_cancel = true};
    }
    else
    {
        c[n++] =
            (tui_control){.kind = TUI_BUTTON, .row = row + 3, .column = 18, .label = "OK", .id = 1, .is_default = true};
        c[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = row + 3, .column = 30, .label = "Cancel", .id = 0, .is_cancel = true};
    }

    tui_dialog dialog = {.title    = replace ? "Replace" : "Find",
                         .row      = -1,
                         .column   = -1,
                         .rows     = replace ? 11 : 10,
                         .columns  = 60,
                         .controls = c,
                         .count    = n,
                         .focus    = 1};
    // The fields are in the screen's code page, as typed and shown; the text searched for is UTF-8.
    char       find[sizeof(e->find_text)], with[sizeof(e->replace_text)];

    screen_text(e, e->find_text, find, sizeof(find));
    screen_text(e, e->replace_text, with, sizeof(with));
    c[1].text = find;

    if(replace) c[3].text = with;

    char shown_find[sizeof(find)], shown_with[sizeof(with)];

    memcpy(shown_find, find, sizeof(find));
    memcpy(shown_with, with, sizeof(with));

    int pressed = tui_dialog_run(&e->screen, &dialog);

    // What was not changed keeps its characters, those the code page lacks included.
    if(strcmp(find, shown_find)) utf8_text(e, find, e->find_text, sizeof(e->find_text));
    if(replace && strcmp(with, shown_with)) utf8_text(e, with, e->replace_text, sizeof(e->replace_text));

    e->find_flags = (c[checks].checked ? ED_FIND_CASE : 0) | (c[checks + 1].checked ? ED_FIND_WORD : 0) |
                    (!replace && c[checks + 2].checked ? ED_FIND_BACKWARD : 0);
    return pressed;
}

void dialog_find(editor *e)
{
    if(search_dialog(e, false) == 1) find_next(e, false);
}

void dialog_replace(editor *e)
{
    int       pressed = search_dialog(e, true);
    document *d       = active_document(e);
    pane     *p       = active_pane(e);
    char      text[64];

    if(pressed <= 0 || !e->find_text[0]) return;

    if(d->read_only)
    {
        show_message(e, "This document is read-only.", false);
        return;
    }

    if(pressed == 2)
    {
        long count = ed_replace_all(&d->buffer, e->find_text, e->replace_text, e->find_flags);

        document_changed(e, d, 0);
        p->anchor = p->cursor = (ed_pos){0, 0};
        keep_visible(e, p);
        snprintf(text, sizeof(text), count > 0 ? "%ld occurrences changed." : "Match not found.", count);
        show_message(e, text, false);
        return;
    }

    // Each match shown, and changed or not.
    ed_pos at      = p->cursor, start, end;
    long   count   = 0;
    bool   wrapped = false;
    ed_pos first   = at;

    while(ed_find(&d->buffer, e->find_text, at, e->find_flags, &start, &end) ||
          (!wrapped && (wrapped = true) &&
           ed_find(&d->buffer, e->find_text, (ed_pos){0, 0}, e->find_flags, &start, &end) &&
           ed_pos_compare(start, first) < 0))
    {
        if(wrapped && ed_pos_compare(start, first) >= 0) break;

        p->anchor = start;
        p->cursor = end;
        keep_visible(e, p);
        redraw(e);

        int answer = tui_message(&e->screen, "Replace", "Change this occurrence?", "&Change|&Skip|Cancel", false);

        if(answer == 2 || answer < 0) break;

        if(answer == 0)
        {
            ed_group_begin(&d->buffer);
            ed_delete(&d->buffer, start, end);
            ed_insert(&d->buffer, start, e->replace_text, strlen(e->replace_text), &at);
            ed_group_end(&d->buffer);
            document_changed(e, d, start.line);
            count++;

            // Changes before the place the search started move it.
            if(start.line == first.line && start.offset < first.offset)
                first.offset += strlen(e->replace_text) - (end.offset - start.offset);
        }
        else
            at = end;
    }

    p->anchor = p->cursor;
    snprintf(text, sizeof(text), "%ld occurrences changed.", count);
    show_message(e, text, false);
}

void dialog_go_to(editor *e)
{
    char        number[16] = "";
    tui_control c[4]       = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Line number:"},
        {.kind = TUI_FIELD, .row = 1, .column = 16, .width = 12, .text = number, .size = sizeof(number)},
        {.kind = TUI_BUTTON, .row = 3, .column = 6, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 3, .column = 18, .label = "Cancel", .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = "Go to Line",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 7,
                         .columns  = 34,
                         .controls = c,
                         .count    = 4,
                         .focus    = 1};

    if(tui_dialog_run(&e->screen, &dialog) == 1 && atol(number) > 0) go_to_line(e, (size_t)atol(number) - 1);
}

// ----- Options

void dialog_settings(editor *e)
{
    char        tab[8];
    tui_control c[16];
    unsigned    n = 0;

    snprintf(tab, sizeof(tab), "%u", e->tab);
    memset(c, 0, sizeof(c));
    c[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Tab Stops:"};
    c[n++] = (tui_control){.kind = TUI_FIELD, .row = 1, .column = 14, .width = 4, .text = tab, .size = sizeof(tab)};
    c[n++] = (tui_control){.kind    = TUI_CHECK,
                           .row     = 2,
                           .column  = 2,
                           .label   = "Tab key inserts tab &characters",
                           .checked = e->insert_tabs};
    c[n++] = (tui_control){
        .kind = TUI_CHECK, .row = 3, .column = 2, .label = "Syntax &highlighting", .checked = e->highlight};
    c[n++] = (tui_control){.kind = TUI_LABEL, .row = 5, .column = 2, .label = "New files:"};

    static const char *const eols[]      = {"CR+LF (&DOS)", "LF (&Unix)", "C&R"};
    const char *const        encodings[] = {codepage_label(e), "UTF-&8", "UTF-8 + &BOM"};

    for(int i = 0; i < 3; i++)
        c[n++] = (tui_control){.kind    = TUI_RADIO,
                               .row     = 6,
                               .column  = 4 + i * 18,
                               .label   = eols[i],
                               .group   = 1,
                               .checked = (int)e->new_eol == i};

    for(int i = 0; i < 3; i++)
        c[n++] = (tui_control){.kind    = TUI_RADIO,
                               .row     = 7,
                               .column  = 4 + i * 18,
                               .label   = encodings[i],
                               .group   = 2,
                               .checked = (int)e->new_encoding == i};

    c[n++] = (tui_control){.kind = TUI_BUTTON, .row = 9, .column = 14, .label = "OK", .id = 1, .is_default = true};
    c[n++] = (tui_control){.kind = TUI_BUTTON, .row = 9, .column = 26, .label = "Cancel", .id = 0, .is_cancel = true};

    tui_dialog dialog = {
        .title = "Settings", .row = -1, .column = -1, .rows = 13, .columns = 62, .controls = c, .count = n, .focus = 1};

    if(tui_dialog_run(&e->screen, &dialog) != 1) return;

    if(atoi(tab) >= 1 && atoi(tab) <= 64) e->tab = (unsigned)atoi(tab);

    e->insert_tabs = c[2].checked;
    e->highlight   = c[3].checked;

    for(int i = 0; i < 3; i++)
    {
        if(c[5 + i].checked) e->new_eol = (ed_eol)i;
        if(c[8 + i].checked) e->new_encoding = (ed_encoding)i;
    }

    save_settings(e);
}

void dialog_colours(editor *e)
{
    // EDIT's own parts, then the syntax's, named as RBASIC's Display dialog names them (D329).
    const char *items[COLOUR_COUNT] = {"Normal text", "Selected text", "Window frame", "Scroll bars"};

    for(int i = COLOUR_SYNTAX; i < COLOUR_COUNT; i++) items[i] = tui_syntax_names[i - COLOUR_SYNTAX];

    static const char *const names[16] = {
        "Black",     "Blue",       "Green",       "Cyan",       "Red",       "Magenta",       "Brown",  "Light Gray",
        "Dark Gray", "Light Blue", "Light Green", "Light Cyan", "Light Red", "Light Magenta", "Yellow", "White"};
    int item = 0;

    for(;;)
    {
        tui_control c[9] = {
            {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Item:"},
            {.kind     = TUI_LIST,
             .row      = 2,
             .column   = 2,
             .width    = 18,
             .height   = 16,
             .items    = items,
             .count    = COLOUR_COUNT,
             .selected = item},
            {.kind = TUI_LABEL, .row = 1, .column = 22, .label = "&Foreground:"},
            {.kind     = TUI_LIST,
             .row      = 2,
             .column   = 22,
             .width    = 17,
             .height   = 16,
             .items    = names,
             .count    = 16,
             .selected = e->colours[item] & 15},
            {.kind = TUI_LABEL, .row = 1, .column = 41, .label = "&Background:"},
            {.kind     = TUI_LIST,
             .row      = 2,
             .column   = 41,
             .width    = 17,
             .height   = 10,
             .items    = names,
             .count    = 8,
             .selected = e->colours[item] >> 4 & 7},
            {.kind = TUI_BUTTON, .row = 19, .column = 4, .label = "&Set", .id = 1, .is_default = true},
            {.kind = TUI_BUTTON, .row = 19, .column = 16, .label = "&Defaults", .id = 2},
            {.kind = TUI_BUTTON, .row = 19, .column = 32, .label = "Close", .id = 0, .is_cancel = true},
        };
        tui_dialog dialog  = {.title    = "Colors",
                              .row      = -1,
                              .column   = -1,
                              .rows     = 22,
                              .columns  = 62,
                              .controls = c,
                              .count    = 9,
                              .focus    = 1};
        int        pressed = tui_dialog_run(&e->screen, &dialog);

        if(pressed <= 0) break;

        // A new item picked: its colours are shown; Set on the same item changes them.
        if(pressed == 1 && c[1].selected != item)
        {
            item = c[1].selected;
            continue;
        }

        if(pressed == 1)
            e->colours[item] = (uint8_t)(c[5].selected << 4 | c[3].selected);
        else
            default_colours(e->mono, e->colours);

        save_settings(e);
        redraw(e);
    }
}

// ----- Printing

void dialog_print(editor *e)
{
    pane       *p          = active_pane(e);
    document   *d          = active_document(e);
    char        device[64] = "PRN";
    tui_control c[6]       = {
        {.kind     = TUI_RADIO,
         .row      = 1,
         .column   = 2,
         .label    = "&Selected Text Only",
         .group    = 1,
         .checked  = has_selection(p),
         .disabled = !has_selection(p)},
        {.kind    = TUI_RADIO,
         .row     = 2,
         .column  = 2,
         .label   = "&Complete Document",
         .group   = 1,
         .checked = !has_selection(p)},
        {.kind = TUI_LABEL, .row = 4, .column = 2, .label = "&Printer:"},
        {.kind = TUI_FIELD, .row = 4, .column = 12, .width = 20, .text = device, .size = sizeof(device)},
        {.kind = TUI_BUTTON, .row = 6, .column = 6, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 6, .column = 18, .label = "Cancel", .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {
        .title = "Print", .row = -1, .column = -1, .rows = 10, .columns = 38, .controls = c, .count = 6, .focus = 1};

    if(tui_dialog_run(&e->screen, &dialog) != 1) return;

    ed_pos from = {0, 0}, to = {d->buffer.count - 1, d->buffer.lines[d->buffer.count - 1].length};

    if(c[0].checked) selection(p, &from, &to);

    // The text in the screen's code page, with DOS line endings and a form feed after it.
    size_t length;
    char  *text = ed_text(&d->buffer, from, to, &length);
    FILE  *out  = text ? fopen(device, "wb") : NULL;
    bool   ok   = out != NULL;

    for(size_t i = 0; ok && i < length;)
    {
        uint32_t ch;
        size_t   n = nls_utf8_decode(text + i, length - i, &ch);
        char     bytes[2];

        if(!n)
        {
            ch = (uint8_t)text[i];
            n  = 1;
        }

        i += n;

        if(ch == '\n')
            ok = fputs("\r\n", out) >= 0;
        else
        {
            // In the code page, a double-byte one's pairs included.
            size_t count = ch < 0x80 ? (bytes[0] = (char)ch, 1) : nls_codepage_encode(e->codepage, NULL, ch, bytes);

            if(!count) bytes[count++] = '?';

            ok = fwrite(bytes, 1, count, out) == count;
        }
    }

    if(ok) ok = fputs("\r\n\f", out) >= 0;
    if(out && fclose(out) != 0) ok = false;

    free(text);

    if(!ok) show_message(e, "The document cannot be printed: the printer is not ready, or there is none.", true);
}

// ----- Help

static const char getting_started[] = "Welcome to the DOS64 Editor.\n"
                                      "\n"
                                      "Press Alt, or F10, to reach the menus, and the letters shown to\n"
                                      "choose from them; Esc leaves them. File opens, saves and prints\n"
                                      "documents, up to nine at a time: View lists them, and Alt with a\n"
                                      "digit shows one. View also splits the screen into two windows.\n"
                                      "\n"
                                      "EDIT reads DOS text and Unix text, in the code page or in UTF-8\n"
                                      "or UTF-16, and writes them back as they were; Save As changes\n"
                                      "both. The status bar shows what the document is.\n"
                                      "\n"
                                      "Syntax highlighting comes from the definitions in the SYNTAX\n"
                                      "directory beside EDIT.EXE: add a .SYN file there for another\n"
                                      "language. Options sets the tab stops, the colours and what new\n"
                                      "files are, and EDIT keeps them in EDIT.INI.\n"
                                      "\n"
                                      "EDIT [/B] [/H] [/R] [/S] [/nnn] [file...]\n"
                                      "  /B  monochrome    /H  most lines     /R  read-only\n"
                                      "  /S  short names   /nnn  cut lines at nnn characters";

static const char keyboard[] = "Moving                       Selecting and editing\n"
                               "Arrows      a character/line Shift+arrows   select\n"
                               "Ctrl+Left   word left        Shift+Del      cut\n"
                               "Ctrl+Right  word right       Ctrl+Ins       copy\n"
                               "Home/End    line start/end   Shift+Ins      paste\n"
                               "PgUp/PgDn   page up/down     Del            delete\n"
                               "Ctrl+Home   document start   Ctrl+Y         delete line\n"
                               "Ctrl+End    document end     Ctrl+T         delete word\n"
                               "Ctrl+Up/Dn  scroll a line    Ctrl+Q Y       delete to line end\n"
                               "Ctrl+PgUp   scroll left      Ctrl+N         insert a line\n"
                               "Ctrl+PgDn   scroll right     Ctrl+P x       type x as it is\n"
                               "Ctrl+Q S/D  line start/end   Tab/Shift+Tab  indent/unindent\n"
                               "Ctrl+Q R/C  start/end        Ins or Ctrl+V  insert/overwrite\n"
                               "Ctrl+Q E/X  window top/end   Ctrl+Z         undo\n"
                               "Ctrl+K 0-3  set bookmark     Ctrl+Shift+Z   redo\n"
                               "Ctrl+Q 0-3  go to bookmark\n"
                               "\n"
                               "Searching                    Windows\n"
                               "Ctrl+Q F    find             F6             next window\n"
                               "Ctrl+Q A    replace          Ctrl+F6        split\n"
                               "F3, Ctrl+L  find again       Ctrl+F4        close window\n"
                               "                             Ctrl+F8        size windows\n"
                               "                             Alt+1 to 9     show document\n"
                               "\n"
                               "WordStar's Ctrl+E, X, S, D, A, F, R, C, W and G move and delete\n"
                               "as they always have.";

void dialog_help(editor *e, int topic)
{
    if(topic == 2)
    {
        char text[160];

        snprintf(text, sizeof(text), "DOS64 Editor\n\n%d syntax definitions loaded.", e->syntax_count);
        tui_message(&e->screen, "About", text, "OK", false);
        return;
    }

    // The text as a list of lines, to scroll through.
    const char *source    = topic == 0 ? getting_started : keyboard;
    char       *copy_text = strdup(source);
    char       *lines[64];
    unsigned    count = 0;

    for(char *line = copy_text; line && count < 64;)
    {
        char *nl = strchr(line, '\n');

        if(nl) *nl = '\0';

        lines[count++] = line;
        line           = nl ? nl + 1 : NULL;
    }

    tui_control c[2] = {0};

    c[0]            = (tui_control){.kind = TUI_LIST, .row = 1, .column = 1, .width = 70, .height = 16};
    c[0].items      = (const char *const *)lines;
    c[0].count      = count;
    c[1]            = (tui_control){.kind = TUI_BUTTON, .row = 18, .column = 31, .label = "OK", .id = 1};
    c[1].is_default = c[1].is_cancel = true;
    tui_dialog dialog                = {.title    = topic == 0 ? "Getting Started" : "Keyboard",
                                        .row      = -1,
                                        .column   = -1,
                                        .rows     = 22,
                                        .columns  = 74,
                                        .controls = c,
                                        .count    = 2};

    tui_dialog_run(&e->screen, &dialog);
    free(copy_text);
}
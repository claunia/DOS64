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
 * @brief QBasic's dialogs and the program's files: Open, Save As, Print, Find, Change, SUBs, New SUB, Display.
 *
 * Each dialog has the place, size, words and layout QBasic 1.1's had, measured from its screen: fields in frames of
 * their own, a line across above the buttons, "< OK >" buttons, and the status line of dialogs. Message boxes are
 * QBasic's: the text two blanks from each side at least, the buttons below a line, centred on the screen unless that
 * hides the cursor's line, at the bottom then.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/encoding.h>
#include <shell/listing.h>

#include "check/check.h"
#include "comp/comp.h"
#include "ide/ide.h"

#define DIALOG_KEYS " F1=Help   Enter=Execute   Esc=Cancel   Tab=Next Field   Arrow=Next Item"

/* ---- The parts of QBasic's dialogs that lib/tui's do not draw --------------------------------------------------- */

typedef struct
{
    int row, column, rows, columns;
} box;

/** What a canvas at the dialog's first inside cell draws: the fields' frames, lines across, and texts. */
typedef struct
{
    box         boxes[4];
    int         nboxes;
    int         lines[2];  ///< Rows of lines across the dialog.
    int         nlines;
    const char *texts[4];
    int         text_row[4], text_column[4];
    int         ntexts;
    void (*extra)(tui_screen *screen, int row, int column, void *context);
    void *extra_context;
} decor;

static void paint_decor(tui_screen *s, int row, int column, int width, int height, void *context)
{
    const decor *d = context;
    uint8_t      a = s->theme->dialog;

    (void)height;

    for(int i = 0; i < d->nboxes; i++)
        tui_frame(s,
                  (tui_rect){row + d->boxes[i].row, column + d->boxes[i].column, d->boxes[i].rows, d->boxes[i].columns},
                  a, false, NULL, 0);

    for(int i = 0; i < d->nlines; i++)
    {
        int r = row + d->lines[i];

        tui_put(s, r, column - 1, tui_line(s, 0xC3), a);

        for(int c = 0; c < width; c++) tui_put(s, r, column + c, tui_line(s, 0xC4), a);

        tui_put(s, r, column + width, tui_line(s, 0xB4), a);
    }

    for(int i = 0; i < d->ntexts; i++)
        tui_text(s, row + d->text_row[i], column + d->text_column[i], width, d->texts[i], a, false);

    if(d->extra) d->extra(s, row, column, d->extra_context);
}

static tui_control canvas(decor *d, int rows, int columns)
{
    return (tui_control){.kind    = TUI_CANVAS,
                         .row     = 0,
                         .column  = 0,
                         .width   = columns,
                         .height  = rows,
                         .paint   = paint_decor,
                         .context = d};
}

static tui_control button(int row, int column, const char *label, int id)
{ return (tui_control){.kind = TUI_BUTTON, .row = row, .column = column, .label = label, .id = id}; }

static tui_control field(int row, int column, int width, char *text, size_t size)
{
    return (tui_control){.kind       = TUI_FIELD,
                         .row        = row,
                         .column     = column,
                         .width      = width,
                         .text       = text,
                         .size       = size,
                         .select_all = true};
}

/** Runs a dialog with the dialogs' status line. */
static int run(ide *e, tui_dialog *d)
{
    ide_status(e, DIALOG_KEYS);
    return tui_dialog_run(&e->screen, d);
}

/** A dialog's Help: RBASIC's help is on the language; the dialogs are told of in its manual. */
static void no_help(ide *e)
{ ide_message(e, "RBASIC's manual tells of this dialog box,\nin its chapter on the environment.", "OK"); }

/* ---- Message boxes ---------------------------------------------------------------------------------------------- */

/** A button's width in a message box: eight cells for the short ones, as "<  OK  >", "< Yes >" and "<Cancel>". */
static int message_button_width(const char *label)
{
    int len = tui_label_width(label);

    return len >= 6 ? len + 2 : len + 2 + (6 - len) / 2 * 2;
}

int ide_message(ide *e, const char *text, const char *buttons)
{
    char        labels[4][24], hot[4][26], lines[6][96];
    int         nlabels = 0, nlines = 0, width = 0, row_width = 0;
    tui_control c[12];
    decor       d = {0};

    for(const char *p = text; *p && nlines < 6;)
    {
        size_t n = strcspn(p, "\n");

        snprintf(lines[nlines], sizeof(lines[0]), "%.*s", (int)(n < 90 ? n : 90), p);

        if((int)strlen(lines[nlines]) + 4 > width) width = (int)strlen(lines[nlines]) + 4;

        nlines++;
        p += n + (p[n] == '\n');
    }

    for(const char *p = buttons; *p && nlabels < 4;)
    {
        size_t n = strcspn(p, "|");

        snprintf(labels[nlabels], sizeof(labels[0]), "%.*s", (int)n, p);
        // Each button's first letter is its key, as QBasic's: N for No in "Save it now?".
        snprintf(hot[nlabels], sizeof(hot[0]), "&%s", labels[nlabels]);
        row_width += message_button_width(labels[nlabels]) + (nlabels ? 3 : 0);
        nlabels++;
        p += n + (p[n] == '|');
    }

    if(row_width + 4 > width) width = row_width + 4;

    int rows = 6 + nlines, n = 0;

    memset(c, 0, sizeof(c));
    c[n++] = canvas(&d, rows - 2, width);

    for(int i = 0; i < nlines; i++)
    {
        d.texts[d.ntexts]       = lines[i];
        d.text_row[d.ntexts]    = 1 + i;
        d.text_column[d.ntexts] = (width - (int)strlen(lines[i])) / 2;
        d.ntexts++;
    }

    d.lines[d.nlines++] = nlines + 2;

    int column = (width - row_width) / 2;

    for(int i = 0; i < nlabels; i++)
    {
        c[n]            = button(nlines + 3, column, hot[i], i);
        c[n].width      = message_button_width(labels[i]);
        c[n].is_default = i == 0;
        // Esc is Cancel, or the first button where there is none, as QBasic's OK.
        c[n].is_cancel  = strstr(buttons, "Cancel") ? !strcmp(labels[i], "Cancel") : i == 0;
        column += c[n].width + 3;
        n++;
    }

    // Centred, unless that hides the cursor's line: at the bottom then, as QBasic does.
    int screen_rows = (int)e->screen.rows, top = (screen_rows - rows) / 2;
    int cursor_row =
        ide_window_active(e)->top + 1 + (int)(ide_window_active(e)->view.cursor.line - ide_window_active(e)->view.top);

    if(cursor_row >= top && cursor_row < top + rows + 1) top = screen_rows - 1 - rows;

    tui_dialog dialog = {
        .row = top, .column = -1, .rows = rows, .columns = width + 2, .controls = c, .count = (unsigned)n, .focus = 1};

    for(;;)
    {
        int pressed = run(e, &dialog);

        if(pressed == TUI_DIALOG_ESCAPE) return -1;

        // Help: the message's help in the help window, the message box gone, as QBasic shows it.
        if(!strcmp(labels[pressed], "Help"))
        {
            ide_help_for_message(e, lines[0]);
            return -1;
        }

        if(!strcmp(labels[pressed], "Cancel")) return -1;

        return pressed;
    }
}

void ide_about(ide *e)
{
    ide_message(e,
                "Claunia's Rapid BASIC\n"
                "A clone of QBasic 1.1 for DOS64\n"
                "Copyright (C) 2026 Natalia Portillo",
                "OK");
}

/* ---- Files ------------------------------------------------------------------------------------------------------ */

#define MAX_ENTRIES 512

/** A file's or a directory's name, in UTF-8, and as the list shows it. */
typedef struct
{
    char *name;
    char *shown;  ///< In the screen's code page: by its 8.3 alias where the code page does not spell the name.
} entry;

typedef struct
{
    entry       items[MAX_ENTRIES];
    const char *shown[MAX_ENTRIES];  ///< The names the list shows, in order.
    unsigned    count;
} entries;

/**
 * @p text, UTF-8, in the screen's code page, which the cells hold; a character the code page lacks as ?, though names
 * come here by their aliases where the code page does not spell them.
 */
void ide_screen_text(const char *text, char *out, size_t size)
{
    const nls_codepage *codepage = shell_listing_codepage();
    size_t              n = 0, length = strlen(text);

    if(!size) return;

    for(size_t i = 0; i < length;)
    {
        char   bytes[2];
        size_t count = 1, used = text[i] & 0x80
                                     ? nls_codepage_encode_utf8(codepage, NULL, text + i, length - i, bytes, &count)
                                     : (bytes[0] = text[i], 1);

        if(!used)
        {
            uint32_t ignored;

            used     = nls_utf8_decode(text + i, length - i, &ignored);
            used     = used ? used : 1;
            bytes[0] = '?';
            count    = 1;
        }

        if(n + count >= size) break;

        memcpy(out + n, bytes, count);
        n += count;
        i += used;
    }

    out[n] = '\0';
}

static void entries_free(entries *list)
{
    for(unsigned i = 0; i < list->count; i++)
    {
        free(list->items[i].name);
        free(list->items[i].shown);
    }

    list->count = 0;
}

/** Adds @p text, shown as @p listed, its name as listings show it (a drive's alone, as it is). */
static void entries_add(entries *list, const char *text, const char *listed)
{
    if(list->count >= MAX_ENTRIES) return;

    size_t n     = strlen(text) + 1;
    char  *copy  = malloc(n);
    char  *shown = malloc(strlen(listed) + 1);

    if(!copy || !shown)
    {
        free(copy);
        free(shown);
        return;
    }

    memcpy(copy, text, n);
    ide_screen_text(listed, shown, strlen(listed) + 1);
    list->items[list->count++] = (entry){copy, shown};
}

static int compare_entries(const void *a, const void *b)
{ return dos64_stricmp(((const entry *)a)->name, ((const entry *)b)->name); }

/** The names the list shows, once the entries are sorted. */
static void entries_show(entries *list)
{
    for(unsigned i = 0; i < list->count; i++) list->shown[i] = list->items[i].shown;
}

static void join(char *out, size_t size, const char *directory, const char *name)
{ snprintf(out, size, "%s%s%s", directory, directory[strlen(directory) - 1] == '\\' ? "" : "\\", name); }

static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
}

/** The files of @p directory that match @p pattern, its subdirectories, and the drives, as QBasic lists them. */
static void list_directory(const char *directory, const char *pattern, entries *files, entries *dirs)
{
    char            search_path[IDE_PATH + 8];
    dos64_find_data found;

    entries_free(files);
    entries_free(dirs);
    join(search_path, sizeof(search_path), directory, pattern);

    int64_t search = dos64_find_first(search_path, 0, &found);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &found) >= 0)
        if(!(found.info.attributes & DOS64_ATTR_DIRECTORY)) entries_add(files, found.name, shell_list_entry(&found));

    if(search >= 0) dos64_find_close(search);

    join(search_path, sizeof(search_path), directory, "*.*");
    search = dos64_find_first(search_path, DOS64_ATTR_DIRECTORY, &found);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &found) >= 0)
        if((found.info.attributes & DOS64_ATTR_DIRECTORY) && strcmp(found.name, "."))
            entries_add(dirs, found.name, shell_list_entry(&found));

    if(search >= 0) dos64_find_close(search);

    qsort(files->items, files->count, sizeof(entry), compare_entries);
    qsort(dirs->items, dirs->count, sizeof(entry), compare_entries);

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info info;
        char            name[8];

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) continue;

        snprintf(name, sizeof(name), "[-%c-]", 'A' + drive - 1);
        entries_add(dirs, name, name);
    }

    entries_show(files);
    entries_show(dirs);
}

/**
 * QBasic's Open and Save As: a name in its frame, the directory, the files (Open only) and the directories and drives.
 * The path chosen goes to @p out.
 */
static bool browse(ide *e, bool open, char *out, size_t size)
{
    char    directory[IDE_PATH], name[IDE_PATH], shown_dir[64], pattern[64] = "*.BAS";
    char    field_text[IDE_PATH], field_shown[IDE_PATH];  // The name as the field shows it, in the screen's code page.
    entries files = {0}, dirs = {0};
    bool    chosen = false;

    if(dos64_truename(".", directory, sizeof(directory)) < 0) snprintf(directory, sizeof(directory), "C:\\");

    snprintf(name, sizeof(name), "%s", open ? pattern : "");

    if(!open && e->path[0])
    {
        const char *slash = strrchr(e->path, '\\');

        snprintf(directory, sizeof(directory), "%.*s", (int)(slash - e->path + (slash == e->path + 2)), e->path);
        snprintf(name, sizeof(name), "%s", slash + 1);
    }

    for(;;)
    {
        list_directory(directory, pattern, &files, &dirs);

        // The directory and the name as listings show them: names the code page does not spell by their aliases.
        char listed[IDE_PATH * 4], shown[IDE_PATH * 2], path[IDE_PATH * 2], alias[IDE_PATH];

        ide_screen_text(shell_list_full_path(directory, listed, sizeof(listed)), shown, sizeof(shown));

        size_t len = strlen(shown);

        snprintf(shown_dir, sizeof(shown_dir), "%s", len > 60 ? shown + len - 60 : shown);
        join(path, sizeof(path), directory, name);

        const char *short_path =
            name[0] && dos64_short_name(path, alias, sizeof(alias)) >= 0 ? strrchr(alias, '\\') : NULL;

        ide_screen_text(shell_listed_name(name, short_path ? short_path + 1 : NULL, shell_listing_codepage()),
                        field_text, sizeof(field_text));
        memcpy(field_shown, field_text, sizeof(field_text));

        tui_control c[12];
        decor       d = {0};
        int         n = 0, files_list = -1, dirs_list;

        memset(c, 0, sizeof(c));

        if(open)
        {
            // 67 columns by 20 rows, from row 3 and column 7.
            d.boxes[d.nboxes++] = (box){0, 12, 3, 52};
            d.lines[d.nlines++] = 16;
            c[n++]              = canvas(&d, 18, 65);
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 1, .label = "File &Name:"};
            c[n++]              = field(1, 13, 50, field_text, sizeof(field_text));
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 3, .column = 1, .label = shown_dir};
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 4, .column = 21, .label = "&Files"};
            c[n]                = (tui_control){.kind = TUI_LIST, .row = 5, .column = 1, .width = 45, .height = 10};
            c[n].items          = files.shown;
            c[n].count          = files.count;
            files_list          = n++;
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 4, .column = 48, .label = "&Dirs/Drives"};
            c[n]                = (tui_control){.kind = TUI_LIST, .row = 5, .column = 48, .width = 16, .height = 10};
            dirs_list           = n++;
            c[n]                = button(17, 10, "OK", 1);
            c[n++].is_default   = true;
            c[n]                = button(17, 24, "Cancel", 0);
            c[n++].is_cancel    = true;
            c[n++]              = button(17, 44, "Help", 2);
        }
        else
        {
            // 42 columns by 18 rows, from row 4 and column 19.
            d.boxes[d.nboxes++] = (box){0, 11, 3, 27};
            d.lines[d.nlines++] = 14;
            c[n++]              = canvas(&d, 16, 40);
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 1, .label = "File &Name:"};
            c[n++]              = field(1, 12, 25, field_text, sizeof(field_text));
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 3, .column = 1, .label = shown_dir};
            c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 4, .column = 14, .label = "&Dirs/Drives"};
            c[n]                = (tui_control){.kind = TUI_LIST, .row = 5, .column = 11, .width = 16, .height = 9};
            dirs_list           = n++;
            c[n]                = button(15, 6, "OK", 1);
            c[n++].is_default   = true;
            c[n]                = button(15, 16, "Cancel", 0);
            c[n++].is_cancel    = true;
            c[n++]              = button(15, 32, "Help", 2);
        }

        c[dirs_list].items = dirs.shown;
        c[dirs_list].count = dirs.count;

        tui_dialog dialog  = {.title    = open ? "Open" : "Save As",
                              .row      = open ? 2 : 3,
                              .column   = open ? 6 : 18,
                              .rows     = open ? 20 : 18,
                              .columns  = open ? 67 : 42,
                              .controls = c,
                              .count    = (unsigned)n,
                              .focus    = 2};
        int        pressed = run(e, &dialog);

        if(pressed == 2)
        {
            no_help(e);
            continue;
        }

        if(pressed != 1) break;

        // A name typed is in the code page; one not changed keeps its characters, those the code page lacks included.
        if(strcmp(field_text, field_shown))
            nls_codepage_to_utf8(shell_listing_codepage(), field_text, strlen(field_text), name, sizeof(name));

        char target[IDE_PATH * 2];

        if(dialog.focus == dirs_list && dirs.count)
        {
            const char *item = dirs.items[c[dirs_list].selected].name;

            if(item[0] == '[' && item[1] == '-')
                snprintf(directory, sizeof(directory), "%c:\\", item[2]);
            else
            {
                join(target, sizeof(target), directory, item);
                dos64_truename(target, directory, sizeof(directory));
            }

            continue;
        }

        if(files_list >= 0 && dialog.focus == files_list && files.count)
            snprintf(name, sizeof(name), "%s", files.items[c[files_list].selected].name);

        if(!name[0]) continue;

        if(strpbrk(name, "*?"))
        {
            snprintf(pattern, sizeof(pattern), "%s", name);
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
            snprintf(name, sizeof(name), "%s", open ? pattern : "");
            continue;
        }

        // A name without an extension is a .BAS file, as QBasic takes it.
        const char *base = strrchr(target, '\\');

        if(!strchr(base ? base : target, '.'))
            snprintf(target + strlen(target), sizeof(target) - strlen(target), ".BAS");

        snprintf(out, size, "%s", target);
        chosen = true;
        break;
    }

    entries_free(&files);
    entries_free(&dirs);
    return chosen;
}

/** Shows QBasic's message for a file that could not be read or written. */
static void file_error(ide *e, int64_t err)
{
    (void)err;
    ide_message(e, "Path/File access error", "OK|Help");
}

rbf_program *ide_read_program(const char *path, int *err)
{
    FILE *f = fopen(path, "rb");

    *err = RB_ERR_FILE_NOT_FOUND;

    if(!f) return NULL;

    char  *text = NULL;
    size_t size = 0, cap = 0;

    *err = RB_ERR_OUT_OF_MEMORY;

    for(;;)
    {
        if(size == cap)
        {
            char *more = realloc(text, cap = cap ? cap * 2 : 16384);

            if(!more)
            {
                free(text);
                fclose(f);
                return NULL;
            }

            text = more;
        }

        size_t got = fread(text + size, 1, cap - size, f);

        if(!got) break;

        size += got;
    }

    fclose(f);

    rbf_program *prog = rbf_program_new();

    if(!prog || !rbf_program_load(prog, text, size))
    {
        free(text);
        rbf_program_free(prog);
        return NULL;
    }

    free(text);
    *err = RB_OK;
    return prog;
}

void ide_take_program(ide *e, rbf_program *prog, const char *path)
{
    rbf_program_free(e->doc.prog);
    e->doc.prog     = prog;
    e->doc.modified = false;
    e->doc.generation++;
    e->nviews        = 1;
    e->active        = 0;
    e->zoomed        = false;
    e->current.shown = false;
    e->error.shown   = false;
    rbe_view_init(&e->views[0].view, &e->doc, prog->procs[0]);

    if(dos64_truename(path, e->path, sizeof(e->path)) < 0) snprintf(e->path, sizeof(e->path), "%s", path);
}

bool ide_load(ide *e, const char *path)
{
    int          err;
    rbf_program *prog = ide_read_program(path, &err);

    if(!prog)
    {
        ide_message(e, err == RB_ERR_FILE_NOT_FOUND ? "File not found" : "Out of memory", "OK|Help");
        return false;
    }

    ide_run_end(e);
    ide_take_program(e, prog, path);
    return true;
}

void ide_new_program(ide *e)
{
    rbf_program *prog = rbf_program_new();

    if(!prog) return;

    ide_run_end(e);
    rbf_program_free(e->doc.prog);
    e->doc.prog     = prog;
    e->doc.modified = false;
    e->doc.generation++;
    e->path[0]       = '\0';
    e->nviews        = 1;
    e->active        = 0;
    e->zoomed        = false;
    e->current.shown = false;
    rbe_view_init(&e->views[0].view, &e->doc, prog->procs[0]);
}

bool ide_open(ide *e)
{
    char path[IDE_PATH];

    if(!ide_ask_save(e) || !browse(e, true, path, sizeof(path))) return false;

    return ide_load(e, path);
}

/** Writes the program to @p path as QBasic saves it. */
static bool write_program(ide *e, const char *path)
{
    if(!ide_commit_all(e)) return false;

    size_t len  = 0;
    char  *text = rbf_program_save(e->doc.prog, &len);

    if(!text)
    {
        ide_message(e, "Out of memory", "OK|Help");
        return false;
    }

    FILE *f  = fopen(path, "wb");
    bool  ok = f && fwrite(text, 1, len, f) == len;

    if(f && fclose(f) != 0) ok = false;

    free(text);

    if(!ok)
    {
        file_error(e, 0);
        return false;
    }

    if(dos64_truename(path, e->path, sizeof(e->path)) < 0) snprintf(e->path, sizeof(e->path), "%s", path);

    e->doc.modified = false;
    return true;
}

bool ide_save_as(ide *e)
{
    char path[IDE_PATH];

    if(!browse(e, false, path, sizeof(path))) return false;

    FILE *existing = fopen(path, "rb");

    if(existing)
    {
        fclose(existing);

        if(ide_message(e, "File already exists. Overwrite?", "Yes|No|Help") != 0) return false;
    }

    return write_program(e, path);
}

bool ide_save(ide *e)
{
    if(!e->path[0]) return ide_save_as(e);

    return write_program(e, e->path);
}

bool ide_ask_save(ide *e)
{
    if(!e->doc.modified) return true;

    ide_redraw(e);

    switch(ide_message(e, "Loaded file is not saved. Save it now?", "Yes|No|Cancel|Help"))
    {
        case 0:
            return ide_save(e);
        case 1:
            return true;
        default:
            return false;
    }
}

/* ---- Print ------------------------------------------------------------------------------------------------------ */

/** Writes @p len bytes to the printer through the files' host, as LPRINT does. */
static bool print_text(ide *e, const char *text, size_t len)
{
    void *handle = NULL;

    if(rbd_io.printer_open(&e->host, 1, &handle) != RB_OK) return false;

    bool ok = true;

    for(size_t at = 0; at < len && ok;)
    {
        size_t n = strcspn(text + at, "\n");

        ok = rbd_io.printer_write(&e->host, handle, (const uint8_t *)text + at, n) == RB_OK &&
             rbd_io.printer_write(&e->host, handle, (const uint8_t *)"\r\n", 2) == RB_OK;
        at += n + 1;
    }

    rbd_io.printer_close(&e->host, handle);
    return ok;
}

/** The text of a procedure's lines, each ending in a line feed, from malloc(). */
static char *proc_text(ide *e, rbf_proc *proc, size_t *len)
{
    rbe_view v;
    size_t   size = 0, cap = 4096;
    char    *out = malloc(cap);

    rbe_view_init(&v, &e->doc, proc);

    for(uint32_t l = 0; out && l < proc->nlines; l++)
    {
        char   buf[RBE_LINE_MAX * 2 + 2];
        size_t n = rbe_line_text(&v, l, buf, sizeof(buf));

        if(size + n + 2 > cap)
        {
            char *more = realloc(out, cap = (size + n + 2) * 2);

            if(!more)
            {
                free(out);
                return NULL;
            }

            out = more;
        }

        memcpy(out + size, buf, n);
        size += n;
        out[size++] = '\n';
    }

    *len = size;
    return out;
}

void ide_print(ide *e)
{
    tui_control c[8];
    decor       d = {0};
    int         n = 0;
    ide_window *w = ide_window_active(e);
    rbe_pos     from, to;
    bool        lines;
    bool        selected = rbe_selection(&w->view, &from, &to, &lines);

    memset(c, 0, sizeof(c));
    d.lines[d.nlines++] = 5;
    c[n++]              = canvas(&d, 7, 32);
    c[n++]              = (tui_control){.kind     = TUI_RADIO,
                                        .row      = 1,
                                        .column   = 6,
                                        .label    = "&Selected Text Only",
                                        .group    = 1,
                                        .checked  = selected,
                                        .disabled = !selected};
    c[n++] = (tui_control){.kind = TUI_RADIO, .row = 2, .column = 6, .label = "&Current Window", .group = 1};
    c[n++] = (tui_control){
        .kind = TUI_RADIO, .row = 3, .column = 6, .label = "&Entire Program", .group = 1, .checked = !selected};
    c[n]              = button(6, 2, "OK", 1);
    c[n++].is_default = true;
    c[n]              = button(6, 10, "Cancel", 0);
    c[n++].is_cancel  = true;
    c[n++]            = button(6, 22, "Help", 2);

    tui_dialog dialog = {.title    = "Print",
                         .row      = 7,
                         .column   = 20,
                         .rows     = 9,
                         .columns  = 34,
                         .controls = c,
                         .count    = 7,
                         .focus    = selected ? 1 : 3};
    int        pressed;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1) return;

    char  *text = NULL;
    size_t len  = 0;

    if(c[1].checked)
        text = rbe_copy(&w->view, &len);
    else if(c[2].checked)
        text = proc_text(e, w->view.proc, &len);
    else
    {
        // The whole program as it is saved.
        if(!ide_commit_all(e)) return;

        char *saved = rbf_program_save(e->doc.prog, &len);

        if(saved)
        {
            // The file's CR LF become the printer's line ends again.
            size_t k = 0;

            for(size_t i = 0; i < len; i++)
                if(saved[i] != '\r') saved[k++] = saved[i];

            len  = k;
            text = saved;
        }
    }

    if(!text) return;

    if(!print_text(e, text, len)) ide_message(e, "Device unavailable", "OK|Help");

    free(text);
}

/* ---- Find and Change -------------------------------------------------------------------------------------------- */

/** The word at the cursor, which QBasic's Find and New SUB start with. */
static void word_at_cursor(ide *e, char *out, size_t size)
{
    ide_window *w = ide_window_active(e);
    char        text[RBE_LINE_MAX * 2 + 2];
    size_t      n = rbe_line_text(&w->view, w->view.cursor.line, text, sizeof(text)), a = w->view.cursor.col, b;
    rbe_pos     from, to;
    bool        lines;

    out[0] = '\0';

    if(rbe_selection(&w->view, &from, &to, &lines) && !lines)
    {
        a = from.col < n ? from.col : n;
        b = to.col < n ? to.col : n;
        snprintf(out, size, "%.*s", (int)(b - a), text + a);
        return;
    }

    if(a > n) return;

    while(a > 0 && (isalnum((unsigned char)text[a - 1]) || strchr("$%&!#._", text[a - 1]))) a--;

    for(b = a; b < n && (isalnum((unsigned char)text[b]) || strchr("$%&!#._", text[b])); b++) {}

    if(b > a) snprintf(out, size, "%.*s", (int)(b - a), text + a);
}

/**
 * Finds the text from the cursor of the active View window, through the procedure, then the others in their order,
 * and back to where it started: QBasic's search goes through the whole program. Selects what it finds.
 */
bool ide_find_next(ide *e)
{
    if(!e->find[0]) return false;

    if(e->active >= 2) e->active = 0;

    ide_window  *w     = &e->views[e->active];
    rbf_program *prog  = e->doc.prog;
    uint32_t     start = 0;

    for(uint32_t i = 0; i < prog->nprocs; i++)
        if(prog->procs[i] == w->view.proc) start = i;

    rbe_pos from = w->view.cursor, at;

    // From after the selection, so that Repeat finds the next one.
    rbe_pos sel_from, sel_to;
    bool    lines;

    if(rbe_selection(&w->view, &sel_from, &sel_to, &lines) && !lines) from.col = sel_from.col + 1;

    for(uint32_t k = 0; k <= prog->nprocs; k++)
    {
        rbf_proc *proc = prog->procs[(start + k) % prog->nprocs];
        rbe_view  v;

        if(proc == w->view.proc)
            v = w->view;
        else
            rbe_view_init(&v, &e->doc, proc);

        if(rbe_find(&v, e->find, e->find_flags, k ? (rbe_pos){0, 0} : from, &at) &&
           (k < prog->nprocs || at.line < from.line || (at.line == from.line && at.col < from.col) || k == 0))
        {
            if(proc != w->view.proc) ide_show_proc(e, proc);

            w = &e->views[e->active];
            rbe_unmark(&w->view);
            ide_handle_result(e, rbe_goto(&w->view, at.line, at.col));
            rbe_mark(&w->view);
            rbe_goto(&w->view, at.line, at.col + (uint32_t)strlen(e->find));
            return true;
        }
    }

    ide_redraw(e);
    ide_message(e, "Match not found", "OK|Help");
    return false;
}

/**
 * Changes what was found through the program once, from the start of the procedure shown and on through the others:
 * every match at once with Change All, or each shown and asked about with Find and Verify. The matches of a line are
 * looked for in the line as it is changed, after the text put in, so that a change that holds what it replaces ends.
 */
static void change_all(ide *e, bool verify)
{
    rbf_program *prog  = e->doc.prog;
    ide_window  *w     = &e->views[e->active < 2 ? e->active : 0];
    uint32_t     start = 0, changed = 0;
    size_t       find_len = strlen(e->find), change_len = strlen(e->change);
    bool         cancel = false;

    e->active = (int)(w - e->views);

    for(uint32_t i = 0; i < prog->nprocs; i++)
        if(prog->procs[i] == w->view.proc) start = i;

    for(uint32_t k = 0; k < prog->nprocs && !cancel; k++)
    {
        rbf_proc *proc = prog->procs[(start + k) % prog->nprocs];

        for(uint32_t l = 0; l < proc->nlines && !cancel; l++)
        {
            char   text[RBE_LINE_MAX * 2 + 2];
            size_t n = rbf_line_list(proc->lines[l], prog->names, text, sizeof(text)), col = 0;
            bool   line_changed = false;

            while(col < n && !cancel)
            {
                if(!rbe_match(text, n, col, e->find, e->find_flags))
                {
                    col++;
                    continue;
                }

                if(verify)
                {
                    // The match shown selected, as QBasic shows it, and the question asked.
                    if(line_changed)
                    {
                        rbe_doc_replace_line(&e->doc, proc, l, text, n);
                        line_changed = false;
                    }

                    if(w->view.proc != proc) ide_show_proc(e, proc);

                    w->view.loaded  = false;
                    w->view.marking = true;
                    w->view.anchor  = (rbe_pos){l, (uint32_t)col};
                    w->view.cursor  = (rbe_pos){l, (uint32_t)(col + find_len)};
                    ide_redraw(e);

                    int answer = ide_message(e, "Change, Skip, or Cancel?", "Change|Skip|Cancel|Help");

                    w->view.marking = false;

                    if(answer < 0)
                    {
                        cancel = true;
                        break;
                    }

                    if(answer == 1)
                    {
                        col += find_len;
                        continue;
                    }
                }

                if(n - find_len + change_len > RBE_LINE_MAX)
                {
                    col += find_len;
                    continue;
                }

                memmove(text + col + change_len, text + col + find_len, n - col - find_len + 1);
                memcpy(text + col, e->change, change_len);
                n += change_len - find_len;
                col += change_len;
                line_changed = true;
                changed++;
            }

            if(line_changed) rbe_doc_replace_line(&e->doc, proc, l, text, n);
        }
    }

    if(changed)
    {
        e->doc.modified = true;
        e->doc.generation++;
    }

    for(int i = 0; i < e->nviews; i++) e->views[i].view.loaded = false;

    ide_redraw(e);

    if(!cancel) ide_message(e, changed ? "Change complete" : "Match not found", "OK|Help");
}

void ide_find(ide *e, bool change)
{
    tui_control c[12];
    decor       d = {0};
    int         n = 0;
    char        what[sizeof(e->find)], with[sizeof(e->change)];

    word_at_cursor(e, what, sizeof(what));

    if(!what[0]) snprintf(what, sizeof(what), "%s", e->find);

    snprintf(with, sizeof(with), "%s", e->change);
    memset(c, 0, sizeof(c));

    int base = change ? 3 : 0;

    d.boxes[d.nboxes++] = (box){0, change ? 11 : 12, 3, change ? 43 : 44};

    if(change) d.boxes[d.nboxes++] = (box){3, 11, 3, 43};

    d.lines[d.nlines++] = 7 + base;
    c[n++]              = canvas(&d, 9 + base, change ? 54 : 57);
    c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 1, .label = "Find &What:"};
    c[n++]              = field(1, change ? 12 : 13, change ? 41 : 42, what, sizeof(what));

    if(change)
    {
        c[n++] = (tui_control){.kind = TUI_LABEL, .row = 4, .column = 1, .label = "C&hange To:"};
        c[n++] = field(4, 12, 41, with, sizeof(with));
    }

    int checks = n;

    c[n++] = (tui_control){.kind    = TUI_CHECK,
                           .row     = 5 + base,
                           .column  = 3,
                           .label   = "&Match Upper/Lowercase",
                           .checked = (e->find_flags & RBE_FIND_CASE) != 0};
    c[n++] = (tui_control){.kind    = TUI_CHECK,
                           .row     = 5 + base,
                           .column  = 35,
                           .label   = "Whole &Word",
                           .checked = (e->find_flags & RBE_FIND_WHOLE) != 0};

    if(change)
    {
        c[n]              = button(11, 0, "Find and &Verify", 1);
        c[n++].is_default = true;
        c[n++]            = button(11, 20, "&Change All", 3);
        c[n]              = button(11, 35, "Cancel", 0);
        c[n++].is_cancel  = true;
        c[n++]            = button(11, 46, "Help", 2);
    }
    else
    {
        c[n]              = button(8, 8, "OK", 1);
        c[n++].is_default = true;
        c[n]              = button(8, 22, "Cancel", 0);
        c[n++].is_cancel  = true;
        c[n++]            = button(8, 40, "Help", 2);
    }

    tui_dialog dialog = {.title    = change ? "Change" : "Find",
                         .row      = change ? 5 : 7,
                         .column   = change ? 11 : 10,
                         .rows     = change ? 14 : 11,
                         .columns  = change ? 56 : 59,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = 2};
    int        pressed;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1 && pressed != 3) return;

    snprintf(e->find, sizeof(e->find), "%s", what);
    snprintf(e->change, sizeof(e->change), "%s", with);
    e->find_flags = (c[checks].checked ? RBE_FIND_CASE : 0) | (c[checks + 1].checked ? RBE_FIND_WHOLE : 0);

    if(!change)
    {
        ide_find_next(e);
        return;
    }

    if(!ide_commit_all(e)) return;

    change_all(e, pressed == 1);
}

/* ---- SUBs, New SUB and New FUNCTION ----------------------------------------------------------------------------- */

typedef struct
{
    ide         *e;
    tui_control *list;
    rbf_proc   **procs;
    char         info[96];
} subs_state;

/** What the line under the list says of the item selected: the main module, or a SUB or FUNCTION of it. */
static void subs_info(tui_screen *s, int row, int column, void *context)
{
    subs_state *st = context;
    rbf_proc   *p  = st->procs[st->list->selected];
    char        title[IDE_PATH];

    ide_title(st->e, NULL, title, sizeof(title));

    if(p->name == RBF_NO_NAME)
        snprintf(st->info, sizeof(st->info), "%s is the Main Module", title);
    else
        snprintf(st->info, sizeof(st->info), "%s is a %s in %s", rbf_names_text(st->e->doc.prog->names, p->name),
                 p->kind == RBF_KW_SUB ? "SUB" : "FUNCTION", title);

    tui_text(s, row + 13, column + 1, 70, st->info, s->theme->dialog, true);
}

static int by_name(const void *a, const void *b, const rbf_names *names)
{
    const rbf_proc *x = *(rbf_proc *const *)a, *y = *(rbf_proc *const *)b;

    return dos64_stricmp(rbf_names_text(names, x->name), rbf_names_text(names, y->name));
}

void ide_subs(ide *e)
{
    rbf_program *prog = e->doc.prog;
    rbf_proc    *procs[512];
    char         labels[512][48];
    const char  *items[512];
    uint32_t     count = prog->nprocs < 512 ? prog->nprocs : 512;

    ide_commit_all(e);

    for(uint32_t i = 0; i < count; i++) procs[i] = prog->procs[i];

    // The main module first, the procedures in the order of their names.
    for(uint32_t i = 2; i < count; i++)
        for(uint32_t j = i; j > 1 && by_name(&procs[j - 1], &procs[j], prog->names) > 0; j--)
        {
            rbf_proc *t  = procs[j];
            procs[j]     = procs[j - 1];
            procs[j - 1] = t;
        }

    for(uint32_t i = 0; i < count; i++)
    {
        if(i == 0)
            ide_title(e, NULL, labels[i], sizeof(labels[i]));
        else
            snprintf(labels[i], sizeof(labels[i]), "  %s", rbf_names_text(prog->names, procs[i]->name));

        items[i] = labels[i];
    }

    tui_control c[8];
    decor       d  = {0};
    subs_state  st = {e, NULL, procs, ""};
    int         n = 0, current = 0;

    for(uint32_t i = 0; i < count; i++)
        if(procs[i] == e->views[e->active < 2 ? e->active : 0].view.proc) current = (int)i;

    memset(c, 0, sizeof(c));
    d.lines[d.nlines++] = 14;
    d.extra             = subs_info;
    d.extra_context     = &st;
    c[n++]              = canvas(&d, 16, 72);
    c[n++]            = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 1, .label = "Choose program item to edit"};
    c[n]              = (tui_control){.kind     = TUI_LIST,
                                      .row      = 2,
                                      .column   = 1,
                                      .width    = 70,
                                      .height   = 11,
                                      .items    = items,
                                      .count    = count,
                                      .selected = current};
    st.list           = &c[n];
    int list          = n++;
    c[n]              = button(15, 5, "Edit in Active", 1);
    c[n++].is_default = true;
    c[n++]            = button(15, 26, "Delete", 3);
    c[n]              = button(15, 42, "Cancel", 0);
    c[n++].is_cancel  = true;
    c[n++]            = button(15, 57, "Help", 2);

    tui_dialog dialog = {.title    = "SUBs",
                         .row      = 2,
                         .column   = 3,
                         .rows     = 18,
                         .columns  = 74,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = list};

    for(;;)
    {
        int pressed = run(e, &dialog);

        if(pressed == 2)
        {
            no_help(e);
            continue;
        }

        rbf_proc *chosen = procs[c[list].selected];

        if(pressed == 1)
            ide_show_proc(e, chosen);
        else if(pressed == 3 && chosen->name != RBF_NO_NAME && ide_may_restart(e))
        {
            for(int i = 0; i < e->nviews; i++)
                if(e->views[i].view.proc == chosen) rbe_view_init(&e->views[i].view, &e->doc, prog->procs[0]);

            rbf_program_remove_proc(prog, chosen);
            e->doc.modified = true;
            e->doc.generation++;
        }

        return;
    }
}

void ide_new_proc(ide *e, bool function)
{
    char        name[64];
    tui_control c[6];
    decor       d = {0};
    int         n = 0;

    word_at_cursor(e, name, sizeof(name));
    memset(c, 0, sizeof(c));
    d.boxes[d.nboxes++] = (box){0, 6, 3, 28};
    d.lines[d.nlines++] = 4;
    c[n++]              = canvas(&d, 6, 36);
    c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 1, .label = "&Name:"};
    c[n++]              = field(1, 7, 26, name, sizeof(name));
    c[n]                = button(5, 2, "OK", 1);
    c[n++].is_default   = true;
    c[n]                = button(5, 13, "Cancel", 0);
    c[n++].is_cancel    = true;
    c[n++]              = button(5, 27, "Help", 2);

    tui_dialog dialog = {.title    = function ? "New FUNCTION" : "New SUB",
                         .row      = 8,
                         .column   = 21,
                         .rows     = 8,
                         .columns  = 38,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = 2};
    int        pressed;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1 || !name[0]) return;

    // As if "SUB name" were typed on a line of its own: the procedure's view, or its error.
    if(!ide_commit_all(e)) return;

    if(e->active >= 2) e->active = 0;

    ide_window *w = &e->views[e->active];
    char        line[96];

    snprintf(line, sizeof(line), "%s %s", function ? "FUNCTION" : "SUB", name);
    rbe_goto(&w->view, rbe_lines(&w->view) - 1, 0);
    rbe_type_text(&w->view, line, strlen(line));

    rbe_result r = rbe_commit(&w->view);

    if(r.status == RBE_ERROR)
    {
        // Not a name: the line goes, and QBasic's message stays.
        char  *gone;
        size_t len;

        gone = rbe_delete_line(&w->view, &len);
        free(gone);
    }

    ide_handle_result(e, r);
}

/* ---- Options ---------------------------------------------------------------------------------------------------- */

static const char *const colour_names[16] = {
    "Black", "Blue",        "Green",        "Cyan",        "Red",        "Magenta", "Brown",  "White",
    "Gray",  "Bright Blue", "Bright Green", "Bright Cyan", "Bright Red", "Pink",    "Yellow", "Bright White"};

#define DISPLAY_ITEMS (3 + RBE_CLASSES)

typedef struct
{
    ide         *e;
    uint8_t      colours[DISPLAY_ITEMS];
    const char  *names[DISPLAY_ITEMS];
    char         labels[DISPLAY_ITEMS][32];
    tui_control *items, *fore, *back;
    int          shown_item;
    tui_dialog  *dialog;
} display_state;

/** The colours chosen show in the lists that do not have the focus too, as QBasic shows them. */
static void display_marks(tui_screen *s, int row, int column, int width, int height, void *context)
{
    display_state     *st      = context;
    tui_control *const lists[] = {st->items, st->fore, st->back};

    (void)width;
    (void)height;

    for(int i = 0; i < 3; i++)
    {
        const tui_control *l  = lists[i];
        int                at = l->selected - l->top;

        if(l == &st->dialog->controls[st->dialog->focus] || at < 0 || at >= l->height - 2) continue;

        int r = row + l->row + 1 + at;

        for(int c = l->column + 1; c < l->column + l->width - 2; c++)
            tui_put(s, r, column + c, (uint8_t)(s->cells[r * s->columns + column + c] & 0xFF), 0x07);
    }
}

/** Keeps the colour lists and the item chosen together, as the dialog runs, and shows the item in its colours. */
static void display_sync(tui_screen *s, int row, int column, void *context)
{
    display_state *st   = context;
    int            item = st->items->selected;

    if(item != st->shown_item)
    {
        st->fore->selected = st->colours[item] & 0x0F;
        st->back->selected = st->colours[item] >> 4 & 0x07;
        st->shown_item     = item;
    }
    else
        st->colours[item] = (uint8_t)(st->back->selected << 4 | st->fore->selected);

    char sample[40];

    snprintf(sample, sizeof(sample), " %-30s", st->names[item]);
    tui_text(s, row + 12, column + 2, 31, sample, st->colours[item], false);
}

void ide_display(ide *e)
{
    static const char *const names[3] = {"Normal Text", "Current Statement", "Breakpoint Lines"};
    display_state            st       = {.e = e, .shown_item = -1};
    const char              *items[DISPLAY_ITEMS];

    st.colours[0] = e->options.normal;
    st.colours[1] = e->options.current;
    st.colours[2] = e->options.breakpoint;

    for(int i = 0; i < DISPLAY_ITEMS; i++)
    {
        st.names[i] = i < 3 ? names[i] : tui_syntax_names[i - 3];

        if(i >= 3) st.colours[i] = e->options.syntax[i - 3];

        snprintf(st.labels[i], sizeof(st.labels[i]), "%2d. %s", i + 1, st.names[i]);
        items[i] = st.labels[i];
    }

    char tabs[8];

    snprintf(tabs, sizeof(tabs), "%u", e->options.tab_stops);

    tui_control c[16];
    decor       d = {0};
    int         n = 0;

    // 60 columns by 22 rows from row 2: the colours in a frame, the display options in another, as QBasic's.
    memset(c, 0, sizeof(c));
    d.boxes[d.nboxes++] = (box){0, 0, 14, 58};
    d.boxes[d.nboxes++] = (box){14, 0, 4, 58};
    d.lines[d.nlines++] = 18;
    d.extra             = display_sync;
    d.extra_context     = &st;
    c[n++]              = canvas(&d, 20, 58);
    c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Colors"};
    c[n]                = (tui_control){.kind = TUI_LIST, .row = 2, .column = 2, .width = 26, .height = 10};
    c[n].items          = items;
    c[n].count          = DISPLAY_ITEMS;
    st.items            = &c[n++];
    c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 29, .label = "&Foreground"};
    c[n]                = (tui_control){.kind = TUI_LIST, .row = 2, .column = 29, .width = 16, .height = 10};
    c[n].items          = colour_names;
    c[n].count          = 16;
    st.fore             = &c[n++];
    c[n++]              = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 46, .label = "&Background"};
    c[n]                = (tui_control){.kind = TUI_LIST, .row = 2, .column = 46, .width = 11, .height = 10};
    c[n].items          = colour_names;
    c[n].count          = 8;
    st.back             = &c[n++];

    int syntax = n;

    c[n]            = (tui_control){.kind = TUI_CHECK, .row = 15, .column = 3, .label = "S&yntax Colors"};
    c[n].checked    = e->options.highlight;
    c[n++].disabled = e->mono || e->nohi;

    int bars = n;

    c[n]              = (tui_control){.kind = TUI_CHECK, .row = 16, .column = 3, .label = "&Scroll Bars"};
    c[n++].checked    = e->options.scroll_bars;
    c[n++]            = (tui_control){.kind = TUI_LABEL, .row = 16, .column = 36, .label = "&Tab Stops:"};
    c[n++]            = field(16, 47, 3, tabs, sizeof(tabs));
    c[n]              = button(19, 9, "OK", 1);
    c[n++].is_default = true;
    c[n]              = button(19, 23, "Cancel", 0);
    c[n++].is_cancel  = true;
    c[n++]            = button(19, 41, "Help", 2);
    c[n++] = (tui_control){.kind = TUI_CANVAS, .width = 58, .height = 20, .paint = display_marks, .context = &st};

    tui_dialog dialog = {.title    = "Display",
                         .row      = 1,
                         .column   = 10,
                         .rows     = 22,
                         .columns  = 60,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = 2};
    int        pressed;

    st.dialog = &dialog;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1) return;

    // The item shown last takes the lists' colours.
    st.colours[st.items->selected] = (uint8_t)(st.back->selected << 4 | st.fore->selected);
    e->options.normal              = st.colours[0];
    e->options.current             = st.colours[1];
    e->options.breakpoint          = st.colours[2];

    for(int i = 0; i < RBE_CLASSES; i++) e->options.syntax[i] = st.colours[3 + i];

    if(!e->mono && !e->nohi) e->options.highlight = c[syntax].checked;

    e->options.scroll_bars = c[bars].checked;

    int stops = atoi(tabs);

    if(stops >= 1 && stops <= 99) e->options.tab_stops = (unsigned)stops;

    ide_save_options(e);
}

void ide_help_path(ide *e)
{
    char        path[sizeof(e->options.help_path)];
    tui_control c[8];
    decor       d = {0};
    int         n = 0;

    snprintf(path, sizeof(path), "%s", e->options.help_path);
    memset(c, 0, sizeof(c));
    d.boxes[d.nboxes++]     = (box){3, 1, 3, 51};
    d.lines[d.nlines++]     = 6;
    d.texts[d.ntexts]       = "Location (path) of RBASIC's help files:";
    d.text_row[d.ntexts]    = 1;
    d.text_column[d.ntexts] = 7;
    d.ntexts++;
    c[n++]            = canvas(&d, 8, 53);
    c[n++]            = field(4, 2, 49, path, sizeof(path));
    c[n]              = button(7, 9, "OK", 1);
    c[n++].is_default = true;
    c[n]              = button(7, 22, "Cancel", 0);
    c[n++].is_cancel  = true;
    c[n++]            = button(7, 39, "Help", 2);

    tui_dialog dialog = {.title    = "Help Path",
                         .row      = 7,
                         .column   = 12,
                         .rows     = 10,
                         .columns  = 55,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = 1};
    int        pressed;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1) return;

    snprintf(e->options.help_path, sizeof(e->options.help_path), "%s", path);
    ide_save_options(e);
}

/* ---- Run: COMMAND$ and Make EXE File (D336) --------------------------------------------------------------------- */

void ide_modify_command(ide *e)
{
    char        text[sizeof(e->command)];
    tui_control c[8];
    decor       d = {0};
    int         n = 0;

    snprintf(text, sizeof(text), "%s", e->command);
    memset(c, 0, sizeof(c));
    d.boxes[d.nboxes++]     = (box){3, 1, 3, 51};
    d.lines[d.nlines++]     = 6;
    d.texts[d.ntexts]       = "Enter new COMMAND$:";
    d.text_row[d.ntexts]    = 1;
    d.text_column[d.ntexts] = 2;
    d.ntexts++;
    c[n++]            = canvas(&d, 8, 53);
    c[n++]            = field(4, 2, 49, text, sizeof(text));
    c[n]              = button(7, 9, "OK", 1);
    c[n++].is_default = true;
    c[n]              = button(7, 22, "Cancel", 0);
    c[n++].is_cancel  = true;
    c[n++]            = button(7, 39, "Help", 2);

    tui_dialog dialog = {.title    = "Modify COMMAND$",
                         .row      = 7,
                         .column   = 12,
                         .rows     = 10,
                         .columns  = 55,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = 1};
    int        pressed;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1) return;

    // In capitals, as a compiled program's COMMAND$ is (D331).
    for(char *p = text; *p; p++) *p = (char)toupper((unsigned char)*p);

    snprintf(e->command, sizeof(e->command), "%s", text);
}

/** The executable's name for the program's file: its name with .EXE. */
static void exe_name(const char *path, char *out, size_t size)
{
    snprintf(out, size, "%s", path);

    char *base = out, *dot;

    for(char *p = out; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    if((dot = strrchr(base, '.')) != NULL) *dot = '\0';

    strncat(out, ".EXE", size - strlen(out) - 1);
}

void ide_make_exe(ide *e)
{
    // The program is compiled from its file's name, which its errors give: an untitled one is saved first.
    if(!e->path[0] && !ide_save_as(e)) return;

    if(!ide_commit_all(e)) return;

    char        name[IDE_PATH], listed[IDE_PATH * 4], field_text[IDE_PATH * 2], field_shown[IDE_PATH * 2];
    tui_control c[10];
    decor       d = {0};
    int         n = 0;

    // The executable's path in the screen's code page, each name the code page does not spell by its alias, the one it
    // will get where it is not there yet.
    exe_name(e->path, name, sizeof(name));
    ide_screen_text(shell_list_made_path(name, listed, sizeof(listed)), field_text, sizeof(field_text));
    memcpy(field_shown, field_text, sizeof(field_text));
    memset(c, 0, sizeof(c));
    d.boxes[d.nboxes++]     = (box){1, 17, 3, 39};
    d.boxes[d.nboxes++]     = (box){4, 1, 5, 55};
    d.lines[d.nlines++]     = 9;
    d.texts[d.ntexts]       = "Checks overflow and subscripts, and lets Ctrl+Break";
    d.text_row[d.ntexts]    = 6;
    d.text_column[d.ntexts] = 3;
    d.ntexts++;
    d.texts[d.ntexts]       = "stop the program anywhere, as RBASIC /EXE /D does.";
    d.text_row[d.ntexts]    = 7;
    d.text_column[d.ntexts] = 3;
    d.ntexts++;
    c[n++] = canvas(&d, 11, 57);
    c[n++] = (tui_control){.kind = TUI_LABEL, .row = 2, .column = 2, .label = "&EXE File Name:"};
    c[n++] = field(2, 18, 37, field_text, sizeof(field_text));

    int checks = n;

    c[n++]            = (tui_control){.kind = TUI_CHECK, .row = 5, .column = 3, .label = "Produce &Debug Code"};
    c[n]              = button(10, 2, "Make EXE", 1);
    c[n++].is_default = true;
    c[n++]            = button(10, 15, "Make EXE and E&xit", 3);
    c[n]              = button(10, 37, "Cancel", 0);
    c[n++].is_cancel  = true;
    c[n++]            = button(10, 48, "Help", 2);

    tui_dialog dialog = {.title    = "Make EXE File",
                         .row      = 5,
                         .column   = 10,
                         .rows     = 13,
                         .columns  = 59,
                         .controls = c,
                         .count    = (unsigned)n,
                         .focus    = 2};
    int        pressed;

    while((pressed = run(e, &dialog)) == 2) no_help(e);

    if(pressed != 1 && pressed != 3) return;

    // A name typed is in the code page; one not changed keeps its characters, those the code page lacks included.
    if(strcmp(field_text, field_shown))
        nls_codepage_to_utf8(shell_listing_codepage(), field_text, strlen(field_text), name, sizeof(name));

    // The program as the IDE runs it, checked; its error shown at its line, as Start does.
    rbir_program *ir = NULL;
    rbc_error     err;

    if(!rbc_check(e->doc.prog, &ir, &err))
    {
        rbf_proc *proc = err.proc < e->doc.prog->nprocs ? e->doc.prog->procs[err.proc] : e->doc.prog->procs[0];

        ide_show_proc(e, proc);
        ide_show_error(e, proc, err.line, err.col, err.text, err.token != UINT32_MAX);
        return;
    }

    // RBRT.OVL in RBASIC\ beside RBASIC.EXE, as RBASIC /EXE finds it.
    char runtime[IDE_PATH + 32];

    if(e->exe_dir[0])
        snprintf(runtime, sizeof(runtime), "%s\\RBASIC\\RBRT.OVL", e->exe_dir);
    else
        snprintf(runtime, sizeof(runtime), "RBASIC\\RBRT.OVL");

    // The source's name its run-time errors give: by its alias where the code page does not spell it, as DIR lists it.
    const char *base = shell_list_path(e->path, listed, sizeof(listed));

    for(const char *p = listed; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    rbx_options o = {.checks = c[checks].checked, .mbf = e->mbf};
    rbx_result  r = rbx_make_exe_file(ir, e->doc.prog, base, &o, runtime, name);

    rbir_program_free(ir);
    ide_redraw(e);

    if(r != RBX_MADE)
    {
        ide_message(e, rbx_result_text(r), "OK");
        return;
    }

    if(pressed == 3)
    {
        if(ide_ask_save(e)) e->quit = true;

        return;
    }

    // What RBASIC /EXE says of it, in the screen's code page, the file by its alias where the code page does not spell
    // its name.
    char made[IDE_PATH * 2 + 8];

    ide_screen_text(shell_list_path(name, listed, sizeof(listed)), field_text, sizeof(field_text));
    snprintf(made, sizeof(made), "%s made.", field_text);
    ide_message(e, made, "OK");
}
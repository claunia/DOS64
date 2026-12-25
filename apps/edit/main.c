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
 * @file main.c
 * @brief EDIT: the MS-DOS Editor's screen, menus and files, and its switches.
 *
 * EDIT [/B] [/H] [/R] [/S] [/nnn] [file...] opens each file, wildcards allowed, in a document of its own, up to nine;
 * View shows them. Settings and colours are kept in EDIT.INI beside EDIT.EXE, and syntax definitions are read from the
 * SYNTAX directory there.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/encoding.h>
#include <tui/dos64.h>

#include "edit.h"

enum
{
    CMD_NEW = 1,
    CMD_OPEN,
    CMD_CLOSE,
    CMD_SAVE,
    CMD_SAVE_AS,
    CMD_SAVE_ALL,
    CMD_PRINT,
    CMD_EXIT,
    CMD_UNDO,
    CMD_REDO,
    CMD_CUT,
    CMD_COPY,
    CMD_PASTE,
    CMD_CLEAR,
    CMD_SELECT_ALL,
    CMD_FIND,
    CMD_REPEAT,
    CMD_REPLACE,
    CMD_GO_TO,
    CMD_SPLIT,
    CMD_SIZE,
    CMD_CLOSE_WINDOW,
    CMD_SETTINGS,
    CMD_COLOURS,
    CMD_HIGHLIGHT,
    CMD_HELP_START,
    CMD_HELP_KEYS,
    CMD_ABOUT,
    CMD_DOCUMENT = 100,  ///< View's list: CMD_DOCUMENT + n shows document n.
};

static const tui_menu_item file_items[] = {
    {       "&New", NULL,      CMD_NEW,                  0},
    {   "&Open...", NULL,     CMD_OPEN,                  0},
    {     "&Close", NULL,    CMD_CLOSE,                  0},
    {      "&Save", NULL,     CMD_SAVE,                  0},
    {"Save &As...", NULL,  CMD_SAVE_AS,                  0},
    {  "Sa&ve All", NULL, CMD_SAVE_ALL,                  0},
    {           "", NULL,            0, TUI_ITEM_SEPARATOR},
    {  "&Print...", NULL,    CMD_PRINT,                  0},
    {           "", NULL,            0, TUI_ITEM_SEPARATOR},
    {      "E&xit", NULL,     CMD_EXIT,                  0},
};

static tui_menu_item edit_items[] = {
    {      "&Undo",       "Ctrl+Z",       CMD_UNDO,                  0},
    {      "&Redo", "Ctrl+Shift+Z",       CMD_REDO,                  0},
    {           "",           NULL,              0, TUI_ITEM_SEPARATOR},
    {       "Cu&t",    "Shift+Del",        CMD_CUT,                  0},
    {      "&Copy",     "Ctrl+Ins",       CMD_COPY,                  0},
    {     "&Paste",    "Shift+Ins",      CMD_PASTE,                  0},
    {     "Cl&ear",          "Del",      CMD_CLEAR,                  0},
    {           "",           NULL,              0, TUI_ITEM_SEPARATOR},
    {"Select &All",           NULL, CMD_SELECT_ALL,                  0},
};

static const tui_menu_item search_items[] = {
    {         "&Find...", NULL,    CMD_FIND, 0},
    {"&Repeat Last Find", "F3",  CMD_REPEAT, 0},
    {      "R&eplace...", NULL, CMD_REPLACE, 0},
    {   "&Go to Line...", NULL,   CMD_GO_TO, 0},
};

static tui_menu_item view_items[3 + 1 + MAX_DOCUMENTS];
static char          view_labels[MAX_DOCUMENTS][PATH_SIZE + 8];

static tui_menu_item options_items[] = {
    {        "&Settings...", NULL,  CMD_SETTINGS, 0},
    {          "&Colors...", NULL,   CMD_COLOURS, 0},
    {"Syntax &Highlighting", NULL, CMD_HIGHLIGHT, 0},
};

static const tui_menu_item help_items[] = {
    {"&Getting Started", NULL, CMD_HELP_START,                  0},
    {       "&Keyboard", "F1",  CMD_HELP_KEYS,                  0},
    {                "", NULL,              0, TUI_ITEM_SEPARATOR},
    {       "&About...", NULL,      CMD_ABOUT,                  0},
};

static tui_menu menus[] = {
    {   "&File",    file_items,       sizeof(file_items) / sizeof(file_items[0])},
    {   "&Edit",    edit_items,       sizeof(edit_items) / sizeof(edit_items[0])},
    { "&Search",  search_items,   sizeof(search_items) / sizeof(search_items[0])},
    {   "&View",    view_items,                                                0},
    {"&Options", options_items, sizeof(options_items) / sizeof(options_items[0])},
    {   "&Help",    help_items,       sizeof(help_items) / sizeof(help_items[0])},
};

/** EDIT.INI's keys of the colours; the directives' keeps its old name, so that old files keep their choice. */
static const char *const colour_keys[COLOUR_COUNT] = {"Text",    "Selected", "Frame",        "ScrollBars", "Name",
                                                      "Keyword", "Type",     "Function",     "Operator",   "Number",
                                                      "String",  "Comment",  "Preprocessor", "Label"};

void default_colours(bool mono, uint8_t *colours)
{
    // MS-DOS EDIT's own, with the syntax's of lib/tui on the same blue; monochrome, the words of the language bright.
    static const uint8_t own[COLOUR_SYNTAX]            = {0x17, 0x71, 0x17, 0x70};
    static const uint8_t black_and_white[COLOUR_COUNT] = {0x07, 0x70, 0x07, 0x70, 0x07, 0x0F, 0x0F,
                                                          0x0F, 0x07, 0x0F, 0x0F, 0x07, 0x0F, 0x0F};

    if(mono)
        memcpy(colours, black_and_white, COLOUR_COUNT);
    else
    {
        memcpy(colours, own, COLOUR_SYNTAX);
        memcpy(colours + COLOUR_SYNTAX, tui_syntax_colours, COLOUR_COUNT - COLOUR_SYNTAX);
    }
}

document *active_document(editor *e) { return &e->documents[e->panes[e->active].document]; }

pane *active_pane(editor *e) { return &e->panes[e->active]; }

void screen_text(const editor *e, const char *text, char *out, size_t size)
{
    size_t n = 0, length = strlen(text);

    if(!size) return;

    for(size_t i = 0; i < length;)
    {
        uint32_t c;
        char     bytes[2];
        size_t   used = nls_utf8_decode(text + i, length - i, &c);

        if(!used)
        {
            c    = (uint8_t)text[i];
            used = 1;
        }

        size_t count = c < 0x80 ? (bytes[0] = (char)c, 1) : nls_codepage_encode(e->codepage, NULL, c, bytes);

        if(!count) bytes[count++] = '?';
        if(n + count >= size) break;

        memcpy(out + n, bytes, count);
        n += count;
        i += used;
    }

    out[n] = '\0';
}

void utf8_text(const editor *e, const char *text, char *out, size_t size)
{ nls_codepage_to_utf8(e->codepage, text, strlen(text), out, size); }

const char *document_title(editor *e, const document *d, bool mark, char *out, size_t size)
{
    if(!d->path[0])
    {
        snprintf(out, size, "Untitled%u", d->untitled);
        return out;
    }

    const char *name = d->path;
    static char short_path[PATH_SIZE];
    bool        has_short = dos64_short_name(d->path, short_path, sizeof(short_path)) >= 0;

    // /S: the short name, as MS-DOS 7's EDIT showed with it.
    if(e->short_names && has_short) name = short_path;

    const char *slash = strrchr(name, '\\');
    char        title[PATH_SIZE + 4];

    name = slash ? slash + 1 : name;

    // A name the code page does not spell by its alias, as DIR lists it.
    if(has_short && name != short_path)
    {
        const char *alias = strrchr(short_path, '\\');

        name = shell_listed_name(name, alias ? alias + 1 : short_path, e->codepage);
    }

    snprintf(title, sizeof(title), "%s%s", name, mark && d->buffer.modified ? " *" : "");
    screen_text(e, title, out, size);
    return out;
}

void show_message(editor *e, const char *text, bool error)
{ tui_message(&e->screen, error ? "Error" : "EDIT", text, "OK", error); }

// ----- Layout and drawing

void layout(editor *e)
{
    int rows = (int)e->screen.rows - 2, columns = (int)e->screen.columns;

    if(e->pane_count == 1)
    {
        e->panes[0].area = (tui_rect){1, 0, rows, columns};
        return;
    }

    if(e->split < 3) e->split = 3;
    if(e->split > rows - 3) e->split = rows - 3;

    e->panes[0].area = (tui_rect){1, 0, e->split, columns};
    e->panes[1].area = (tui_rect){1 + e->split, 0, rows - e->split, columns};
}

static void draw_status(editor *e)
{
    tui_screen              *s = &e->screen;
    pane                    *p = active_pane(e);
    document                *d = active_document(e);
    char                     right[96], codepage[16];
    static const char *const eols[]      = {"CRLF", "LF", "CR"};
    const char *const        encodings[] = {codepage, "UTF-8", "UTF-8 BOM", "UTF-16LE", "UTF-16BE"};

    snprintf(codepage, sizeof(codepage), "CP%u", d->buffer.codepage ? d->buffer.codepage->number : 437);

    size_t column = ed_column(&d->buffer.lines[p->cursor.line], p->cursor.offset, e->tab, e->codepage) + 1;

    snprintf(right, sizeof(right), "%s%s %s %s %s  Line:%zu Col:%zu", d->read_only ? "R/O " : "",
             d->syntax && e->highlight ? ed_syntax_name(d->syntax) : "", encodings[d->buffer.encoding],
             eols[d->buffer.eol], e->screen.overtype ? "OVR" : "INS", p->cursor.line + 1, column);
    tui_status(s, " &F1=Help   Alt=Menus   F6=Window");

    int width = (int)strlen(right);

    tui_text(s, (int)s->rows - 1, (int)s->columns - width - 1, width, right, s->theme->status, false);
}

static void update_menus(editor *e)
{
    int n = 0;

    view_items[n++] = (tui_menu_item){"&Split Window", "Ctrl+F6", CMD_SPLIT, e->pane_count > 1 ? TUI_ITEM_DISABLED : 0};
    view_items[n++] = (tui_menu_item){"Si&ze Window", "Ctrl+F8", CMD_SIZE, e->pane_count > 1 ? 0 : TUI_ITEM_DISABLED};
    view_items[n++] =
        (tui_menu_item){"&Close Window", "Ctrl+F4", CMD_CLOSE_WINDOW, e->pane_count > 1 ? 0 : TUI_ITEM_DISABLED};
    view_items[n++] = (tui_menu_item){"", NULL, 0, TUI_ITEM_SEPARATOR};

    for(int i = 0; i < e->document_count; i++)
    {
        char name[PATH_SIZE];

        snprintf(view_labels[i], sizeof(view_labels[i]), "&%d %s", i + 1,
                 document_title(e, &e->documents[i], true, name, sizeof(name)));
        view_items[n++] = (tui_menu_item){view_labels[i], NULL, CMD_DOCUMENT + i,
                                          active_pane(e)->document == i ? TUI_ITEM_CHECKED : 0};
    }

    menus[3].count = (unsigned)n;

    document *d = active_document(e);

    edit_items[0].flags = ed_can_undo(&d->buffer) ? 0 : TUI_ITEM_DISABLED;
    edit_items[1].flags = ed_can_redo(&d->buffer) ? 0 : TUI_ITEM_DISABLED;

    bool selected = has_selection(active_pane(e));

    edit_items[3].flags    = selected ? 0 : TUI_ITEM_DISABLED;
    edit_items[4].flags    = selected ? 0 : TUI_ITEM_DISABLED;
    edit_items[5].flags    = e->clipboard ? 0 : TUI_ITEM_DISABLED;
    edit_items[6].flags    = selected ? 0 : TUI_ITEM_DISABLED;
    options_items[2].flags = e->highlight ? TUI_ITEM_CHECKED : 0;
}

void redraw(editor *e)
{
    update_menus(e);
    tui_fill(&e->screen, (tui_rect){0, 0, (int)e->screen.rows, (int)e->screen.columns}, ' ', e->colours[COLOUR_TEXT]);
    tui_menu_bar_draw(&e->screen, &e->bar, -1, false);

    for(int i = 0; i < e->pane_count; i++) draw_pane(e, i);

    draw_status(e);
    place_cursor(e);
}

// ----- Documents

void choose_syntax(editor *e, document *d)
{
    const char *slash = strrchr(d->path, '\\');
    const char *name  = slash ? slash + 1 : d->path;

    d->syntax       = NULL;
    d->states_valid = 0;

    for(int i = 0; i < e->syntax_count && !d->syntax; i++)
        if(ed_syntax_matches(e->syntaxes[i], name, d->buffer.lines[0].text, d->buffer.lines[0].length))
            d->syntax = e->syntaxes[i];
}

int new_document(editor *e)
{
    if(e->document_count >= MAX_DOCUMENTS)
    {
        show_message(e, "EDIT can have at most nine documents open: close one first.", true);
        return -1;
    }

    document *d = &e->documents[e->document_count];

    memset(d, 0, sizeof(*d));

    if(!ed_init(&d->buffer, e->codepage)) return -1;

    d->buffer.eol      = e->new_eol;
    d->buffer.encoding = e->new_encoding;
    d->untitled        = ++e->next_untitled;
    return e->document_count++;
}

/** Shows document @p index in the active window. */
static void show_document(editor *e, int index)
{
    pane *p = active_pane(e);

    *p = (pane){.document = index, .area = p->area};
}

/** Cuts the lines longer than /nnn into pieces, as MS-DOS EDIT did for binary files. */
static void wrap_lines(editor *e, document *d)
{
    for(size_t l = 0; e->wrap && l < d->buffer.count; l++)
    {
        ed_line *line = &d->buffer.lines[l];

        if(line->length <= e->wrap) continue;

        size_t at = 0;

        while(at < e->wrap) at = ed_next_char(line, at);

        ed_insert(&d->buffer, (ed_pos){l, at}, "\n", 1, NULL);
    }

    ed_mark_saved(&d->buffer);
}

bool open_file(editor *e, const char *path)
{
    char full[PATH_SIZE];

    if(dos64_truename(path, full, sizeof(full)) < 0) snprintf(full, sizeof(full), "%s", path);

    // Already open: shown.
    for(int i = 0; i < e->document_count; i++)
        if(!dos64_stricmp(e->documents[i].path, full))
        {
            show_document(e, i);
            return true;
        }

    int index = new_document(e);

    if(index < 0) return false;

    document *d    = &e->documents[index];
    FILE     *file = fopen(full, "rb");

    snprintf(d->path, sizeof(d->path), "%s", full);

    if(file)
    {
        fseek(file, 0, SEEK_END);

        long     size = ftell(file);
        uint8_t *data = malloc(size > 0 ? (size_t)size : 1);

        fseek(file, 0, SEEK_SET);

        bool ok = data && fread(data, 1, (size_t)size, file) == (size_t)size;

        fclose(file);

        if(!ok || !ed_load(&d->buffer, data, (size_t)size, e->codepage))
        {
            free(data);
            ed_free(&d->buffer);
            e->document_count--;
            show_message(e, "The file cannot be read, or there is not enough memory for it.", true);
            return false;
        }

        free(data);
        wrap_lines(e, d);

        int64_t attributes = dos64_get_attributes(full);

        d->read_only = e->read_only || (attributes >= 0 && (attributes & DOS64_ATTR_READ_ONLY));
    }
    else
        d->read_only = e->read_only;

    choose_syntax(e, d);
    show_document(e, index);
    return true;
}

bool save_document(editor *e, int index, const char *path)
{
    document *d = &e->documents[index];
    size_t    size, lost;
    uint8_t  *data = ed_save(&d->buffer, &size, &lost);

    if(!data)
    {
        show_message(e, "There is not enough memory to save the document.", true);
        return false;
    }

    if(lost)
    {
        char text[200];

        snprintf(text, sizeof(text),
                 "%zu characters cannot be written in code page %u.\n"
                 "Save the document as UTF-8 instead?",
                 lost, d->buffer.codepage ? d->buffer.codepage->number : 437);

        int answer = tui_message(&e->screen, "EDIT", text, "&Yes|&No|Cancel", false);

        if(answer == 2 || answer < 0)
        {
            free(data);
            return false;
        }

        if(answer == 0)
        {
            free(data);
            d->buffer.encoding = ED_ENCODING_UTF8;
            data               = ed_save(&d->buffer, &size, &lost);

            if(!data) return false;
        }
    }

    char full[PATH_SIZE];

    if(dos64_truename(path, full, sizeof(full)) < 0) snprintf(full, sizeof(full), "%s", path);

    FILE *file = fopen(full, "wb");
    bool  ok   = file && fwrite(data, 1, size, file) == size;

    if(file && fclose(file) != 0) ok = false;

    free(data);

    if(!ok)
    {
        show_message(e, "The file cannot be written.", true);
        return false;
    }

    snprintf(d->path, sizeof(d->path), "%s", full);
    d->read_only = false;
    ed_mark_saved(&d->buffer);
    choose_syntax(e, d);
    return true;
}

/** Saves document @p index, asking for a name when it has none. */
static bool save(editor *e, int index)
{
    document *d = &e->documents[index];

    if(!d->path[0] || d->read_only) return dialog_save_as(e, index);

    return save_document(e, index, d->path);
}

bool close_document(editor *e, int index, bool ask)
{
    document *d = &e->documents[index];

    if(ask && d->buffer.modified)
    {
        char name[PATH_SIZE], text[PATH_SIZE + 64];

        snprintf(text, sizeof(text), "%s has changed.\nSave the changes?",
                 document_title(e, d, false, name, sizeof(name)));

        int answer = tui_message(&e->screen, "EDIT", text, "&Yes|&No|Cancel", false);

        if(answer == 2 || answer < 0) return false;
        if(answer == 0 && !save(e, index)) return false;
    }

    ed_free(&d->buffer);
    free(d->states);
    memmove(d, d + 1, (size_t)(e->document_count - index - 1) * sizeof(document));
    e->document_count--;

    // The windows on it show another; there is always one.
    if(!e->document_count) new_document(e);

    for(int i = 0; i < e->pane_count; i++)
    {
        pane *p = &e->panes[i];

        if(p->document == index)
            *p = (pane){.document = index < e->document_count ? index : e->document_count - 1, .area = p->area};
        else if(p->document > index)
            p->document--;
    }

    return true;
}

// ----- Settings

/** EDIT.INI and the SYNTAX directory: beside EDIT.EXE, or in \DOS64 on the drive DOS64 started from. */
static void program_directory(const char *program, char *out, size_t size)
{
    const char *slash = strrchr(program, '\\');

    if(slash)
    {
        snprintf(out, size, "%.*s", (int)(slash - program), program);
        return;
    }

    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(out, size, "%c:\\DOS64", drive);
}

static void load_settings(editor *e)
{
    FILE *file = fopen(e->settings_path, "r");
    char  line[256];
    bool  seen[COLOUR_COUNT] = {false};

    if(!file) return;

    while(fgets(line, sizeof(line), file))
    {
        char *equals = strchr(line, '=');

        if(!equals || line[0] == ';' || line[0] == '[') continue;

        *equals     = '\0';
        char *value = equals + 1;

        value[strcspn(value, "\r\n")] = '\0';

        if(!dos64_stricmp(line, "TabStops") && atoi(value) >= 1 && atoi(value) <= 64)
            e->tab = (unsigned)atoi(value);
        else if(!dos64_stricmp(line, "InsertTabs"))
            e->insert_tabs = !dos64_stricmp(value, "Yes");
        else if(!dos64_stricmp(line, "Highlight"))
            e->highlight = dos64_stricmp(value, "No") != 0;
        else if(!dos64_stricmp(line, "NewLineEnding"))
            e->new_eol = !dos64_stricmp(value, "LF")   ? ED_EOL_LF
                         : !dos64_stricmp(value, "CR") ? ED_EOL_CR
                                                       : ED_EOL_CRLF;
        else if(!dos64_stricmp(line, "NewEncoding"))
            e->new_encoding = !dos64_stricmp(value, "UTF-8")       ? ED_ENCODING_UTF8
                              : !dos64_stricmp(value, "UTF-8-BOM") ? ED_ENCODING_UTF8_BOM
                                                                   : ED_ENCODING_CODEPAGE;
        else if(!e->mono)
            for(int i = 0; i < COLOUR_COUNT; i++)
                if(!dos64_stricmp(line, colour_keys[i]))
                {
                    e->colours[i] = (uint8_t)strtoul(value, NULL, 16);
                    seen[i]       = true;
                }
    }

    fclose(file);

    // A file of the EDIT before D329, with its six syntax colours as it gave them, takes the scheme of today's.
    static const struct
    {
        int     item;
        uint8_t colour;
    } old[] = {
        {  COLOUR_SYNTAX + TUI_SYNTAX_KEYWORD, 0x1F},
        {     COLOUR_SYNTAX + TUI_SYNTAX_TYPE, 0x1E},
        {  COLOUR_SYNTAX + TUI_SYNTAX_COMMENT, 0x1A},
        {   COLOUR_SYNTAX + TUI_SYNTAX_STRING, 0x1B},
        {   COLOUR_SYNTAX + TUI_SYNTAX_NUMBER, 0x1D},
        {COLOUR_SYNTAX + TUI_SYNTAX_DIRECTIVE, 0x1C},
    };

    bool old_defaults = !e->mono && !seen[COLOUR_SYNTAX + TUI_SYNTAX_NAME] &&
                        !seen[COLOUR_SYNTAX + TUI_SYNTAX_FUNCTION] && !seen[COLOUR_SYNTAX + TUI_SYNTAX_LABEL];

    for(size_t i = 0; i < sizeof(old) / sizeof(old[0]) && old_defaults; i++)
        old_defaults = seen[old[i].item] && e->colours[old[i].item] == old[i].colour;

    if(old_defaults) memcpy(e->colours + COLOUR_SYNTAX, tui_syntax_colours, COLOUR_COUNT - COLOUR_SYNTAX);
}

void save_settings(editor *e)
{
    static const char *const eols[]      = {"CRLF", "LF", "CR"};
    static const char *const encodings[] = {"CodePage", "UTF-8", "UTF-8-BOM", "CodePage", "CodePage"};
    FILE                    *file        = fopen(e->settings_path, "w");

    if(!file) return;

    fprintf(file, "[Settings]\nTabStops=%u\nInsertTabs=%s\nHighlight=%s\nNewLineEnding=%s\nNewEncoding=%s\n", e->tab,
            e->insert_tabs ? "Yes" : "No", e->highlight ? "Yes" : "No", eols[e->new_eol], encodings[e->new_encoding]);

    if(!e->mono)
    {
        fprintf(file, "[Colors]\n");

        for(int i = 0; i < COLOUR_COUNT; i++) fprintf(file, "%s=%02X\n", colour_keys[i], e->colours[i]);
    }

    fclose(file);
}

/** Every *.SYN in @p directory. */
static void load_syntaxes(editor *e, const char *directory)
{
    char            pattern[PATH_SIZE];
    dos64_find_data found;

    snprintf(pattern, sizeof(pattern), "%s\\*.SYN", directory);

    int64_t search = dos64_find_first(pattern, 0, &found);

    for(bool more = search >= 0; more && e->syntax_count < MAX_SYNTAXES; more = dos64_find_next(search, &found) >= 0)
    {
        char path[PATH_SIZE];

        snprintf(path, sizeof(path), "%s\\%s", directory, found.name);

        FILE *file = fopen(path, "rb");

        if(!file) continue;

        char  *text   = malloc(found.info.size + 1);
        size_t length = text ? fread(text, 1, found.info.size, file) : 0;

        fclose(file);

        ed_syntax *syntax = text ? ed_syntax_parse(text, length) : NULL;

        free(text);

        if(syntax) e->syntaxes[e->syntax_count++] = syntax;
    }

    if(search >= 0) dos64_find_close(search);
}

// ----- Commands

static void split(editor *e)
{
    if(e->pane_count > 1) return;

    e->panes[1]   = e->panes[0];
    e->pane_count = 2;
    e->split      = ((int)e->screen.rows - 2) / 2;
    e->active     = 1;
    layout(e);
    keep_visible(e, &e->panes[0]);
    keep_visible(e, &e->panes[1]);
}

static void close_window(editor *e)
{
    if(e->pane_count < 2) return;

    if(e->active == 0) e->panes[0] = e->panes[1];

    e->pane_count = 1;
    e->active     = 0;
    layout(e);
    keep_visible(e, active_pane(e));
}

/** Ctrl+F8: the arrows move the line between the two windows until Enter or Esc. */
static void size_window(editor *e)
{
    tui_event event;

    if(e->pane_count < 2) return;

    for(;;)
    {
        redraw(e);
        tui_status(&e->screen, " Use the arrow keys to size the window, then press &Enter");

        if(!tui_event_next(&e->screen, &event, true) || event.kind != TUI_EVENT_KEY) continue;

        if(event.key == TUI_KEY_UP)
            e->split--;
        else if(event.key == TUI_KEY_DOWN)
            e->split++;
        else if(event.key == '\r' || event.key == 27)
            break;

        layout(e);
    }

    keep_visible(e, &e->panes[0]);
    keep_visible(e, &e->panes[1]);
}

static void exit_editor(editor *e)
{
    for(int i = e->document_count - 1; i >= 0; i--)
        if(e->documents[i].buffer.modified)
        {
            show_document(e, i);
            redraw(e);

            if(!close_document(e, i, true)) return;
        }

    e->quit = true;
}

static void command(editor *e, int which)
{
    document *d = active_document(e);

    if(which >= CMD_DOCUMENT)
    {
        show_document(e, which - CMD_DOCUMENT);
        return;
    }

    switch(which)
    {
        case CMD_NEW:
        {
            int index = new_document(e);

            if(index >= 0) show_document(e, index);

            break;
        }
        case CMD_OPEN:
            dialog_open(e);
            break;
        case CMD_CLOSE:
            close_document(e, active_pane(e)->document, true);
            break;
        case CMD_SAVE:
            save(e, active_pane(e)->document);
            break;
        case CMD_SAVE_AS:
            dialog_save_as(e, active_pane(e)->document);
            break;
        case CMD_SAVE_ALL:
            for(int i = 0; i < e->document_count; i++)
                if(e->documents[i].buffer.modified && !save(e, i)) break;

            break;
        case CMD_PRINT:
            dialog_print(e);
            break;
        case CMD_EXIT:
            exit_editor(e);
            break;
        case CMD_UNDO:
        case CMD_REDO:
            undo(e, which == CMD_REDO);
            break;
        case CMD_CUT:
            cut(e);
            break;
        case CMD_COPY:
            copy(e);
            break;
        case CMD_PASTE:
            paste(e);
            break;
        case CMD_CLEAR:
            clear(e);
            break;
        case CMD_SELECT_ALL:
            select_all(e);
            break;
        case CMD_FIND:
            dialog_find(e);
            break;
        case CMD_REPEAT:
            find_next(e, true);
            break;
        case CMD_REPLACE:
            dialog_replace(e);
            break;
        case CMD_GO_TO:
            dialog_go_to(e);
            break;
        case CMD_SPLIT:
            split(e);
            break;
        case CMD_SIZE:
            size_window(e);
            break;
        case CMD_CLOSE_WINDOW:
            close_window(e);
            break;
        case CMD_SETTINGS:
            dialog_settings(e);
            break;
        case CMD_COLOURS:
            dialog_colours(e);
            break;
        case CMD_HIGHLIGHT:
            e->highlight = !e->highlight;
            save_settings(e);
            break;
        case CMD_HELP_START:
        case CMD_HELP_KEYS:
        case CMD_ABOUT:
            dialog_help(e, which - CMD_HELP_START);
            break;
        default:
            break;
    }

    (void)d;
}

/** The keys the menus have outside them: F keys and the window keys. */
static bool shortcut(editor *e, const tui_event *event)
{
    bool ctrl = event->modifiers & TUI_MOD_CTRL;

    switch(event->key)
    {
        case TUI_KEY_F1:
            dialog_help(e, 1);
            return true;
        case TUI_KEY_F1 + 2:
            find_next(e, true);
            return true;
        case TUI_KEY_F1 + 3:
            if(ctrl) close_window(e);

            return ctrl;
        case TUI_KEY_F1 + 5:
            if(ctrl)
                split(e);
            else if(e->pane_count > 1)
                e->active = 1 - e->active;

            return true;
        case TUI_KEY_F1 + 7:
            if(ctrl) size_window(e);

            return ctrl;
        default:
            break;
    }

    // Alt and a digit: that document.
    if(event->modifiers & TUI_MOD_ALT && event->key >= '1' && event->key <= '9')
    {
        int index = event->key - '1';

        if(index < e->document_count) show_document(e, index);

        return true;
    }

    return false;
}

static void usage(void)
{
    printf("Starts the DOS64 Editor, which creates and changes text files.\n\n"
           "EDIT [/B] [/H] [/R] [/S] [/nnn] [[drive:][path]filename [...]]\n\n"
           "  /B      Uses a monochrome screen.\n"
           "  /H      Shows the most lines the screen can.\n"
           "  /R      Opens the files read-only.\n"
           "  /S      Shows short file names.\n"
           "  /nnn    Cuts the lines of the files at nnn characters, for binary files.\n"
           "  /G      Accepted, for CGA screens; it changes nothing.\n\n"
           "The files may have wildcards, and EDIT opens up to nine; View lists them.\n");
}

/** A name with wildcards: every file it matches. */
static void open_matches(editor *e, const char *pattern)
{
    if(!strpbrk(pattern, "*?"))
    {
        open_file(e, pattern);
        return;
    }

    dos64_find_data found;
    int64_t         search = dos64_find_first(pattern, 0, &found);
    const char     *slash  = strrchr(pattern, '\\');
    const char     *colon  = strchr(pattern, ':');
    const char     *cut    = slash ? slash + 1 : colon ? colon + 1 : pattern;

    for(bool more = search >= 0; more; more = dos64_find_next(search, &found) >= 0)
    {
        char path[PATH_SIZE];

        snprintf(path, sizeof(path), "%.*s%s", (int)(cut - pattern), pattern, found.name);
        open_file(e, path);
    }

    if(search >= 0) dos64_find_close(search);
}

/**
 * The console's code page, which CHCP or MODE set before EDIT started: the screen shows it, the keyboard types it,
 * and new files and those that are not UTF-8 are in it. 437 when lib/nls does not know it.
 */
static const nls_codepage *active_codepage(void)
{
    int64_t             active   = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    const nls_codepage *codepage = active > 0 ? nls_codepage_find((uint16_t)active) : NULL;

    return codepage ? codepage : nls_codepage_find(437);
}

/**
 * Reads the pairs of a double-byte code page from DBCS.SYS beside EDIT.EXE, or in \\DOS64 of COMSPEC's drive, and
 * registers them, so that files in it are read and written and its characters shown and typed (D056). The kernel
 * keeps its own copy, which programs cannot reach. Without the file the pairs read as U+FFFD.
 */
static void load_pairs(const nls_codepage *codepage, const char *directory)
{
    static nls_dbcs pairs;
    char            path[PATH_SIZE + 16];
    const char     *comspec = getenv("COMSPEC");

    if(!nls_codepage_is_dbcs(codepage) || nls_dbcs_registered(codepage->number)) return;

    for(int i = 0; i < 2; i++)
    {
        if(i == 0)
            snprintf(path, sizeof(path), "%s\\DBCS.SYS", directory);
        else if(comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':')
            snprintf(path, sizeof(path), "%c:\\DOS64\\DBCS.SYS", comspec[0]);
        else
            break;

        FILE *file = fopen(path, "rb");

        if(!file) continue;

        fseek(file, 0, SEEK_END);

        long  size = ftell(file);
        void *data = size > 0 ? malloc((size_t)size) : NULL;

        fseek(file, 0, SEEK_SET);

        bool ok = data && fread(data, 1, (size_t)size, file) == (size_t)size;

        fclose(file);

        // The pairs point into the file, which stays for as long as EDIT runs.
        if(ok && nls_dbcs_find(data, (size_t)size, codepage->number, &pairs))
        {
            nls_dbcs_register(codepage->number, &pairs);
            return;
        }

        free(data);
    }
}

int main(int argc, char **argv)
{
    static editor e;
    const char   *files[64];
    int           file_count = 0;
    bool          most_lines = false;

    e.tab       = 8;
    e.highlight = true;
    e.codepage  = active_codepage();

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(file_count < 64) files[file_count++] = a;

            continue;
        }

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(a, "/B"))
            e.mono = true;
        else if(!dos64_stricmp(a, "/H"))
            most_lines = true;
        else if(!dos64_stricmp(a, "/R"))
            e.read_only = true;
        else if(!dos64_stricmp(a, "/S"))
            e.short_names = true;
        else if(!dos64_stricmp(a, "/G"))
            continue;
        else if(isdigit((unsigned char)a[1]) && atoi(a + 1) >= 10 && atoi(a + 1) <= 9999)
            e.wrap = (unsigned)atoi(a + 1);
        else
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
    }

    char directory[PATH_SIZE], syntax_directory[PATH_SIZE + 8];

    program_directory(argc ? argv[0] : "", directory, sizeof(directory));
    snprintf(e.settings_path, sizeof(e.settings_path), "%s\\EDIT.INI", directory);
    default_colours(e.mono, e.colours);
    load_settings(&e);
    snprintf(syntax_directory, sizeof(syntax_directory), "%s\\SYNTAX", directory);
    load_syntaxes(&e, syntax_directory);
    load_pairs(e.codepage, directory);

    // /H: 50 lines, put back on the way out.
    dos64_video_mode mode = {0};
    bool             rows_changed =
        most_lines && dos64_video_get_mode(&mode) >= 0 && mode.rows < 50 && dos64_video_text_rows(50) >= 0;

    if(!tui_dos64_open(&e.screen, e.mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("EDIT cannot use the screen.\n");
        return 1;
    }

    dos64_video_blink(0);
    e.bar        = (tui_menu_bar){menus, sizeof(menus) / sizeof(menus[0]), 0};
    e.pane_count = 1;
    layout(&e);

    for(int i = 0; i < file_count; i++) open_matches(&e, files[i]);

    if(!e.document_count) show_document(&e, new_document(&e));

    show_document(&e, 0);

    tui_event event;

    while(!e.quit)
    {
        redraw(&e);

        if(!tui_event_next(&e.screen, &event, true)) continue;

        if(event.kind == TUI_EVENT_MOUSE && !tui_menu_opens(&e.bar, &event))
        {
            handle_mouse(&e, &event);
            continue;
        }

        if(tui_menu_opens(&e.bar, &event))
        {
            update_menus(&e);

            int which = tui_menu_run(&e.screen, &e.bar, &event);

            if(which) command(&e, which);

            continue;
        }

        if(!shortcut(&e, &event)) handle_key(&e, &event);
    }

    dos64_video_blink(1);
    tui_dos64_close(&e.screen);

    if(rows_changed) dos64_video_text_rows(mode.rows);

    return 0;
}
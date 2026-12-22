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
 * @file edit.h
 * @brief EDIT: what its parts share.
 */

#ifndef DOS64_EDIT_EDIT_H
#define DOS64_EDIT_EDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tui/tui.h>
#include "buffer.h"
#include "syntax.h"

#define MAX_DOCUMENTS 9
#define MAX_SYNTAXES  64
#define PATH_SIZE     260

/**
 * Colours EDIT draws with, which Options > Colors changes: its own, then those of the syntax classes in the order of
 * tui_syntax_class, which RBASIC shares (D329), but for errors, as EDIT does not parse.
 */
typedef enum
{
    COLOUR_TEXT,
    COLOUR_SELECTED,
    COLOUR_FRAME,
    COLOUR_SCROLL,
    COLOUR_SYNTAX,
    COLOUR_COUNT = COLOUR_SYNTAX + TUI_SYNTAX_ERROR
} colour_item;

typedef struct
{
    ed_buffer        buffer;
    char             path[PATH_SIZE];  ///< Full path, or empty for an untitled document.
    unsigned         untitled;         ///< Its number when untitled.
    bool             read_only;
    const ed_syntax *syntax;
    unsigned        *states;  ///< The syntax state each line starts in, valid for the first states_valid lines.
    size_t           states_size, states_valid;
} document;

/** A window onto a document: one, or two when split. */
typedef struct
{
    int      document;
    ed_pos   cursor, anchor;  ///< The selection runs from anchor to cursor; none when they are the same.
    size_t   top, left;       ///< The first line and column shown.
    size_t   want_column;     ///< The column moving up and down keeps to.
    tui_rect area;            ///< The window, its frame included.
} pane;

/** What the mouse is doing with its left button held. */
typedef enum
{
    DRAG_NONE,
    DRAG_TEXT,        ///< Selecting.
    DRAG_BAR,         ///< Held on a scroll bar's arrow or track, which repeats.
    DRAG_VERTICAL,    ///< The vertical thumb.
    DRAG_HORIZONTAL,  ///< The horizontal thumb.
} drag_kind;

typedef struct
{
    tui_screen   screen;
    tui_menu_bar bar;

    document documents[MAX_DOCUMENTS];
    int      document_count;
    unsigned next_untitled;
    pane     panes[2];
    int      pane_count, active;
    int      split;  ///< With two windows: the rows of the first.

    char  *clipboard;
    size_t clipboard_length;

    // Settings, from EDIT.INI and Options.
    unsigned    tab;          ///< Tab stops.
    bool        insert_tabs;  ///< Tab inserts a tab character rather than blanks.
    bool        highlight;    ///< Syntax highlighting.
    bool        mono, short_names, read_only;
    unsigned    wrap;  ///< /nnn: lines longer than this are cut when loading.
    ed_eol      new_eol;
    ed_encoding new_encoding;
    uint8_t     colours[COLOUR_COUNT];
    char        settings_path[PATH_SIZE];

    char     find_text[256], replace_text[256];
    unsigned find_flags;

    ed_syntax *syntaxes[MAX_SYNTAXES];
    int        syntax_count;

    const nls_codepage *codepage;  ///< The screen's and the keyboard's.
    bool                quit;
    drag_kind           drag;
    bool    wordstar_q, wordstar_k, literal;  ///< Ctrl+Q, Ctrl+K and Ctrl+P typed, waiting for the next key.
    uint8_t lead;                             ///< A double-byte code page's lead byte typed, waiting for its trail.
    ed_pos  bookmarks[4];
    bool    bookmark_set[4];
} editor;

// main.c
document   *active_document(editor *e);
pane       *active_pane(editor *e);
void        layout(editor *e);
void        redraw(editor *e);
bool        open_file(editor *e, const char *path);
int         new_document(editor *e);
bool        save_document(editor *e, int index, const char *path);
bool        close_document(editor *e, int index, bool ask);
void        choose_syntax(editor *e, document *d);
void        save_settings(editor *e);
void        show_message(editor *e, const char *text, bool error);
/** EDIT's own colours, the syntax's from lib/tui's table, or the monochrome ones. */
void        default_colours(bool mono, uint8_t *colours);
/** The document's name, as the screen shows it, in its code page; " *" follows when @p mark and it has changed. */
const char *document_title(editor *e, const document *d, bool mark, char *out, size_t size);

/**
 * UTF-8 text, such as a name, in the screen's code page for drawing or a field: a double-byte code page's pairs
 * included, '?' for what it lacks. utf8_text() turns a field's text back.
 */
void screen_text(const editor *e, const char *text, char *out, size_t size);
void utf8_text(const editor *e, const char *text, char *out, size_t size);

// view.c
void draw_pane(editor *e, int index);
void place_cursor(editor *e);
void handle_key(editor *e, const tui_event *event);
void handle_mouse(editor *e, const tui_event *event);
void document_changed(editor *e, document *d, size_t from_line);
bool has_selection(const pane *p);
void selection(const pane *p, ed_pos *from, ed_pos *to);
void keep_visible(editor *e, pane *p);
void cut(editor *e);
void copy(editor *e);
void paste(editor *e);
void clear(editor *e);
void select_all(editor *e);
void undo(editor *e, bool redo);
bool find_next(editor *e, bool repeat);
void go_to_line(editor *e, size_t line);

// dialogs.c
void dialog_open(editor *e);
bool dialog_save_as(editor *e, int index);
void dialog_find(editor *e);
void dialog_replace(editor *e);
void dialog_go_to(editor *e);
void dialog_settings(editor *e);
void dialog_colours(editor *e);
void dialog_print(editor *e);
void dialog_help(editor *e, int topic);

#endif  // DOS64_EDIT_EDIT_H
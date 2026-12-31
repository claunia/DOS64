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
 * @file main.c
 * @brief WRITE.APP, Sapphire Write: a clean-room recreation of GEM Write 1.0's interface.
 *
 * The menu bar, the document window and the status line follow what GEM Write 1.0 shows, observed
 * running in the MS-DOS 6.22 VM; the decompilation was read only to learn what the original does,
 * as the clean room rule has it, and none of its code is translated or copied.
 *
 * The second increment added the document itself (doc.c): GEM Write's .DOC bytes in memory, read
 * byte-compatible through File > Open (the host's file selector, wired early so reading can be
 * tried; the full file-command set comes with its own increment), typing, Enter inserting the
 * 0x14 paragraph-end symbol with its CR-LF, and the cursor moving over the text's cells without
 * landing on the zero-width attribute symbols, as the original's does. The display is set in
 * Sapphire's TrueType proportional font (ARIMO.TTF from C:\DOS64\SAPPHIRE\FONTS) at the
 * document's size, its width measured per character as the original's own proportional width table
 * does — a departure from the original, which is monospaced only; the size is chosen from the Font
 * menu's Size items, document-wide (D498).
 *
 * The word-wrap increment wraps at the text area's width as the original's REFORM module does,
 * verified against the original's saved bytes: typing at the margin splits the line at the last
 * space before the width, the space consumed by the break, or hard-breaks at the width; F8
 * reformats the paragraph, joining lines with their consumed spaces restored and re-splitting
 * greedily; Auto-Reformat reformats the paragraph on each typed char (D499).
 *
 * The third increment adds the text attributes: bold, italic and underline as the original's inline
 * toggle symbols (0x12, 0x1D, 0x1F), applied to a selection — dragged, marked with F5 and F6, or
 * taken whole lines from the far-left column — from the Font menu or Shift+F7, Shift+F10 and
 * Shift+F9, with the semantics the original's own tutorial (TUTOR3.DOC) documents: attributes
 * combine, choosing an active attribute removes it, Normal strips them all, the commands are dim
 * without a selection, and the selection survives the command. The attribute state resets at each
 * 0x14 paragraph end (the original's own files prove it). Ctrl+F3 shows the symbols themselves as
 * marker glyphs, with selection disabled, as the original's status note has it. The original's F10
 * (de-select) belongs to the host's application menu (D418); Escape takes its place.
 *
 * The ruler increment adds the band above the text, graduated in tenths of an inch at 100 DPI so
 * one pixel is one 1/100-inch unit (D500): the ">" and "<" margin marks dragged on the symbols row
 * to set the margins (the text indents and wraps between them, F8 to re-wrap after a change, as
 * the original's tutorial documents), diamond tab stops clicked to add or remove, every inch by
 * default, Tab inserting spaces up to the next stop, and Shift+Tab setting a temporary left margin
 * at the cursor. The .FMT increment reads the document's companion on Open (D501): the ruler
 * line's marks set the margins and the tab stops, the header's fields the page format, and a
 * document without a companion — like a new one — starts from the WRITE.FMT template's defaults.
 * The increment's later parts added the Set Tabs & Margins panel on F9, a second window of the
 * app's own while the SDK has no modeless dialog (D502), and add the Page Format dialog on
 * Ctrl+F1 (D503).
 *
 * The search increment adds Find and Find Next (D507), with the original's behavior observed in the
 * MS-DOS VM: the Find dialog's term field empty on each open, the search forward from the cursor —
 * the dialog's inclusive of it, Find Next exclusive, so a match beginning exactly at the cursor is
 * found once and then skipped — case-sensitive, wrapping at the document's end, the match selected
 * with the cursor at its start, and the original's "Text not found." alert when the whole circle
 * finds nothing. Find Next stays greyed until a term exists, and F7 with none opens the Find
 * dialog, as the original does.
 *
 * The replace increment adds the Replace dialog and Replace Next (D508), again from observation in
 * the MS-DOS VM: the dialog's Find and Replace with fields empty on each open, the Replace all?
 * buttons with No chosen, OK with No finding and selecting the next match only, and OK with Yes
 * replacing every match in the whole document — the original replaced the matches before the
 * cursor too — with the search continued past each replacement until none remains. Replace Next
 * (Alt+F7) replaces the next match from the cursor, inclusive of it, leaving the cursor past the
 * replacement. The original's stop key is F10, which our host keeps for the application menu
 * (D418), so Escape stops a Replace All here and the dialog's hint says so; the original's Enter
 * does not choose this dialog's OK, so ours carries no DEFAULT flag either.
 *
 * The Go To increment adds the Go To dialog on Ctrl+F7 (D509), completing the search item: the
 * Go To Page and Go To Line fields, both empty on each open, with OK and Cancel and Enter taking
 * OK as the original's does. Exactly one field is enabled, matching the pagination mode as the
 * original greys the other — the Page field when pagination is on, the Line field when it is off —
 * and the disabled one stays out of the focus cycle, so the enabled one takes the initial focus.
 * Go To Page lands on the first counted line of the page, clamped to the last page past the end;
 * Go To Line, with pagination off, lands on the absolute display line, counting every row
 * including the command lines as the status line does, clamped to the last.
 */

#include "write.h"

#include "doc.h"

#include "fmt.h"

#include "import.h"

#include "inf.h"

#include "picimport.h"

#include "swd.h"

#include "write_res.h" /* generated by SRSC from write.srs: SAPP_DLG_100 (Page Format), 101 (Find), 102 (Replace), 103 (Go To), 104 (Set Preferences), 105 (Short Cuts), 106 (personalization), 107 (Font) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h> /* libdos64: the clock for the .SWD INFO datetimes */

/* ----- The menu bar, built in code from the string table, as PAINT's and CPANEL's are. */

/** One item of a pull-down: its text's string id, the command it answers, its state and its shortcut
 *  key. A text id of 0 is a separator. The key is the BIOS key word lib/kbd gives (D343): the scan
 *  code in the high byte, the ASCII in the low one, with Shift, Ctrl and Alt giving the function
 *  keys their own scan codes (Shift+F1 5400h, Ctrl+F1 5E00h, Alt+F1 6800h). The host draws the
 *  pull-downs and sends SAP_EVENT_MENU on a pick; the keys themselves are mapped in key_command()
 *  below, the pull-down not printing them. */
typedef struct
{
    int      text_id;
    int      command;
    int      state;
    uint16_t key;
} wt_item_def;

/** One title of the bar: its text's string id, its flags and its items. */
typedef struct
{
    int                title_id;
    int                flags;
    const wt_item_def *items;
    int                count;
} wt_menu_def;

#define WT_ITEMS(a) (int)(sizeof(a) / sizeof((a)[0]))

/* The original's shortcut keys, as the BIOS key words DOS64 gives them. The original's Alt+F4 and
 * Alt+F5 cannot reach the application: the host's window controls (D402) intercept them, and DOS64's
 * key words give Alt precedence over Ctrl (lib/kbd's function_key), so a Ctrl+Alt variant is the same
 * word. They are rebound to Shift+F4 and Shift+F5, which the host does not intercept (D512). */
#define WT_KEY_F1        0x3B00
#define WT_KEY_F2        0x3C00
#define WT_KEY_F4        0x3E00
#define WT_KEY_F5        0x3F00
#define WT_KEY_F6        0x4000
#define WT_KEY_F7        0x4100
#define WT_KEY_F8        0x4200
#define WT_KEY_F9        0x4300
#define WT_KEY_ESC       0x011B
#define WT_KEY_SHIFT_F4  0x5700
#define WT_KEY_SHIFT_F5  0x5800
#define WT_KEY_SHIFT_F7  0x5A00
#define WT_KEY_SHIFT_F9  0x5C00
#define WT_KEY_SHIFT_F10 0x5D00
#define WT_KEY_CTRL_F1   0x5E00
#define WT_KEY_CTRL_F3   0x6000
#define WT_KEY_CTRL_F4   0x6100
#define WT_KEY_CTRL_F7   0x6400
#define WT_KEY_ALT_F2    0x6900
#define WT_KEY_ALT_F3    0x6A00
#define WT_KEY_ALT_F6    0x6D00
#define WT_KEY_ALT_F7    0x6E00
#define WT_KEY_ALT_F8    0x6F00
#define WT_KEY_ALT_F9    0x7000
#define WT_KEY_ALT_F10   0x7100

/* GEM Write's File menu, without Print Draft and To Output: DOS64 has no printers, one of the
 * departures the roadmap records. */
static const wt_item_def file_items[] = {
    {WT_STR_MENU_NEW, WT_CMD_NEW, 0, WT_KEY_ALT_F10},
    {WT_STR_MENU_OPEN, WT_CMD_OPEN, 0, 0},
    {WT_STR_MENU_INSERT_TEXT, WT_CMD_INSERT_TEXT, 0, WT_KEY_ALT_F2},
    {WT_STR_MENU_INSERT_GRAPHICS, WT_CMD_INSERT_GRAPHICS, 0, 0},
    {0, 0, 0, 0},
    {WT_STR_MENU_SAVE, WT_CMD_SAVE, 0, WT_KEY_F2},
    {WT_STR_MENU_SAVE_AS, WT_CMD_SAVE_AS, 0, 0},
    {WT_STR_MENU_ABANDON, WT_CMD_ABANDON, 0, 0},
    {0, 0, 0, 0},
    {WT_STR_MENU_QUIT, WT_CMD_QUIT, 0, 0},
};

/* Move, Copy and Delete act on a selection, so the original greys them out while there is none;
 * there is no selection yet in this increment, so they start greyed. */
static const wt_item_def edit_items[] = {
    {WT_STR_MENU_INSERT_LINE, WT_CMD_INSERT_LINE, 0, WT_KEY_ALT_F3},
    {WT_STR_MENU_CENTER_LINE, WT_CMD_CENTER_LINE, 0, WT_KEY_ALT_F9},
    {WT_STR_MENU_DELETE_LINE, WT_CMD_DELETE_LINE, 0, WT_KEY_CTRL_F4},
    {0, 0, 0, 0},
    {WT_STR_MENU_MOVE, WT_CMD_MOVE, SAP_OBJ_STATE_DISABLED, WT_KEY_SHIFT_F5},
    {WT_STR_MENU_COPY, WT_CMD_COPY, SAP_OBJ_STATE_DISABLED, WT_KEY_ALT_F6},
    {0, 0, 0, 0},
    {WT_STR_MENU_DELETE, WT_CMD_DELETE, SAP_OBJ_STATE_DISABLED, WT_KEY_ALT_F8},
};

/* Find Next and Replace Next repeat a search not made yet, so they start greyed as the original
 * shows them before the first Find. */
static const wt_item_def search_items[] = {
    {WT_STR_MENU_FIND, WT_CMD_FIND, 0, 0},
    {WT_STR_MENU_REPLACE, WT_CMD_REPLACE, 0, 0},
    {WT_STR_MENU_FIND_NEXT, WT_CMD_FIND_NEXT, SAP_OBJ_STATE_DISABLED, WT_KEY_F7},
    {WT_STR_MENU_REPLACE_NEXT, WT_CMD_REPLACE_NEXT, SAP_OBJ_STATE_DISABLED, WT_KEY_ALT_F7},
    {0, 0, 0, 0},
    {WT_STR_MENU_GOTO, WT_CMD_GOTO, 0, WT_KEY_CTRL_F7},
};

/* The Font menu: the typeface first (D526), then the size, then Normal and the attributes. With a
 * selection they format its characters; without one they set the caret's style for typing (D531). */
static const wt_item_def font_items[] = {
    {WT_STR_MENU_FONT_PICK, WT_CMD_FONT_PICK, 0, 0},
    {0, 0, 0, 0},
    {WT_STR_MENU_SIZE_10, WT_CMD_SIZE_10, 0, 0},
    {WT_STR_MENU_SIZE_12, WT_CMD_SIZE_12, 0, 0},
    {WT_STR_MENU_SIZE_14, WT_CMD_SIZE_14, 0, 0},
    {WT_STR_MENU_SIZE_16, WT_CMD_SIZE_16, 0, 0},
    {WT_STR_MENU_SIZE_20, WT_CMD_SIZE_20, 0, 0},
    {WT_STR_MENU_SIZE_24, WT_CMD_SIZE_24, 0, 0},
    {0, 0, 0, 0},
    {WT_STR_MENU_NORMAL, WT_CMD_NORMAL, 0, 0},
    {WT_STR_MENU_BOLD, WT_CMD_BOLD, 0, WT_KEY_SHIFT_F7},
    {WT_STR_MENU_ITALIC, WT_CMD_ITALIC, 0, WT_KEY_SHIFT_F10},
    {WT_STR_MENU_UNDERLINE, WT_CMD_UNDERLINE, 0, WT_KEY_SHIFT_F9},
};

/* The Page menu's first four items name the opposite of the current state, as the original's do:
 * the texts swap when the item is picked. The initial states are the ones observed: graphics on,
 * auto-reformat off, insert mode off, the ruler hidden. */
static const wt_item_def page_items[] = {
    {WT_STR_MENU_GRAPHICS_OFF, WT_CMD_GRAPHICS, 0, 0},
    {WT_STR_MENU_AUTOREFORMAT_ON, WT_CMD_AUTORREFORMAT, 0, 0},
    {WT_STR_MENU_INSERT_MODE_ON, WT_CMD_INSERT_MODE, 0, 0},
    {0, 0, 0, 0},
    {WT_STR_MENU_SHOW_RULER, WT_CMD_RULER, 0, 0},
    {WT_STR_MENU_TABS_MARGINS, WT_CMD_TABS_MARGINS, 0, WT_KEY_F9},
    {0, 0, 0, 0},
    {WT_STR_MENU_FORMAT, WT_CMD_FORMAT, 0, WT_KEY_CTRL_F1},
};

static const wt_item_def options_items[] = {
    {WT_STR_MENU_SHORTCUTS, WT_CMD_SHORTCUTS, 0, WT_KEY_F1},
    {WT_STR_MENU_PREFERENCES, WT_CMD_PREFERENCES, 0, 0},
};

/* GEM Write's Desk menu, holding its info item and the desk accessories, is Sapphire's application
 * menu: the host right-aligns it and puts the accessories inside it (D418). */
static const wt_item_def app_items[] = {
    {WT_STR_MENU_WRITE_INFO, WT_CMD_INFO, 0, 0},
};

static const wt_menu_def menu_defs[] = {
    {WT_STR_MENU_FILE, 0, file_items, WT_ITEMS(file_items)},
    {WT_STR_MENU_EDIT, 0, edit_items, WT_ITEMS(edit_items)},
    {WT_STR_MENU_SEARCH, 0, search_items, WT_ITEMS(search_items)},
    {WT_STR_MENU_FONT, 0, font_items, WT_ITEMS(font_items)},
    {WT_STR_MENU_PAGE, 0, page_items, WT_ITEMS(page_items)},
    {WT_STR_MENU_OPTIONS, 0, options_items, WT_ITEMS(options_items)},
    {WT_STR_MENU_APP, SAP_OBJ_APP_MENU, app_items, WT_ITEMS(app_items)},
};

/* The menu tree's objects, built once at start-up from the tables above; the pool covers them with
 * room to spare (7 titles, 7 pull-downs and 40 items and separators). */
#define WT_MENU_OBJECTS 96

static sap_object  menu_objects[WT_MENU_OBJECTS];
static int         menu_used;
static sap_object  menu_root;
static sap_object *graphics_item, *autoreformat_item, *insert_mode_item, *ruler_item;
static sap_object *move_item, *copy_item, *delete_item;
static sap_object *normal_item, *bold_item, *italic_item, *underline_item, *font_pick_item;
static sap_object *find_next_item, *replace_next_item;

/* The Font menu's size items: the command each answers, the size it sets and its item, ticked when
 * it is the document's size. */
static struct
{
    int        command;
    int        size;
    sap_object *item;
} size_defs[] = {
    {WT_CMD_SIZE_10, 10, NULL}, {WT_CMD_SIZE_12, 12, NULL}, {WT_CMD_SIZE_14, 14, NULL},
    {WT_CMD_SIZE_16, 16, NULL}, {WT_CMD_SIZE_20, 20, NULL}, {WT_CMD_SIZE_24, 24, NULL},
};

static sap_object *new_object(void)
{
    sap_object *o = &menu_objects[menu_used++];
    memset(o, 0, sizeof(*o));
    return o;
}

static void append_child(sap_object *parent, sap_object *child)
{
    if(parent->last)
        parent->last->next = child;
    else
        parent->child = child;

    parent->last = child;
}

static void build_menu(sap_handle *h)
{
    sap_rect desktop = sap_desktop_rect(h);

    menu_used = 0;
    memset(&menu_root, 0, sizeof(menu_root));
    menu_root.kind = SAP_OBJ_BOX;
    menu_root.w    = desktop.x + desktop.w;
    menu_root.h    = 18;

    for(int m = 0; m < WT_ITEMS(menu_defs); m++)
    {
        const wt_menu_def *def = &menu_defs[m];
        sap_object        *title = new_object();
        title->kind  = SAP_OBJ_BOX;
        title->flags = SAP_OBJ_FLAG_SELECTABLE | def->flags;
        title->text  = WT_STR(def->title_id);

        sap_object *pulldown = new_object();
        pulldown->kind = SAP_OBJ_BOX;
        title->child   = pulldown;
        title->last    = pulldown;

        for(int i = 0; i < def->count; i++)
        {
            const wt_item_def *it = &def->items[i];
            sap_object        *o  = new_object();

            if(!it->text_id)
            {
                o->kind  = SAP_OBJ_BOX;
                o->flags = SAP_OBJ_FLAG_SEPARATOR;
            }
            else
            {
                o->kind  = SAP_OBJ_TEXT;
                o->flags = SAP_OBJ_FLAG_SELECTABLE;
                o->text  = WT_STR(it->text_id);
                o->value = (uintptr_t)it->command;
                o->state = it->state;
                o->key   = it->key;

                switch(it->command)
                {
                    case WT_CMD_GRAPHICS:      graphics_item      = o; break;
                    case WT_CMD_AUTORREFORMAT: autoreformat_item = o; break;
                    case WT_CMD_INSERT_MODE:   insert_mode_item   = o; break;
                    case WT_CMD_RULER:         ruler_item         = o; break;
                    case WT_CMD_MOVE:          move_item          = o; break;
                    case WT_CMD_COPY:          copy_item          = o; break;
                    case WT_CMD_DELETE:        delete_item        = o; break;
                    case WT_CMD_NORMAL:        normal_item        = o; break;
                    case WT_CMD_BOLD:          bold_item          = o; break;
                    case WT_CMD_ITALIC:        italic_item        = o; break;
                    case WT_CMD_UNDERLINE:     underline_item     = o; break;
                    case WT_CMD_FONT_PICK:     font_pick_item     = o; break;
                    case WT_CMD_FIND_NEXT:     find_next_item     = o; break;
                    case WT_CMD_REPLACE_NEXT:  replace_next_item  = o; break;
                    case WT_CMD_SIZE_10: case WT_CMD_SIZE_12: case WT_CMD_SIZE_14:
                    case WT_CMD_SIZE_16: case WT_CMD_SIZE_20: case WT_CMD_SIZE_24:
                        for(unsigned i = 0; i < WT_ITEMS(size_defs); i++)
                            if(size_defs[i].command == it->command) size_defs[i].item = o;
                        break;
                    default: break;
                }
            }

            append_child(pulldown, o);
        }

        append_child(&menu_root, title);
    }
}

/* ----- The document window and its text. GEM Write holds one document at a time in one window,
 * titled with the document's full path, with a vertical scroll bar always shown and the
 * "Page N Line M" status line at the bottom. */

static wt_doc      doc;
static sap_window *doc_win;
static sap_rect    doc_wr;
static sap_surface *the_screen;
static sap_font   *doc_font;           /* the document's typeface; NULL: the default font */
static int         doc_size = 12;      /* the document's type size: the font's em in pixels */
static char        doc_font_name[64] = "ARIMO.TTF"; /* the document's typeface: the FONT chunk's file name (D526) */
static int         space_w = 8;       /* a space's width, for the Tab key's spaces */
static int         grid_w = 8;         /* the symbols-mode cell and the far-left strip's width */
static int         line_h = 16;        /* the document font's line height */
static int         doc_ascent = 12;    /* the default size's baseline offset from the text's top */
static char        last_dir[128] = "C:\\DOCUMENT"; /* GEM Write's document disk and directory */
static wt_inf      personalization; /* WRITE.INF's load: the user's name (D518) */
static char        inf_path[128];   /* WRITE.INF's path, beside the program (D518) */

/* The damage: a full redraw, or the display lines touched since the last draw. */
static bool full_dirty = true;
static int  dirty_lo = -1, dirty_hi = -1;

static bool cursor_on = true;  /* the blinking cursor, toggled by the timer */
static bool mouse_down;
static bool drag_sel;          /* a drag selection is in progress */
static size_t drag_anchor;     /* where the drag pressed */
static bool drag_lines;        /* a far-left-column line selection is in progress */
static int  drag_line0;        /* the line it pressed on */

#define WT_TIMER_BLINK 1

/* The Page menu's toggle states, whose items name the opposite state. */
static bool graphics_on     = true;
static bool autoreformat_on = false;
static bool insert_mode_on  = false;
static bool ruler_on        = false;
static bool bak_on          = true; /* Create *.BAK files (D516): stored here until the file
                                     * commands' .BAK writer honors it */
static int  left_margin     = 0;  /* the left margin, in pixels from the text area's left edge */
static int  right_margin    = -1; /* the right margin; -1: follow the text area's width */
static int  drag_margin     = 0;  /* 1: dragging the left mark, 2: the right one */

/* The Move/Copy click-the-destination state (D512): the selected bytes held for the click that
 * places them, their source range for a Move, and whether the command was Move. */
static uint8_t *place_bytes      = NULL;
static size_t   place_len         = 0;
static size_t   place_src_start   = 0;
static size_t   place_src_end     = 0;
static bool     place_move        = false;

/** The document's page format, from its .FMT companion or the defaults (D501); the Page Format
 * dialog edits it. */
static wt_page_format page_format;

/* The pagination (D505): the cache itself lives in the document (wt_doc_paginate); here only the
 * dirty flag that rebuilds it, the glyphs' bottom within the slot for the page rule's row, and
 * the status font's character width for the line-only status indent. */
static bool pg_dirty = true;
static int  glyph_bottom = 13;
static int  status_adv   = 8;

/* The per-style font cache: the document's own font serves its default family and size, and every
 * other (family, em size) pair a document carries gets its own load, kept here with its metrics so
 * the layout's and the drawing's per-character queries stay cheap. When the cache is full the
 * oldest entry is evicted, round-robin. */
#define WT_FONT_CACHE_MAX 16
static struct
{
    char       name[256]; /* the file name; the default family is doc_font_name */
    int        size;      /* the em in pixels, with 0 read as doc_size */
    sap_font  *font;
    wt_metrics m;
} font_cache[WT_FONT_CACHE_MAX];
static int font_cache_n, font_cache_next;

/* The .SWD INFO creation datetime of the loaded document, kept so a save preserves it; 0 when
 * the document was never saved. */
static uint32_t doc_created;
static bool     doc_modified; /* unsaved changes since the last save (D519) */

/* The caret's pending character style (D531). Zero size and font length mean the document's FONT
 * chunk defaults. An explicit caret command changes none of the document bytes, so the cursor and
 * edit generation identify when the state must instead be resolved again from the text. */
static unsigned     caret_attr;
static unsigned     caret_size;
static char         caret_font[WT_FONT_NAME_MAX + 1];
static size_t       caret_font_len;
static size_t       caret_cursor;
static const uint8_t *caret_buf;
static size_t       caret_len;
static unsigned long caret_gen;
static bool         caret_valid;

/** Resolves the pending style from the text whenever the caret or document changed. A caret-only
 *  command leaves all three identifiers unchanged, preserving its explicit override. */
static void sync_caret_style(void)
{
    const char *font = NULL;

    if(caret_valid && caret_cursor == doc.cursor && caret_gen == doc.edit_gen &&
       caret_buf == doc.buf && caret_len == doc.len) return;

    caret_attr = wt_attr_state_at(&doc, doc.cursor);
    caret_size = wt_size_at(&doc, doc.cursor);
    caret_font_len = wt_font_at(&doc, doc.cursor, &font);

    if(caret_font_len > WT_FONT_NAME_MAX) caret_font_len = WT_FONT_NAME_MAX;
    if(caret_font_len) memcpy(caret_font, font, caret_font_len);
    caret_font[caret_font_len] = 0;

    caret_cursor = doc.cursor;
    caret_buf    = doc.buf;
    caret_len    = doc.len;
    caret_gen    = doc.edit_gen;
    caret_valid  = true;
}

/** Records an explicit caret-only override so the next synchronization does not replace it. */
static void caret_override_mark(void)
{
    caret_cursor = doc.cursor;
    caret_buf    = doc.buf;
    caret_len    = doc.len;
    caret_gen    = doc.edit_gen;
    caret_valid  = true;
}

/** Drops a pending override when another document replaces the current one. */
static void caret_reset(void)
{
    caret_valid = false;
    sync_caret_style();
}

/* The search (D507): the term the last Find remembered, for Find Next; the Find dialog's field and
 * object pool; and the menu item Find Next greys until a term exists. */
static char       find_term[80];
static size_t     find_term_len;
static bool       find_term_valid;
static sap_field  find_field;
static sap_object find_objects[16];

/* The replace (D508): the pair the last Replace remembered, for Replace Next, and the Replace
 *  dialog's fields and object pool. */
static char       repl_term[80];
static size_t     repl_term_len;
static bool       repl_pair_valid;
static sap_field  repl_fields[2];
static sap_object repl_objects[24];

/* The Go To dialog (D509): its two fields and object pool. */
static sap_field  goto_fields[2];
static sap_object goto_objects[16];

/* The Set Tabs & Margins panel (F9): the original's modeless dialog, which the SDK has no API
 * for — sap_dialog_run is modal only — so it is a second window of the app's own, drawn and
 * hit-tested here (D502). */
static sap_window *tabs_win;
static sap_rect    tabs_wr;
static bool        tabs_ruler_was;                  /* the ruler's visibility before the panel */
static sap_rect    tabs_ok_btn, tabs_cancel_btn;    /* the buttons, in screen coordinates */
static int         tabs_hot;                        /* 1: OK under the pointer, 2: Cancel, 0: none */

/* The tab stops, in pixels from the text area's left edge, snapped to the tenth-inch graduation:
 * the ones the document's .FMT companion or the defaults give (D501), plus the ones clicked in.
 * The array's headroom lets adding a stop never depend on having removed one first. */
#define WT_MAX_TAB_STOPS 256
static int tab_stops[WT_MAX_TAB_STOPS];
static int tab_count;

static sap_rect content_rect(sap_handle *h)
{
    sap_rect c       = sap_window_content(h, doc_win);
    sap_rect content = {doc_wr.x + c.x, doc_wr.y + c.y, c.w, c.h};
    return content;
}

/* The status line's strip at the bottom of the content, as tall as a text line plus its padding. */
static int status_height(sap_handle *h)
{
    int hgt = 16;
    sap_draw_text_measure(h, NULL, "", 0, NULL, &hgt);
    return hgt + 6;
}

/** The text area: the content above the status strip, with a small inset. */
/* The ruler is graduated in tenths of an inch at 100 DPI: a tick every 10 pixels, a half-inch mark
 * every 50, a digit every inch. One pixel is one 1/100-inch unit, the own format's unit (D494). */
#define WT_RULER_TENTH 10
#define WT_RULER_INCH  100

/** The ruler band's height above the text: a digits row, a tick row and a symbols row between two
 *  lines; 0 when the ruler is hidden. */
static int ruler_height(sap_handle *h)
{
    if(!ruler_on) return 0;

    int hgt = 16;
    sap_draw_text_measure(h, NULL, "", 0, NULL, &hgt);
    return 2 * hgt + 8;
}

static sap_rect text_area(sap_handle *h)
{
    sap_rect content = content_rect(h);
    int      ruler   = ruler_height(h);
    sap_rect area    = {content.x + 8, content.y + 4 + ruler, content.w - 16,
                        content.h - status_height(h) - 4 - ruler};
    return area;
}

/** The effective right margin: the set one clamped to the text area, or the area's width. */
static int eff_right_margin(sap_handle *h)
{
    sap_rect area = text_area(h);
    int      r    = right_margin >= 0 ? right_margin : area.w;

    if(r > area.w) r = area.w;
    return r;
}

/** The wrap width: between the margins. */
static int wrap_width(sap_handle *h)
{
    return eff_right_margin(h) - left_margin;
}

/** The y of the ruler's symbols row, where the margin marks and tab stops live. */
static int ruler_symbols_y(sap_handle *h)
{
    sap_rect area = text_area(h);
    int     hgt = 16;
    sap_draw_text_measure(h, NULL, "", 0, NULL, &hgt);
    return area.y - ruler_height(h) + 1 + hgt + 6;
}

static void ensure_layout(sap_handle *h);
static void sync_scrollbar(sap_handle *h);
static int  line_repaint_y(int idx);
static int  line_from_y(int y_off);

/** The first visible line, clamped to the document's lines for safe cache reads (D505). */
static int pg_top(void)
{
    int n   = wt_doc_line_count(&doc);
    int top = doc.top;

    if(top < 0) top = 0;
    if(top > n - 1) top = n - 1;
    if(top < 0) top = 0;

    return top;
}

/** The display lines that fit in the text area. With the pagination's variable line slots (D505)
 *  the count is walked over the cache, not divided; without it (out of memory), the uniform
 *  mapping of old. */
static int visible_rows(sap_handle *h)
{
    sap_rect area = text_area(h);
    int      n, top, rows = 0;

    ensure_layout(h);

    if(!doc.pg_y)
    {
        rows = area.h / line_h;
        return rows < 1 ? 1 : rows;
    }

    n   = wt_doc_line_count(&doc);
    top = doc.top < 0 ? 0 : doc.top > n ? n : doc.top;

    while(top + rows < n && doc.pg_y[top + rows] + doc.pg_h[top + rows] - doc.pg_y[top] <= area.h) rows++;

    return rows < 1 ? 1 : rows;
}

static void mark_line(int idx)
{
    if(idx < 0) return;

    if(dirty_lo < 0)
        dirty_lo = dirty_hi = idx;
    else
    {
        if(idx < dirty_lo) dirty_lo = idx;
        if(idx > dirty_hi) dirty_hi = idx;
    }
}

static void mark_full(void)
{
    full_dirty = true;
    pg_dirty   = true;
}

/* ----- Drawing. */

/** The vertical metrics of a font, as font_of_size returns them: the line height, the baseline's
 *  offset from the text's top (a capital's bottom sits on the baseline) and the glyphs' ink
 *  bottom (a descender's). A font that failed to load measures as the default font's. */
static wt_metrics measure_metrics(sap_handle *h, sap_font *f)
{
    wt_metrics m = {16, 12, 13};

    sap_draw_text_measure(h, f, "", 0, NULL, &m.line_h);
    sap_draw_text_measure(h, f, "H", 1, NULL, &m.ascent);
    sap_draw_text_measure(h, f, "g", 1, NULL, &m.ink_bottom);

    if(m.line_h <= 0) m.line_h = 16;
    if(m.ascent <= 0 || m.ascent > m.line_h) m.ascent = m.line_h * 3 / 4;
    if(m.ink_bottom <= 0 || m.ink_bottom > m.line_h) m.ink_bottom = m.line_h - 3;

    return m;
}

/** The font and vertical metrics of a complete character style. Only the document's default family
 *  at its default size aliases doc_font; every other (family, size) pair has its own cache entry.
 *  font is the marker's bytes and font_len its length, NULL and 0 for the document's default. */
static sap_font *font_of_style(sap_handle *h, unsigned size, const char *font, size_t font_len,
                               wt_metrics *m)
{
    char name[256];
    int  s = size == 0 ? doc_size : (int)size;
    int  i;

    if(font && font_len)
    {
        if(font_len >= sizeof(name)) font_len = sizeof(name) - 1;
        memcpy(name, font, font_len);
        name[font_len] = 0;
    }
    else
        snprintf(name, sizeof(name), "%s", doc_font_name);

    if(!font_len && s == doc_size)
    {
        *m = (wt_metrics){line_h, doc_ascent, glyph_bottom};
        return doc_font;
    }

    for(i = 0; i < font_cache_n; i++)
        if(font_cache[i].size == s && !dos64_stricmp(font_cache[i].name, name))
        {
            *m = font_cache[i].m;
            return font_cache[i].font;
        }

    /* A new style: the next free slot, or the round-robin eviction when the cache is full. */
    if(font_cache_n < WT_FONT_CACHE_MAX)
        i = font_cache_n++;
    else
    {
        i = font_cache_next;
        font_cache_next = (font_cache_next + 1) % WT_FONT_CACHE_MAX;
        sap_font_free(h, font_cache[i].font);
    }

    font_cache[i].size = s;
    snprintf(font_cache[i].name, sizeof(font_cache[i].name), "%s", name);
    font_cache[i].font = sap_font_load(h, name, s);
    font_cache[i].m    = measure_metrics(h, font_cache[i].font);

    *m = font_cache[i].m;
    return font_cache[i].font;
}

/** The size-only form, for the original callbacks and the document's default family. */
static sap_font *font_of_size(sap_handle *h, unsigned size, wt_metrics *m)
{
    return font_of_style(h, size, NULL, 0, m);
}

/** The layout's metrics query (D524): the vertical metrics of an em size, through the same cache
 *  the drawing uses. */
static wt_metrics size_metrics_cb(unsigned size, void *ctx)
{
    wt_metrics m;

    font_of_size((sap_handle *)ctx, size, &m);
    return m;
}

/** The style-aware metrics query: the same cache, keyed by family as well as size. */
static wt_metrics style_metrics_cb(unsigned size, const char *font, size_t font_len, void *ctx)
{
    wt_metrics m;

    font_of_style((sap_handle *)ctx, size, font, font_len, &m);
    return m;
}

/** The display width of one UTF-8 character, for doc.c's column functions: its own advance in
 *  the font of the em size governing it, measured per character as the original's proportional
 *  width table does; in symbols mode every byte is one grid cell. The handle comes through the
 *  callback's context. */
static int char_advance_style(const uint8_t *utf8, size_t len, unsigned size, const char *font,
                              size_t font_len, void *ctx)
{
    sap_handle *h = (sap_handle *)ctx;
    wt_metrics  m;
    sap_font   *f;
    int         w = 0;

    if(doc.symbols || !h) return grid_w;

    f = font_of_style(h, size, font, font_len, &m);

    if(f) sap_draw_text_measure(h, f, (const char *)utf8, len, &w, NULL);

    return w > 0 ? w : grid_w;
}

/** The size-only form, for the original callback and the document's default family. */
static int char_advance(const uint8_t *utf8, size_t len, unsigned size, void *ctx)
{
    return char_advance_style(utf8, len, size, NULL, 0, ctx);
}

/** Measures the document font's grid cell, its line height and a space's width. */
static void rebuild_advances(sap_handle *h)
{
    sap_draw_text_measure(h, doc_font, "0", 1, &grid_w, NULL);

    if(grid_w <= 0) grid_w = 8;

    sap_draw_text_measure(h, doc_font, "", 0, NULL, &line_h);

    if(line_h <= 0) line_h = 16;

    sap_draw_text_measure(h, doc_font, " ", 1, &space_w, NULL);

    if(space_w <= 0) space_w = grid_w;

    /* The glyphs' bottom within the slot, for the page break rule's row, and the status font's
     * character width, for the line-only status indent (D505). */
    sap_draw_text_measure(h, doc_font, "g", 1, NULL, &glyph_bottom);

    if(glyph_bottom <= 0 || glyph_bottom > line_h) glyph_bottom = line_h - 3;

    /* The baseline's offset from the text's top: a capital's bottom sits on it. */
    sap_draw_text_measure(h, doc_font, "H", 1, NULL, &doc_ascent);

    if(doc_ascent <= 0 || doc_ascent > line_h) doc_ascent = line_h * 3 / 4;

    sap_draw_text_measure(h, NULL, "0", 1, &status_adv, NULL);

    if(status_adv <= 0) status_adv = 8;

    pg_dirty = true;
}

/** The display line idx and the cursor's line, 0-based. */
static int cursor_line(void)
{
    wt_line ln;
    return wt_doc_line_of(&doc, doc.cursor, &ln);
}

/** Draws one cell's character with its attribute effects, in the font of the em size governing
 *  it. */
static void draw_cell_char(sap_handle *h, sap_font *font, const uint8_t *utf8, size_t len, unsigned state,
                           int x, int y, const sap_theme *theme)
{
    sap_text_attr attr;

    memset(&attr, 0, sizeof(attr));

    if(state & WT_ATTR_BOLD)      attr.effects |= SAP_TEXT_BOLD;
    if(state & WT_ATTR_ITALIC)    attr.effects |= SAP_TEXT_ITALIC;
    if(state & WT_ATTR_UNDERLINE) attr.effects |= SAP_TEXT_UNDERLINED;

    sap_draw_text_ex(h, the_screen, font, x, y, (const char *)utf8, len, theme->text,
                     (sap_colour){0, 0, 0, 0}, attr.effects ? &attr : NULL);
}

/* ----- The attribute symbols' marker glyphs, drawn as fills on the cell grid (Ctrl+F3 mode). The
 * original's captures give the bowties and the down-triangle exactly; the italic marker's arrow and
 * the pilcrow are close approximations at this cell size. */

static void glyph_tri_right(sap_handle *h, int x, int y, int w, int hgt, sap_colour c)
{
    for(int r = 0; r < hgt; r++)
    {
        int t    = r < hgt / 2 ? r : hgt - 1 - r;
        int span = (t + 1) * w / (hgt / 2 + 1);

        if(span > 0) sap_draw_fill(h, the_screen, (sap_rect){x, y + r, span, 1}, c);
    }
}

static void glyph_tri_left(sap_handle *h, int x, int y, int w, int hgt, sap_colour c)
{
    for(int r = 0; r < hgt; r++)
    {
        int t    = r < hgt / 2 ? r : hgt - 1 - r;
        int span = (t + 1) * w / (hgt / 2 + 1);

        if(span > 0) sap_draw_fill(h, the_screen, (sap_rect){x + w - span, y + r, span, 1}, c);
    }
}

static void glyph_tri_down(sap_handle *h, int x, int y, int w, int hgt, sap_colour c)
{
    for(int r = 0; r < hgt; r++)
    {
        int span = (r + 1) * w / hgt;

        sap_draw_fill(h, the_screen, (sap_rect){x + (w - span) / 2, y + r, span, 1}, c);
    }
}

/** The bold marker: an asymmetric bowtie when it turns bold on, a symmetric one when it turns it
 *  off, as the original's captures show. */
static void glyph_bowtie(sap_handle *h, int x, int y, int w, int hgt, sap_colour c, bool on)
{
    int lw = on ? (w * 3) / 5 : w / 2;

    glyph_tri_right(h, x, y, lw, hgt, c);
    glyph_tri_left(h, x + lw, y, w - lw, hgt, c);
}

/** The italic marker: a diagonal arrow (approximation of the original's flag-like glyph). */
static void glyph_arrow(sap_handle *h, int x, int y, int w, int hgt, sap_colour c)
{
    for(int i = 0; i < w && i < hgt; i++)
    {
        int yy = y + hgt - 1 - i * (hgt - 1) / (w > 1 ? w - 1 : 1);
        sap_draw_fill(h, the_screen, (sap_rect){x + i, yy, 1, 1}, c);
    }

    sap_draw_fill(h, the_screen, (sap_rect){x + w - 3, y, 3, 1}, c);
    sap_draw_fill(h, the_screen, (sap_rect){x + w - 1, y, 1, 3}, c);
}

/** The paragraph-end marker: a pilcrow (approximation). */
static void glyph_pilcrow(sap_handle *h, int x, int y, int w, int hgt, sap_colour c)
{
    int top = hgt / 2;

    for(int r = 0; r < top; r++)
    {
        int inset = (r == 0 || r == top - 1) ? 1 : 0;
        sap_draw_fill(h, the_screen, (sap_rect){x + 1 + inset, y + r, w - 2 - 2 * inset, 1}, c);
    }

    sap_draw_fill(h, the_screen, (sap_rect){x + 2, y + top, 1, hgt - top}, c);
    sap_draw_fill(h, the_screen, (sap_rect){x + w - 3, y + top, 1, hgt - top}, c);
}

/** One cell of the symbols mode: marker glyphs for the attribute bytes, characters for the rest.
 *  Tracks the attribute state through the toggles and the paragraph-end reset. */
/** One byte's cell in symbols mode: the payloads as a byte view — the markers as glyphs, the
 *  UTF-8 lead and continuation bytes as blocks, the ASCII bytes as their characters. */
static void draw_symbols_cell(sap_handle *h, uint8_t b, unsigned state, int x, int y, const sap_theme *theme)
{
    sap_colour ink = theme->text;

    switch(b)
    {
        case WT_MARK_ATTR:    glyph_bowtie(h, x, y, grid_w, line_h, ink, true); return;
        case WT_MARK_TAB:     glyph_arrow(h, x, y, grid_w, line_h, ink); return;
        case WT_MARK_COMMAND: glyph_tri_down(h, x, y, grid_w, line_h, ink); return;
        case WT_MARK_PICTURE: glyph_pilcrow(h, x, y, grid_w, line_h, ink); return;
        default: break;
    }

    if(b < 0x20)
    {
        sap_draw_fill(h, the_screen, (sap_rect){x + grid_w / 2 - 1, y + line_h / 2 - 1, 2, 2}, ink);
        return;
    }

    if(b >= 0x80)
    {
        sap_draw_fill(h, the_screen, (sap_rect){x + 1, y + 1, grid_w - 2, line_h - 2}, ink);
        return;
    }

    draw_cell_char(h, doc_font, &b, 1, state, x, y, theme);
}

/** Draws one display line: its cells at their per-character widths with their attribute effects,
 *  the selection inverted, the marker glyphs in symbols mode, and the cursor when it rests here. */
/** The uploaded bitmap of a picture, cached by the document's picture generation (D514): the
 *  host copies the rows on upload, so the cache only follows the store's changes. The mask is
 *  NULL — every pixel is drawn, the image's set bits in the foreground, the clear ones in the
 *  background. */
static sap_bitmap *picture_bitmap(sap_handle *h, const wt_picture *pic)
{
    static struct
    {
        uint16_t    id;
        sap_bitmap *b;
    } cache[16];
    static int      count;
    static unsigned gen;
    int             i;

    if(gen != doc.pics_gen)
    {
        for(i = 0; i < count; i++) sap_draw_bitmap_free(h, cache[i].b);

        count = 0;
        gen   = doc.pics_gen;
    }

    for(i = 0; i < count; i++)
        if(cache[i].id == pic->id) return cache[i].b;

    if(count >= (int)(sizeof(cache) / sizeof(cache[0]))) return NULL;

    cache[count].b = sap_draw_bitmap_upload(h, &(sap_1bit_bitmap){pic->w, pic->h, NULL, pic->rows});

    if(!cache[count].b) return NULL;

    cache[count].id = pic->id;
    return cache[count++].b;
}

/** Draws a picture anchor's group (D514): the picture over its slots at the text's left margin,
 *  or, with graphics off, the original's placeholder — a dither over the slots with the note the
 *  original's ..GEM line carries, generated from the picture's record rather than stored text,
 *  our anchors being markers, not ".." lines (a recorded departure). Called for every line of the
 *  group, so a damage anywhere in it repaints the picture whole. */
static void draw_picture(sap_handle *h, int aidx, const sap_theme *theme)
{
    wt_line          ln;
    sap_rect         area = text_area(h);
    uint16_t         id;
    const wt_picture *pic;
    int              y, n;

    if(!wt_doc_line_at(&doc, aidx, &ln) || ln.end - ln.start < 2) return;

    id  = doc.buf[ln.start + 1];
    pic = wt_doc_picture_find(&doc, id);
    y   = area.y + doc.pg_y[aidx] - doc.pg_y[pg_top()];
    n   = wt_doc_picture_lines(&doc, id);

    /* The group's height: its lines' own slots (D524). */
    int gh = 0, gn = wt_doc_line_count(&doc);

    for(int j = 0; j < n && aidx + j < gn; j++) gh += doc.pg_h[aidx + j];

    if(!graphics_on)
    {
        static const sap_pattern dither = {{0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}};
        char note[192];

        sap_draw_pattern_fill(h, the_screen, (sap_rect){area.x, y, area.w, gh}, &dither,
                              theme->text, theme->paper);

        if(pic)
        {
            int tw = 0, th = 0;

            snprintf(note, sizeof(note), WT_STR(WT_STR_PIC_NOTE), n, pic->source);
            sap_draw_text_measure(h, NULL, note, strlen(note), &tw, &th);

            /* The note on a paper strip, as the original's ..GEM line sits on plain paper
               above its placeholder rather than over the dither. */
            sap_draw_fill(h, the_screen,
                          (sap_rect){area.x + left_margin - 2, y, tw + 4, th > 0 ? th : line_h},
                          theme->paper);
            sap_draw_text(h, the_screen, NULL, area.x + left_margin, y + 2, note, strlen(note),
                          theme->text, (sap_colour){0, 0, 0, 0});
        }

        return;
    }

    if(!pic) return;

    sap_draw_bitmap_draw(h, the_screen, picture_bitmap(h, pic), area.x + left_margin, y,
                         theme->text, theme->paper);
}

static void draw_text_line(sap_handle *h, int idx, const sap_theme *theme)
{
    wt_line ln;
    sap_rect area = text_area(h);

    if(!wt_doc_line_at(&doc, idx, &ln)) return;

    if(!doc.pg_y) return; /* out of memory: no pagination cache, nothing drawn */

    int y  = area.y + doc.pg_y[idx] - doc.pg_y[pg_top()];
    int fy = area.y + line_repaint_y(idx);

    /* The line's slot, including the leading gap a page break opens above it (D505). */
    sap_draw_fill(h, the_screen, (sap_rect){area.x - 4, fy, area.w + 8, y + doc.pg_h[idx] - fy},
                  theme->paper);

    /* The page break rule above this line: a hairline across the whole text width immediately
     * below the previous line's glyphs, as the original draws it (D505). */
    if(doc.pg_break[idx] && idx > doc.top)
    {
        wt_line pln;
        int     pbot = glyph_bottom;

        if(wt_doc_line_at(&doc, idx - 1, &pln)) pbot = pln.ink_bottom;

        sap_draw_fill(h, the_screen,
                      (sap_rect){area.x - 4, area.y + doc.pg_y[idx - 1] - doc.pg_y[pg_top()] + pbot + 1,
                                 area.w + 8, 1},
                      theme->text);
    }

    /* A picture anchor's line: the slot is filled above, and the picture (or the graphics-off
       placeholder) is drawn from the group's first line over all its slots (D514). */
    if(!doc.symbols)
    {
        int aidx = wt_doc_anchor_line(&doc, idx);

        if(aidx >= 0)
        {
            draw_picture(h, aidx, theme);
            return;
        }
    }

    unsigned    state = wt_attr_state_at(&doc, ln.start);
    unsigned    cur_size = doc.symbols ? 0 : wt_size_at(&doc, ln.start);
    const char *cur_font = NULL;
    size_t      cur_font_len = doc.symbols ? 0 : wt_font_at(&doc, ln.start, &cur_font);
    int         x = area.x + left_margin;
    size_t      p = ln.start;

    while(p < ln.end)
    {
        uint8_t b = doc.buf[p];

        if(doc.symbols)
        {
            draw_symbols_cell(h, b, wt_attr_state_at(&doc, p), x, y, theme);
            x += grid_w;
            p++;
            continue;
        }

        if(b == WT_MARK_ATTR && p + 1 < ln.end)
        {
            /* An explicit attribute marker: the state it sets, applied idempotently. */
            unsigned m   = doc.buf[p + 1];
            unsigned bit = wt_attr_bit(m & 0x7F);

            if(bit)
            {
                if(m & 0x80) state |= bit;
                else         state &= ~bit;
            }

            p += 2;
            continue;
        }

        if(b == WT_MARK_SIZE && p + 1 < ln.end)
        {
            cur_size = wt_size_decode(doc.buf[p + 1]); /* the em size it sets, 0 the default */
            p += 2;
            continue;
        }

        if(b == WT_MARK_FONT && p + 1 < ln.end)
        {
            cur_font_len = wt_font_marker(doc.buf + p, ln.end - p, &cur_font);
            p += wt_marker_len(doc.buf + p, ln.end - p);
            continue;
        }

        if(b < 0x20)
        {
            p += wt_marker_len(doc.buf + p, ln.end - p); /* another marker: no cell, not drawn */
            continue;
        }

        {
            uint32_t  cp;
            size_t    clen = wt_utf8_decode(doc.buf + p, ln.end - p, &cp);
            wt_metrics m;
            sap_font *f = font_of_style(h, cur_size, cur_font, cur_font_len, &m);

            /* Baseline alignment (D524): every span sits on the line's shared baseline, so a
             * smaller size starts lower than the line's top. */
            draw_cell_char(h, f, doc.buf + p, clen, state, x, y + ln.baseline - m.ascent, theme);
            x += char_advance_style(doc.buf + p, clen, cur_size, cur_font, cur_font_len, doc.advance_style_ctx);
            p += clen;
        }
    }

    /* The selection, inverted over its cells. */
    if(!doc.symbols)
    {
        size_t ss, se;

        if(wt_doc_selection(&doc, &ss, &se))
        {
            size_t a = ss > ln.start ? ss : ln.start;
            size_t b = se < ln.end ? se : ln.end;

            if(a < b)
            {
                int x0 = area.x + left_margin + wt_doc_col_of(&doc, &ln, a);
                int x1 = area.x + left_margin + wt_doc_col_of(&doc, &ln, b);

                if(x1 > x0)
                    sap_draw_invert(h, the_screen, (sap_rect){x0, y, x1 - x0, ln.height});
            }
        }
    }

    if(cursor_on && idx == cursor_line())
    {
        int         ccol = wt_doc_col_of(&doc, &ln, doc.cursor);
        wt_metrics  m;
        unsigned    csz = doc.symbols ? 0 : wt_size_at(&doc, doc.cursor);
        const char *cfont = NULL;
        size_t      cfont_len = doc.symbols ? 0 : wt_font_at(&doc, doc.cursor, &cfont);

        if(!doc.symbols && caret_valid && caret_cursor == doc.cursor)
        {
            csz       = caret_size;
            cfont     = caret_font;
            cfont_len = caret_font_len;
        }

        font_of_style(h, csz, cfont, cfont_len, &m);

        /* The cursor bar follows the size at its position, baseline-aligned as the text is. */
        sap_draw_fill(h, the_screen,
                      (sap_rect){area.x + left_margin + ccol, y + ln.baseline - m.ascent, 2, m.line_h},
                      theme->text);
    }
}

/* ----- The Move/Copy click-the-destination model (D512). ----- */

/** The I-beam pointer for placing a Move/Copy, in the host's mask form (D410): 16 rows of the
 *  screen mask (a clear bit draws black, a set bit leaves the screen) then 16 of the cursor mask
 *  (a set bit inverts), so the fill is black and the outline white, as the host's own shapes are.
 *  The original turns its pointer into an I-beam for Move and Copy; the standardized shapes have
 *  no I-beam, so this one is the application's own. */
static const uint16_t ibeam_masks[32] = {
    0xF81F, 0xF81F, 0xFC3F, 0xFC3F, 0xFC3F, 0xFC3F, 0xFC3F, 0xFC3F,
    0xFC3F, 0xFC3F, 0xFC3F, 0xFC3F, 0xFC3F, 0xFC3F, 0xF81F, 0xF81F,
    0x0420, 0x0420, 0x0240, 0x0240, 0x0240, 0x0240, 0x0240, 0x0240,
    0x0240, 0x0240, 0x0240, 0x0240, 0x0240, 0x0240, 0x0420, 0x0420
};

/** Shows or hides the placing state's pointer: the I-beam while it lasts, the arrow back after. */
static void place_pointer(sap_handle *h, bool on)
{
    if(on) sap_pointer_custom(h, 7, 8, ibeam_masks);
    else sap_pointer_shape(h, SAP_POINTER_ARROW);
}

/** Leaves the placing state without placing: the held bytes freed, the arrow back. */
static void place_cancel(sap_handle *h)
{
    free(place_bytes);
    place_bytes = NULL;
    place_len   = 0;
    place_pointer(h, false);
    mark_full();
}

/** Places the held bytes at the cursor, the click that ends a Move/Copy: for a Move the source
 *  range goes first and the target adjusts past it, a target inside the source clamping to its
 *  start (an assumption, the original's behavior there unobserved). The selection is consumed. */
static void place_at_cursor(sap_handle *h)
{
    size_t target = doc.cursor;

    if(place_move)
    {
        if(target > place_src_end) target -= place_src_end - place_src_start;
        else if(target > place_src_start) target = place_src_start;

        wt_doc_replace(&doc, place_src_start, place_src_end, (const uint8_t *)"", 0);
    }

    doc.cursor = target;
    wt_doc_insert(&doc, place_bytes, place_len);
    doc_modified = true;

    free(place_bytes);
    place_bytes = NULL;
    place_len   = 0;

    wt_doc_sel_clear(&doc);
    place_pointer(h, false);
    mark_full();
    sync_scrollbar(h);
}

/** The status line: "Page N Line M" with the page and the line within it of the cursor's display
 *  line (D505); in symbols mode the original's note instead. With pagination off the original
 *  blanks the page field and counts the lines from the document's start, the line number keeping
 *  its column. On an embedded command line the original shows the page alone, the line field
 *  blank, and on a ..page command the page it ends with the page's capacity as the line (D506). */
static void draw_status(sap_handle *h, const sap_theme *theme)
{
    sap_rect content = content_rect(h);
    int      sh      = status_height(h);
    sap_rect status  = {content.x, content.y + content.h - sh, content.w, sh};
    char     text[64];
    int      x = status.x + 8;

    sap_draw_fill(h, the_screen, status, theme->paper);
    sap_draw_fill(h, the_screen, (sap_rect){status.x, status.y, status.w, 1}, theme->text);

    if(place_len)
        /* The placing state's hint, where the original's pointer alone says it (D512). */
        snprintf(text, sizeof(text), "%s", WT_STR(place_move ? WT_STR_PLACE_MOVE : WT_STR_PLACE_COPY));
    else if(doc.symbols)
        snprintf(text, sizeof(text), "%s", WT_STR(WT_STR_SYMBOLS_NOTE));
    else if(page_format.pagination && doc.pg_y)
    {
        int idx = cursor_line();

        if(doc.pg_line[idx] > 0)
            snprintf(text, sizeof(text), WT_STR(WT_STR_STATUS), doc.pg_page[idx], doc.pg_line[idx]);
        else
            /* A command line's status is the page alone, the line field blank (D506). */
            snprintf(text, sizeof(text), WT_STR(WT_STR_STATUS_PAGE), doc.pg_page[idx]);
    }
    else
    {
        snprintf(text, sizeof(text), WT_STR(WT_STR_STATUS_LINE), cursor_line() + 1);
        x += 10 * status_adv;
    }

    sap_draw_text(h, the_screen, NULL, x, status.y + 4, text, strlen(text), theme->text,
                  (sap_colour){0, 0, 0, 0});
}

/** A 7-pixel diamond centered at (cx, cy), the tab stop mark. */
static void draw_diamond(sap_handle *h, int cx, int cy, sap_colour c)
{
    for(int r = 0; r < 7; r++)
    {
        int w = r < 3 ? 2 * r + 1 : 2 * (6 - r) + 1;
        sap_draw_fill(h, the_screen, (sap_rect){cx - w / 2, cy - 3 + r, w, 1}, c);
    }
}

/** Draws the ruler band above the text: the graduation between two full-width lines — a tick every
 *  tenth of an inch, a taller mark at each half inch, a digit at each inch. The symbols row (margin
 *  marks and tab stops) comes with its own increment. */
static void draw_ruler(sap_handle *h, const sap_theme *theme)
{
    if(!ruler_on) return;

    sap_rect area    = text_area(h);
    sap_rect content = content_rect(h);
    int     hgt = 16;
    sap_draw_text_measure(h, NULL, "", 0, NULL, &hgt);

    int top       = area.y - ruler_height(h);
    int digits_y  = top + 1;
    int ticks_y   = digits_y + hgt;
    int symbols_y = ruler_symbols_y(h);

    sap_draw_fill(h, the_screen, (sap_rect){content.x, top, content.w, 1}, theme->text);
    sap_draw_fill(h, the_screen, (sap_rect){content.x, symbols_y + hgt, content.w, 1}, theme->text);

    for(int x = 0; x <= area.w; x += WT_RULER_TENTH)
    {
        int tall = (x % WT_RULER_INCH) == 0 ? 6 : (x % (WT_RULER_INCH / 2)) == 0 ? 4 : 2;

        sap_draw_fill(h, the_screen, (sap_rect){area.x + x, ticks_y + 6 - tall, 1, tall}, theme->text);

        if((x % WT_RULER_INCH) == 0)
        {
            char label[8];
            snprintf(label, sizeof(label), "%d", x / WT_RULER_INCH);
            sap_draw_text(h, the_screen, NULL, area.x + x + 2, digits_y, label, strlen(label),
                          theme->text, (sap_colour){0, 0, 0, 0});
        }
    }

    /* The margin marks: ">" at the left margin, "<" at the right one, dragged on this row. */
    sap_draw_text(h, the_screen, NULL, area.x + left_margin - 4, symbols_y, ">", 1, theme->text,
                  (sap_colour){0, 0, 0, 0});
    sap_draw_text(h, the_screen, NULL, area.x + eff_right_margin(h) - 4, symbols_y, "<", 1,
                  theme->text, (sap_colour){0, 0, 0, 0});

    /* The tab stops, as diamonds centered on their position. */
    for(int i = 0; i < tab_count; i++)
        if(tab_stops[i] <= area.w)
            draw_diamond(h, area.x + tab_stops[i], symbols_y + hgt / 2, theme->text);
}

/** Refreshes the display lines at the current width when the document or the width changed, and
 *  the pagination (D505) when the layout or the page format did; a no-op while all are clean. */
static void ensure_layout(sap_handle *h)
{
    bool was_dirty = doc.layout_dirty;
    int  spacing, capacity = 0, leading = 0;

    doc.line_h = line_h; /* the anchors' line counts follow the font's height (D514) */

    wt_doc_layout(&doc, wrap_width(h));

    if(!was_dirty && !pg_dirty) return;

    spacing = page_format.line_spacing > 0 ? page_format.line_spacing : 1;

    if(page_format.pagination)
    {
        int printer = page_format.ends_on - page_format.begins_on + 1;

        if(printer < 1) printer = 1;

        capacity = (printer + spacing - 1) / spacing;
        if(capacity < 1) capacity = 1;

        /* The gap a break opens: a line height plus 8 pixels between the pages, when the line
         * spacing leaves no room (D505). */
        leading = line_h + 8 - line_h * spacing;
        if(leading < 0) leading = 0;
    }

    if(wt_doc_paginate(&doc, spacing, capacity, leading)) pg_dirty = false;
}

/** The y offset within the text area where a line's repaint starts: the top of its leading gap,
 *  so a page break's rule and gap are repainted together with the line (D505). */
static int line_repaint_y(int idx)
{
    int n, top;

    if(!doc.pg_y) return (idx - doc.top) * line_h;

    n = wt_doc_line_count(&doc);
    if(idx < 0) idx = 0;
    if(idx > n - 1) idx = n - 1;
    if(idx < 0) idx = 0;

    top = pg_top();

    if(idx > top) return doc.pg_y[idx - 1] + doc.pg_h[idx - 1] - doc.pg_y[top];
    return doc.pg_y[idx] - doc.pg_y[top];
}

/** The display line at a text-area y offset, as the mouse maps it: the line whose slot contains
 *  the offset, clamped to the document's lines (D505). */
static int line_from_y(int y_off)
{
    int n, target, idx, top;

    if(!doc.pg_y) return doc.top + y_off / line_h;

    n = wt_doc_line_count(&doc);
    if(n < 1) return 0;

    top    = pg_top();
    target = doc.pg_y[top] + y_off;
    idx    = top;

    while(idx > 0 && doc.pg_y[idx - 1] + doc.pg_h[idx - 1] > target) idx--;
    while(idx + 1 < n && doc.pg_y[idx] + doc.pg_h[idx] <= target) idx++;

    return idx;
}

static void draw_doc(sap_handle *h)
{
    const sap_theme *theme   = sap_theme_get(h);
    sap_rect         content = content_rect(h);

    if(!doc_win) return;

    sync_caret_style();
    ensure_layout(h);

    sap_draw_set_window(h, doc_win);

    if(full_dirty)
    {
        int rows = visible_rows(h);

        sap_draw_fill(h, the_screen, content, theme->paper);

        for(int i = 0; i < rows; i++) draw_text_line(h, doc.top + i, theme);

        /* A picture whose first lines are scrolled above the top is drawn from above the text area: the inset
         * above the text and the ruler go over what of it spilled there. */
        sap_rect area = text_area(h);

        sap_draw_fill(h, the_screen, (sap_rect){content.x, content.y, content.w, area.y - content.y}, theme->paper);
        draw_ruler(h, theme);

        draw_status(h, theme);
        sap_draw_flush(h, content);

        full_dirty   = false;
        dirty_lo     = -1;
        dirty_hi     = -1;
        return;
    }

    if(dirty_lo >= 0)
    {
        /* The damaged lines through the status strip, as one rectangle: the lines in between keep
         * their pixels, the flush only presents them. */
        sap_rect area = text_area(h);
        int      rows = visible_rows(h);
        int      lo   = dirty_lo < doc.top ? doc.top : dirty_lo;
        int      hi   = dirty_hi >= doc.top + rows ? doc.top + rows - 1 : dirty_hi;
        int      y    = area.y;

        /* One line above, so a page break's rule and leading gap in its slot are repainted. */
        if(lo > doc.top) lo--;

        if(lo <= hi && hi >= doc.top && lo < doc.top + rows)
            y = area.y + line_repaint_y(lo);

        sap_rect dmg = {content.x, y, content.w, content.y + content.h - y};

        sap_draw_clip(h, the_screen, dmg);

        if(lo <= hi && hi >= doc.top && lo < doc.top + rows)
            for(int i = lo; i <= hi; i++) draw_text_line(h, i, theme);

        /* A damage that reaches the text's end clears what is below it: lines an edit took away, as a joined
         * paragraph or an unwrapped line, are not drawn over by any other. */
        int n = wt_doc_line_count(&doc);

        if(doc.pg_y && dirty_hi >= n - 1)
        {
            int end_y = n > 0 ? area.y + doc.pg_y[n] - doc.pg_y[pg_top()] : area.y;

            if(end_y < y) end_y = y;
            if(end_y < area.y + area.h)
                sap_draw_fill(h, the_screen, (sap_rect){area.x - 4, end_y, area.w + 8, area.y + area.h - end_y},
                              theme->paper);
        }

        draw_status(h, theme);
        sap_draw_flush(h, dmg);
        sap_draw_unclip(h, the_screen);

        dirty_lo = -1;
        dirty_hi = -1;
    }
}

/* ----- The scroll bar and the cursor's visibility. */

static void sync_scrollbar(sap_handle *h)
{
    int rows, total;

    ensure_layout(h);

    rows  = visible_rows(h);
    total = wt_doc_line_count(&doc);

    if(doc.top > total - rows) doc.top = total - rows;
    if(doc.top < 0) doc.top = 0;

    /* One line at least, so the bar stays shown as GEM Write's does even when the text fits. */
    if(total < 1) total = 1;

    sap_window_set_vscroll(h, doc_win, (sap_scroll){total, rows, doc.top});
}

/** Scrolls so the cursor's line is visible. */
static void ensure_visible(sap_handle *h)
{
    int idx  = cursor_line();
    int rows = visible_rows(h);

    if(idx < doc.top)
    {
        doc.top = idx;
        mark_full();
    }
    else if(idx >= doc.top + rows)
    {
        doc.top = idx - rows + 1;
        mark_full();
    }
}

/** After the cursor moved or the text changed: keep it visible, repair the lines touched. A live
 *  selection follows the cursor and a fixed one can span many lines, so either way the whole text
 *  is repaired when there is one. */
static void cursor_moved(sap_handle *h, int old_line)
{
    size_t s, e;

    ensure_layout(h);
    ensure_visible(h);

    if(wt_doc_selection(&doc, &s, &e))
        mark_full();
    else
    {
        mark_line(old_line);
        mark_line(cursor_line());
    }

    sync_scrollbar(h);
}

/* ----- The window. */

static void doc_open_window(sap_handle *h)
{
    sap_rect desktop = sap_desktop_rect(h);

    if(desktop.w <= 0 || desktop.h <= 0) desktop = (sap_rect){0, 0, 640, 480};

    int w = desktop.w - 48, hgt = desktop.h - 96;

    if(w > desktop.w) w = desktop.w;
    if(hgt > desktop.h) hgt = desktop.h;
    if(w < 160) w = 160;
    if(hgt < 120) hgt = 120;

    doc_wr = (sap_rect){desktop.x + (desktop.w - w) / 2, desktop.y + (desktop.h - hgt) / 2, w, hgt};

    doc_win = sap_window_create(h, doc_wr, WT_STR(WT_STR_UNTITLED_TITLE));

    if(!doc_win) return;

    sap_window_show(h, doc_win, true);
    sync_scrollbar(h);
    mark_full();
}

/* ----- The commands. Quit, Info, New and Open answer; the rest answer when their own increments
 * come, and the Page menu's toggles swap their texts now, as the interface shows them. */

static void sync_toggle_texts(void)
{
    if(graphics_item) graphics_item->text = WT_STR(graphics_on ? WT_STR_MENU_GRAPHICS_OFF : WT_STR_MENU_GRAPHICS_ON);
    if(autoreformat_item)
        autoreformat_item->text = WT_STR(autoreformat_on ? WT_STR_MENU_AUTOREFORMAT_OFF : WT_STR_MENU_AUTOREFORMAT_ON);
    if(insert_mode_item)
        insert_mode_item->text = WT_STR(insert_mode_on ? WT_STR_MENU_INSERT_MODE_OFF : WT_STR_MENU_INSERT_MODE_ON);
    if(ruler_item) ruler_item->text = WT_STR(ruler_on ? WT_STR_MENU_HIDE_RULER : WT_STR_MENU_SHOW_RULER);
}

/** Applies a format to the ruler's pixel state and remembers its page format (D501). The file's
 * columns are tenths of an inch, the ruler's own graduation, so a column is WT_RULER_TENTH pixels;
 * the marks' columns are 1-based, the pixels 0-based from the text area's left edge. Opening or
 * creating a document hides the ruler, as the reset has always done. */
static void apply_format(const wt_fmt *fmt)
{
    ruler_on     = false;
    left_margin  = fmt->left_col > 0 ? (fmt->left_col - 1) * WT_RULER_TENTH : 0;
    right_margin = fmt->right_col > 0 ? (fmt->right_col - 1) * WT_RULER_TENTH : -1;
    drag_margin  = 0;

    tab_count = fmt->tab_count < WT_MAX_TAB_STOPS ? fmt->tab_count : WT_MAX_TAB_STOPS;

    for(int i = 0; i < tab_count; i++) tab_stops[i] = (fmt->tab_cols[i] - 1) * WT_RULER_TENTH;

    page_format = fmt->page;

    sync_toggle_texts();
}

/** Loads the document's format: its .FMT companion when it has one, and the new-document defaults
 * — WRITE.FMT's content, the template the original falls back to — when it has not (D501). */
static void load_format(const char *doc_path)
{
    wt_fmt fmt;
    char   path[128];

    if(!doc_path || !wt_fmt_path_for(doc_path, path, sizeof(path)) || !wt_fmt_load(&fmt, path))
        wt_fmt_defaults(&fmt);

    apply_format(&fmt);
}

/** Edit's Move, Copy and Delete act on a selection and dim without one. The Font menu's commands
 *  stay enabled without a selection because they set the caret's pending style (D531). Selection
 *  and style commands are disabled while the symbols show, as the original's status note has it. */
static void sync_menu_states(void)
{
    size_t s, e;
    bool   sel = !doc.symbols && wt_doc_selection(&doc, &s, &e);
    sap_object *edit_sel_items[] = {move_item, copy_item, delete_item};
    sap_object *style_items[] = {font_pick_item, normal_item, bold_item, italic_item, underline_item};

    for(unsigned i = 0; i < sizeof(edit_sel_items) / sizeof(edit_sel_items[0]); i++)
        if(edit_sel_items[i]) edit_sel_items[i]->state = sel ? 0 : SAP_OBJ_STATE_DISABLED;

    for(unsigned i = 0; i < sizeof(style_items) / sizeof(style_items[0]); i++)
        if(style_items[i]) style_items[i]->state = doc.symbols ? SAP_OBJ_STATE_DISABLED : 0;

    /* Find Next repeats a search not made yet, so the original greys it until a term exists (D507). */
    if(find_next_item) find_next_item->state = find_term_valid && !doc.symbols ? 0 : SAP_OBJ_STATE_DISABLED;

    /* Replace Next repeats a replace not made yet, so the original greys it until a pair exists. */
    if(replace_next_item) replace_next_item->state = repl_pair_valid && !doc.symbols ? 0 : SAP_OBJ_STATE_DISABLED;
}

/** Ticks the Font menu's size item: the selection's size when the selection is uniform in it,
 *  the caret's pending size when there is no selection, and no item when the selection mixes
 *  sizes (D524, D531). */
static void sync_size_marks(void)
{
    int    tick;
    size_t s, e;

    sync_caret_style();
    tick = caret_size ? (int)caret_size : doc_size;

    if(!doc.symbols && wt_doc_selection(&doc, &s, &e))
    {
        /* One walk over the selection: the size state tracked as the drawing tracks it, the
         * paragraph ends resetting it to the default. */
        unsigned cur = wt_size_at(&doc, s), first = 0;
        bool     have_first = false, uniform = true;
        size_t   p = s;

        while(p < e)
        {
            uint8_t b = doc.buf[p];

            if(b == 0) { cur = 0; p++; continue; } /* the paragraph end resets the size */

            if(b == WT_MARK_SIZE && p + 1 < e) { cur = wt_size_decode(doc.buf[p + 1]); p += 2; continue; }

            if(b < 0x20) { p += wt_marker_len(doc.buf + p, e - p); continue; }

            {
                uint32_t cp;
                unsigned eff = cur == 0 ? (unsigned)doc_size : cur;

                p += wt_utf8_decode(doc.buf + p, e - p, &cp);

                if(!have_first) { first = eff; have_first = true; }
                else if(eff != first) { uniform = false; break; }
            }
        }

        tick = uniform && have_first ? (int)first : -1;
    }

    for(unsigned i = 0; i < WT_ITEMS(size_defs); i++)
        if(size_defs[i].item)
            size_defs[i].item->state = doc.symbols ? SAP_OBJ_STATE_DISABLED :
                                       size_defs[i].size == tick ? SAP_OBJ_STATE_CHECKED : 0;
}

/** Frees the per-size cache's fonts; called when the document's typeface changes (D526). */
static void font_cache_clear(sap_handle *h)
{
    for(int i = 0; i < font_cache_n; i++) sap_font_free(h, font_cache[i].font);

    font_cache_n   = 0;
    font_cache_next = 0;
}

/** Sets the document's default typeface (D526): the file name the FONT chunk carries, loaded at
 *  the document's size, with the per-style cache following it. File loading and document reset use
 *  this; the Font menu's selection/caret command does not (D531). An empty name is ARIMO.TTF; a
 *  name that does not load leaves the host's default font drawing and stays in the document. */
static void set_doc_font(sap_handle *h, const char *name)
{
    snprintf(doc_font_name, sizeof(doc_font_name), "%s", name);

    if(!doc_font_name[0]) snprintf(doc_font_name, sizeof(doc_font_name), "ARIMO.TTF");

    if(doc_font)
    {
        sap_font_free(h, doc_font);
        doc_font = NULL;
    }

    font_cache_clear(h);

    doc_font = sap_font_load(h, doc_font_name, doc_size);

    rebuild_advances(h);
    doc.layout_dirty = true; /* the typeface's metrics changed, whatever line_h says */
    mark_full();
    sync_scrollbar(h);
}

/** Sets the FONT chunk's default type size on file load or document reset, reloading the default
 *  font, remeasuring and redrawing. The Size menu's selection/caret command does not call this. */
static void set_doc_size(sap_handle *h, int size)
{
    doc_size = size;

    if(doc_font)
    {
        sap_font_free(h, doc_font);
        doc_font = NULL;
    }

    doc_font = sap_font_load(h, doc_font_name, doc_size);

    rebuild_advances(h);
    doc.layout_dirty = true; /* the default size's metrics changed, whatever line_h says */
    mark_full();
    sync_scrollbar(h);
    sync_size_marks();
}

/** Restores the defaults of a new or imported document; a loaded .SWD honors its own FONT chunk. */
static void reset_doc_defaults(sap_handle *h)
{
    set_doc_font(h, "ARIMO.TTF");
    set_doc_size(h, 12);
    caret_reset();
}

/** Copies a marker's family or the document's default family into a NUL-terminated name. */
static size_t effective_font_name(char out[256], const char *font, size_t font_len)
{
    if(font && font_len)
    {
        if(font_len > WT_FONT_NAME_MAX) font_len = WT_FONT_NAME_MAX;
        memcpy(out, font, font_len);
        out[font_len] = 0;
        return font_len;
    }

    snprintf(out, 256, "%s", doc_font_name);
    return strlen(out);
}

/** The family to preselect in the Font dialog: the caret's pending family, or the selection's
 *  family when every character agrees. Zero means a mixed or empty selection, with no preselection. */
static size_t current_style_font(char out[256])
{
    size_t      s, e, p;
    const char *cur_font = NULL;
    size_t      cur_font_len;
    char        first[256];
    size_t      first_len = 0;
    bool        have_first = false;

    sync_caret_style();

    if(!wt_doc_selection(&doc, &s, &e))
        return effective_font_name(out, caret_font_len ? caret_font : NULL, caret_font_len);

    cur_font_len = wt_font_at(&doc, s, &cur_font);
    p = s;

    while(p < e)
    {
        uint8_t b = doc.buf[p];

        if(b == 0)
        {
            cur_font     = NULL;
            cur_font_len = 0;
            p++;
            continue;
        }

        if(b == WT_MARK_FONT && p + 1 < e)
        {
            cur_font_len = wt_font_marker(doc.buf + p, e - p, &cur_font);
            p += wt_marker_len(doc.buf + p, e - p);
            continue;
        }

        if(b < 0x20)
        {
            p += wt_marker_len(doc.buf + p, e - p);
            continue;
        }

        {
            char     current[256];
            size_t   len = effective_font_name(current, cur_font, cur_font_len);
            uint32_t cp;

            if(!have_first)
            {
                memcpy(first, current, len + 1);
                first_len  = len;
                have_first = true;
            }
            else if(len != first_len || dos64_stricmp(current, first)) return 0;

            p += wt_utf8_decode(doc.buf + p, e - p, &cp);
        }
    }

    if(!have_first) return 0;

    memcpy(out, first, first_len + 1);
    return first_len;
}

/** A Font menu Size item (D531): format the selected characters, or set only the caret's pending
 *  size. The document's FONT-chunk default changes only when a file is loaded or reset. */
static void apply_size(sap_handle *h, int size)
{
    size_t s, e;

    if(doc.symbols || size <= 0 || size > 254) return;

    sync_caret_style();

    if(wt_doc_selection(&doc, &s, &e))
    {
        unsigned long gen = doc.edit_gen;

        wt_doc_size_set(&doc, s, e, (unsigned)size);
        if(doc.edit_gen != gen) doc_modified = true;

        /* The line heights change, so every line below the selection shifts: repair whole. */
        mark_full();
        sync_scrollbar(h);
        sync_size_marks();
        return;
    }

    caret_size = (unsigned)size;
    caret_override_mark();
    mark_full();
    sync_size_marks();
}

/** Applies a chosen typeface to the selection or to the caret's subsequent typing (D531). */
static void apply_font(sap_handle *h, const char *name)
{
    size_t s, e, len, i;

    if(doc.symbols || !name) return;

    len = strlen(name);
    if(!len || len > WT_FONT_NAME_MAX) return;

    for(i = 0; i < len; i++)
        if((uint8_t)name[i] < 0x20 || (uint8_t)name[i] > 0x7E) return;

    sync_caret_style();

    if(wt_doc_selection(&doc, &s, &e))
    {
        unsigned long gen = doc.edit_gen;

        wt_doc_font_set(&doc, s, e, name, len);
        if(doc.edit_gen != gen) doc_modified = true;
        mark_full();
        sync_scrollbar(h);
        return;
    }

    memcpy(caret_font, name, len + 1);
    caret_font_len = len;
    caret_override_mark();
    mark_full();
}

/** Normal and the attribute toggles, again selection-first and caret-only without one (D531). */
static void apply_attr(sap_handle *h, int command)
{
    size_t   s, e;
    unsigned bit = command == WT_CMD_BOLD ? WT_ATTR_BOLD :
                   command == WT_CMD_ITALIC ? WT_ATTR_ITALIC : WT_ATTR_UNDERLINE;

    if(doc.symbols) return;

    sync_caret_style();

    if(wt_doc_selection(&doc, &s, &e))
    {
        unsigned long gen = doc.edit_gen;

        if(command == WT_CMD_NORMAL) wt_doc_style_normal(&doc);
        else wt_doc_attr_toggle(&doc, bit);

        if(doc.edit_gen != gen) doc_modified = true;
        mark_full();
        sync_scrollbar(h);
        return;
    }

    if(command == WT_CMD_NORMAL)
    {
        caret_attr     = 0;
        caret_size     = 0;
        caret_font_len = 0;
        caret_font[0]  = 0;
    }
    else caret_attr ^= bit;

    caret_override_mark();
    mark_full();
    sync_size_marks();
}

/** Remembers the directory of a chosen path, as the selector's next starting point. */
static void note_dir(const char *path)
{
    const char *bs = strrchr(path, '\\');

    if(!bs) return;

    size_t n = (size_t)(bs - path);

    if(n >= sizeof(last_dir)) n = sizeof(last_dir) - 1;

    memcpy(last_dir, path, n);
    last_dir[n] = '\0';
}

/* ----- The Set Tabs & Margins panel. The ruler shows while it is open and stays live behind
 * it — its margin marks dragged and its tab stops clicked on the document window, as the original
 * works — and closing the panel gives the ruler its earlier visibility back (D502). */

/** The panel's content rectangle, in screen coordinates, as content_rect() is for the document. */
static sap_rect tabs_content(sap_handle *h)
{
    sap_rect c = sap_window_content(h, tabs_win);

    return (sap_rect){tabs_wr.x + c.x, tabs_wr.y + c.y, c.w, c.h};
}

/** Whether the point is inside the rectangle. */
static bool point_in(sap_rect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/** Places the panel's buttons from its content rectangle: the project's pair, Cancel and OK,
 *  right-aligned, 72x22 each, with an 8-pixel gap and 8 pixels from the bottom. */
static void tabs_layout(sap_handle *h)
{
    sap_rect content = tabs_content(h);

    tabs_ok_btn     = (sap_rect){content.x + content.w - 12 - 72, content.y + content.h - 8 - 22, 72, 22};
    tabs_cancel_btn = (sap_rect){tabs_ok_btn.x - 8 - 72, tabs_ok_btn.y, 72, 22};
}

/** One of the panel's push buttons, in the project's 3D look: the face filled, a dark frame, the
 *  highlight above and left, the shadow below and right, the label centered without its mnemonic
 *  mark, and a focus frame inside while the pointer is on it. */
static void draw_panel_button(sap_handle *h, const sap_theme *theme, sap_rect r, const char *label, bool hot)
{
    char text[32];
    int  n = 0;

    for(const char *p = label; *p && n < (int)sizeof(text) - 1; p++)
    {
        if(*p == '&' && p[1] == '&') p++; /* && is a literal & */
        else if(*p == '&') continue;      /* the mnemonic mark itself is not drawn */
        text[n++] = *p;
    }
    text[n] = 0;

    sap_draw_fill(h, the_screen, r, theme->face_bg);
    sap_draw_frame(h, the_screen, r, 1, theme->text);
    sap_draw_hline(h, the_screen, r.x + 1, r.y + 1, r.w - 2, theme->highlight);
    sap_draw_vline(h, the_screen, r.x + 1, r.y + 1, r.h - 2, theme->highlight);
    sap_draw_hline(h, the_screen, r.x + 1, r.y + r.h - 2, r.w - 2, theme->shadow);
    sap_draw_vline(h, the_screen, r.x + r.w - 2, r.y + 1, r.h - 2, theme->shadow);

    int w = 0, hgt = 16;
    sap_draw_text_measure(h, NULL, text, n, &w, &hgt);

    sap_draw_text(h, the_screen, NULL, r.x + (r.w - w) / 2, r.y + (r.h - hgt) / 2, text, n, theme->text,
                  (sap_colour){0, 0, 0, 0});

    if(hot) sap_draw_frame(h, the_screen, (sap_rect){r.x + 3, r.y + 3, r.w - 6, r.h - 6}, 1, theme->text);
}

/** Draws the panel: the original's two instruction lines and its buttons. */
static void draw_tabs_panel(sap_handle *h)
{
    if(!tabs_win) return;

    const sap_theme *theme   = sap_theme_get(h);
    sap_rect         content = tabs_content(h);
    int              hgt     = 16;

    sap_draw_text_measure(h, NULL, "", 0, NULL, &hgt);

    sap_draw_set_window(h, tabs_win);

    sap_draw_fill(h, the_screen, content, theme->paper);

    sap_draw_text(h, the_screen, NULL, content.x + 12, content.y + 8, WT_STR(WT_STR_TABS_HINT1),
                  strlen(WT_STR(WT_STR_TABS_HINT1)), theme->text, (sap_colour){0, 0, 0, 0});
    sap_draw_text(h, the_screen, NULL, content.x + 12, content.y + 8 + hgt + 4, WT_STR(WT_STR_TABS_HINT2),
                  strlen(WT_STR(WT_STR_TABS_HINT2)), theme->text, (sap_colour){0, 0, 0, 0});

    draw_panel_button(h, theme, tabs_ok_btn, WT_STR(WT_STR_BTN_OK), tabs_hot == 1);
    draw_panel_button(h, theme, tabs_cancel_btn, WT_STR(WT_STR_BTN_CANCEL), tabs_hot == 2);

    sap_draw_flush(h, content);
}

/** Opens the panel (F9, Page > Set Tabs & Margins): shows the ruler and puts the panel below the
 *  ruler band, so the band stays clickable. */
static void tabs_panel_open(sap_handle *h)
{
    if(tabs_win)
    {
        sap_window_top(h, tabs_win);
        return;
    }

    tabs_ruler_was = ruler_on;
    ruler_on       = true;
    sync_toggle_texts();
    mark_full();
    sync_scrollbar(h);

    int w1 = 0, w2 = 0, hgt = 16;

    sap_draw_text_measure(h, NULL, WT_STR(WT_STR_TABS_HINT1), strlen(WT_STR(WT_STR_TABS_HINT1)), &w1, &hgt);
    sap_draw_text_measure(h, NULL, WT_STR(WT_STR_TABS_HINT2), strlen(WT_STR(WT_STR_TABS_HINT2)), &w2, &hgt);

    int cw = (w1 > w2 ? w1 : w2) + 24;
    int ch = 2 * hgt + 52;

    if(cw < 176) cw = 176; /* the buttons' row: 72 + 8 + 72 and the margins */

    /* Created generous, then fitted: the frame's overhead is what the content rectangle loses.
     * The frame goes below the ruler band — the band's bottom is the text area's top — so the
     * whole band stays clickable while the panel is open, centered on the document. */
    sap_rect dc   = content_rect(h);
    sap_rect area = text_area(h);

    tabs_wr  = (sap_rect){dc.x, area.y, cw + 48, ch + 48};
    tabs_win = sap_window_create(h, tabs_wr, WT_STR(WT_STR_TABS_TITLE));

    if(!tabs_win)
    {
        ruler_on = tabs_ruler_was;
        sync_toggle_texts();
        mark_full();
        sync_scrollbar(h);
        return;
    }

    sap_rect c  = sap_window_content(h, tabs_win);
    int      ox = tabs_wr.w - c.w, oy = tabs_wr.h - c.h;

    sap_window_size(h, tabs_win, cw + ox, ch + oy);
    c = sap_window_content(h, tabs_win);

    tabs_wr.w = cw + ox;
    tabs_wr.h = ch + oy;

    int px = area.x + (area.w - cw) / 2 - c.x;
    int py = area.y + 6;

    if(px < dc.x) px = dc.x;
    if(px + tabs_wr.w > dc.x + dc.w) px = dc.x + dc.w - tabs_wr.w;
    if(py + tabs_wr.h > dc.y + dc.h) py = dc.y + dc.h - tabs_wr.h;
    if(py < dc.y) py = dc.y;

    tabs_wr.x = px;
    tabs_wr.y = py;
    sap_window_move(h, tabs_win, px, py);
    sap_window_show(h, tabs_win, true);
    sap_window_top(h, tabs_win);

    tabs_layout(h);
    tabs_hot = 0;
    draw_tabs_panel(h);
}

/** Closes the panel, giving the ruler its earlier visibility back. Both of its buttons close it:
 *  the edits are made live on the ruler, as the original's tutorial documents, so there is
 *  nothing to confirm or revert. */
static void tabs_panel_close(sap_handle *h)
{
    if(!tabs_win) return;

    sap_window_destroy(h, tabs_win);
    tabs_win = NULL;
    ruler_on = tabs_ruler_was;
    sync_toggle_texts();
    mark_full();
    sync_scrollbar(h);
}

/* ----- The Page Format dialog (Page > Format..., Ctrl+F1). */

/* The dialog's objects and fields, static as the dialog is modal (D402), after PAINT's New Picture
 * dialog; the radio values 101-109 are the ids the code finds them by (write.srs's DIALOG 100).
 * The fields are collected positionally, in the resource's order: the page length, the first and
 * last text lines and the printing left margin. */
static sap_object fmt_objects[32];
static sap_field  fmt_fields[4];
static sap_object pref_objects[24]; /* the Set Preferences dialog's (D516) */
static sap_object cut_objects[64]; /* the Short Cuts dialog's (D517) */
static sap_object inf_objects[16]; /* the personalization dialog's (D518) */
static sap_field  inf_name_field;  /* the personalization dialog's name field (D518) */
static sap_object font_objects[8]; /* the Font dialog's (D526) */

/* Finds a dialog tree's object by its value, descending through the child and sibling chains. */
static sap_object *find_object(sap_object *o, uintptr_t value)
{
    for(; o; o = o->next)
    {
        if(o->value == value) return o;

        if(o->child)
        {
            sap_object *found = find_object(o->child, value);

            if(found) return found;
        }
    }

    return NULL;
}

static void set_checked(sap_object *root, uintptr_t value)
{
    sap_object *o = find_object(root, value);

    if(o) o->state |= SAP_OBJ_STATE_CHECKED;
}

static bool is_checked(sap_object *root, uintptr_t value)
{
    sap_object *o = find_object(root, value);

    return o && (o->state & SAP_OBJ_STATE_CHECKED);
}

/* Collects a dialog tree's FIELD objects in their resource order. */
static int collect_fields(sap_object *o, sap_object **out, int cap)
{
    int n = 0;

    for(; o; o = o->next)
    {
        if(o->kind == SAP_OBJ_FIELD && n < cap) out[n++] = o;
        if(o->child && n < cap) n += collect_fields(o->child, out + n, cap - n);
    }

    return n;
}

/* Reads a field's text as a decimal number: 0 with the value in @p out, -1 when the text is not a
 * number. */
static int field_number(const sap_field *f, int *out)
{
    char  buf[8];
    char *end;
    long  v;

    if(f->length <= 0 || f->length >= (int)sizeof(buf)) return -1;

    memcpy(buf, f->text, (size_t)f->length);
    buf[f->length] = 0;

    v = strtol(buf, &end, 10);

    if(end == buf || *end) return -1;

    *out = (int)v;
    return 0;
}

/* Finds a dialog tree's LIST object, the Font dialog's only one. */
static sap_object *find_list(sap_object *o)
{
    for(; o; o = o->next)
    {
        sap_object *f;

        if(o->kind == SAP_OBJ_LIST) return o;

        f = o->child ? find_list(o->child) : NULL;
        if(f) return f;
    }

    return NULL;
}

/* The Font dialog's runtime state (D526): the enumerated fonts, their lines and the list. */
static sap_font_info font_infos[256];
static char          font_lines[256 * 130];
static sap_list      font_list;

/** The Font dialog (Font > Font..., write.srs's DIALOG 107, D526, D531): the TrueType and OpenType
 *  fonts sap_font_enumerate() lists in Sapphire's FONTS directory, each line its family and
 *  style as the font names itself. The caret's or a uniform selection's family is chosen; a mixed
 *  selection has no preselection. OK formats the selection or sets the caret's pending family;
 *  Cancel and Escape change nothing. With no fonts installed, an alert says so instead. */
static void ask_font(sap_handle *h)
{
    sap_object *root, *list;
    size_t      off = 0, current_len;
    char        current[256];
    int         n, i, sel = -1, rc;

    if(doc.symbols) return;

    current_len = current_style_font(current);

    n = sap_font_enumerate(h, NULL, 0);

    if(n <= 0)
    {
        sap_dialog_alert(h, SAP_ICON_NOTE, WT_STR(WT_STR_FONT_NONE), WT_STR(WT_STR_BTN_OK), 0);
        return;
    }

    if(n > (int)(sizeof(font_infos) / sizeof(font_infos[0]))) n = (int)(sizeof(font_infos) / sizeof(font_infos[0]));

    if(sap_font_enumerate(h, font_infos, n) < n) return;

    /* The lines: the family and the style, as the font names itself. */
    for(i = 0; i < n; i++)
    {
        int w = snprintf(font_lines + off, sizeof(font_lines) - off, "%s%s%s\n", font_infos[i].family,
                         font_infos[i].style[0] ? " " : "", font_infos[i].style);

        if(w < 0 || (size_t)w >= sizeof(font_lines) - off) break;

        off += (size_t)w;

        if(current_len && !dos64_stricmp(font_infos[i].file, current)) sel = i;
    }

    root = sap_resource_dialog(h, SAPP_DLG_107, font_objects, 8);

    if(!root) return;

    list = find_list(root);

    if(!list) return;

    memset(&font_list, 0, sizeof(font_list));

    font_list.selected = sel;
    font_list.top      = sel > 2 ? sel - 2 : 0;

    list->text  = font_lines;
    list->value = (uintptr_t)&font_list;

    rc = sap_dialog_run(h, root);

    if(rc == 1 && font_list.selected >= 0 && font_list.selected < n)
        apply_font(h, font_infos[font_list.selected].file);
}

/** Asks for the page format with the Page Format dialog (write.srs's DIALOG 100), prefilled from
 *  the document's current format (D501): document mode, pagination and justification as On/Off
 *  pairs, the line spacing as 1/2/3, and the page length, the first and last text lines and the
 *  printing left margin as fields, as GEM Write's own dialog offers them. Returns 1 when OK
 *  applied the new format to @p pf, 0 when cancelled; a field that does not hold a number from 0
 *  to 255 — a byte in the .FMT header — is reported and asked again, as PAINT's New Picture size
 *  is (D503). */
static int ask_page_format(sap_handle *h, wt_page_format *pf)
{
    sap_object *fields[4];
    int         values[4];
    int         i, rc;

    for(;;)
    {
        sap_object *root = sap_resource_dialog(h, SAPP_DLG_100, fmt_objects, 32);

        if(!root) return 0;

        set_checked(root, pf->doc_mode ? 101 : 102);
        set_checked(root, pf->pagination ? 103 : 104);
        set_checked(root, pf->justification ? 105 : 106);

        if(pf->line_spacing >= 1 && pf->line_spacing <= 3) set_checked(root, (uintptr_t)(106 + pf->line_spacing));

        if(collect_fields(root, fields, 4) != 4) return 0;

        values[0] = pf->page_length;
        values[1] = pf->begins_on;
        values[2] = pf->ends_on;
        values[3] = pf->print_margin;

        for(i = 0; i < 4; i++)
        {
            memset(&fmt_fields[i], 0, sizeof(fmt_fields[i]));

            fmt_fields[i].max = (int)fields[i]->value; /* the maximum length, from the resource */
            fields[i]->value  = (uintptr_t)&fmt_fields[i];

            if(fmt_fields[i].max <= 0 || fmt_fields[i].max >= (int)sizeof(fmt_fields[i].text))
                fmt_fields[i].max = (int)sizeof(fmt_fields[i].text) - 1;

            snprintf(fmt_fields[i].text, sizeof(fmt_fields[i].text), "%d", values[i]);

            fmt_fields[i].length = (int)strlen(fmt_fields[i].text);

            if(fmt_fields[i].length > fmt_fields[i].max) fmt_fields[i].length = fmt_fields[i].max;

            fmt_fields[i].text[fmt_fields[i].length] = 0;
            fmt_fields[i].cursor                     = fmt_fields[i].length;
        }

        rc = sap_dialog_run(h, root);

        if(rc != 1) return 0; /* cancelled */

        for(i = 0; i < 4; i++)
            if(field_number(&fmt_fields[i], &values[i]) || values[i] < 0 || values[i] > 255) break;

        if(i < 4)
        {
            sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_BAD_NUMBER), WT_STR(WT_STR_BTN_OK), 0);
            continue;
        }

        pf->page_length   = values[0];
        pf->begins_on     = values[1];
        pf->ends_on       = values[2];
        pf->print_margin  = values[3];
        pf->doc_mode      = is_checked(root, 101);
        pf->pagination    = is_checked(root, 103);
        pf->justification = is_checked(root, 105);

        if(is_checked(root, 107)) pf->line_spacing = 1;
        else if(is_checked(root, 108)) pf->line_spacing = 2;
        else if(is_checked(root, 109)) pf->line_spacing = 3;

        return 1;
    }
}

/** Asks for the preferences with the Set Preferences dialog (write.srs's DIALOG 104, D516),
 *  prefilled from the current settings: Turn Graphics, Turn Auto-Reformat and Create *.BAK files
 *  as On/Off radio pairs, as GEM Write's own dialog offers them. OK applies them — the toggles
 *  join the Page menu's own state, so its texts follow — and Cancel leaves everything as it was.
 *  Returns 1 when OK was pressed, 0 when cancelled. */
static int ask_preferences(sap_handle *h)
{
    sap_object *root = sap_resource_dialog(h, SAPP_DLG_104, pref_objects, 24);
    bool        graphics, autoreformat, bak;
    int         rc;

    if(!root) return 0;

    set_checked(root, graphics_on ? 110 : 111);
    set_checked(root, autoreformat_on ? 112 : 113);
    set_checked(root, bak_on ? 114 : 115);

    rc = sap_dialog_run(h, root);

    if(rc != 1) return 0; /* cancelled */

    graphics     = is_checked(root, 110);
    autoreformat = is_checked(root, 112);
    bak          = is_checked(root, 114);

    if(graphics != graphics_on || autoreformat != autoreformat_on)
    {
        graphics_on     = graphics;
        autoreformat_on = autoreformat;
        sync_toggle_texts();
        mark_full(); /* the pictures draw, or the placeholder does (D514) */
    }

    bak_on = bak;

    return 1;
}

/** Shows the Short Cuts dialog (write.srs's DIALOG 105, D517): this program's key bindings as two
 *  columns of key and action labels, with OK only, as GEM Write's own dialog lists its own. Our
 *  menus draw no shortcut markers (the host never draws an item's key as text), so the dialog
 *  documents the keys directly. */
static void ask_shortcuts(sap_handle *h)
{
    sap_object *root = sap_resource_dialog(h, SAPP_DLG_105, cut_objects, 64);

    if(root) sap_dialog_run(h, root);
}

/** Points inf_path at WRITE.INF beside the program, as MAXVIEW finds its own INI: the program's
 *  own path with its last component replaced (D518). */
static void find_inf_path(void)
{
    const char *program = "C:\\APPS\\WRITE\\WRITE.APP";
    const char *slash   = strrchr(program, '\\');
    int         n       = slash ? (int)(slash - program + 1) : 0;

    snprintf(inf_path, sizeof(inf_path), "%.*sWRITE.INF", n, program);
}

/** Asks the first-run personalization with the welcome dialog (write.srs's DIALOG 106, D518): the
 *  name, in a 25-character field as GEM Write's own welcome dialog asks it, with OK only — the
 *  original also asks the machine's drives, which this program does not need. OK saves WRITE.INF
 *  beside the program; cancelling saves nothing, so the next start asks again. */
static void ask_personalization(sap_handle *h)
{
    sap_object *root = sap_resource_dialog(h, SAPP_DLG_106, inf_objects, 16);
    sap_object *fields[1];
    int         rc;

    if(!root) return;

    if(collect_fields(root, fields, 1) != 1) return;

    memset(&inf_name_field, 0, sizeof(inf_name_field));

    inf_name_field.max = (int)fields[0]->value; /* the maximum length, from the resource */
    fields[0]->value   = (uintptr_t)&inf_name_field;

    if(inf_name_field.max <= 0 || inf_name_field.max > WT_INF_NAME_MAX) inf_name_field.max = WT_INF_NAME_MAX;

    snprintf(inf_name_field.text, sizeof(inf_name_field.text), "%s", personalization.name);

    inf_name_field.length = (int)strlen(inf_name_field.text);
    inf_name_field.cursor = inf_name_field.length;

    rc = sap_dialog_run(h, root);

    if(rc != 1) return; /* cancelled: nothing is saved */

    snprintf(personalization.name, sizeof(personalization.name), "%s", inf_name_field.text);

    if(!wt_inf_save(inf_path, &personalization))
        sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_INF_SAVE_FAIL), WT_STR(WT_STR_BTN_OK), 0);
}

/** The about box (the WRITE menu's Sapphire Write Info...): our own heading, the "Licensed to:"
 *  line with the personalization's name when one was given, and the original's credits, as its
 *  about box lists them (D518). */
static void show_about(sap_handle *h)
{
    char text[640];

    if(personalization.name[0])
        snprintf(text, sizeof(text), "%sLicensed to: %s\n%s", WT_STR(WT_STR_ABOUT), personalization.name,
                 WT_STR(WT_STR_ABOUT_CREDITS));
    else
        snprintf(text, sizeof(text), "%s%s", WT_STR(WT_STR_ABOUT), WT_STR(WT_STR_ABOUT_CREDITS));

    sap_dialog_alert(h, SAP_ICON_NOTE, text, WT_STR(WT_STR_BTN_OK), 0);
}

/** The Find dialog (write.srs's DIALOG 101, D507): the term field, empty on each open as the
 *  original's is, with OK and Cancel — Enter takes OK. Returns 1 when OK was pressed with text,
 *  the term remembered in find_term for Find Next; 0 when cancelled or left empty. The field takes
 *  ASCII only (the host's field key handler), which is the UTF-8 the document holds for it. */
static int ask_find(sap_handle *h)
{
    sap_object *root = sap_resource_dialog(h, SAPP_DLG_101, find_objects, 16);
    sap_object *fields[1];
    int         max, rc;

    if(!root) return 0;

    if(collect_fields(root, fields, 1) != 1) return 0;

    max = (int)fields[0]->value; /* the maximum length, from the resource */

    if(max <= 0 || max >= (int)sizeof(find_field.text)) max = (int)sizeof(find_field.text) - 1;

    memset(&find_field, 0, sizeof(find_field));
    find_field.max = max;
    fields[0]->value = (uintptr_t)&find_field;

    rc = sap_dialog_run(h, root);

    if(rc != 1 || find_field.length <= 0) return 0;

    memcpy(find_term, find_field.text, (size_t)find_field.length);
    find_term_len   = (size_t)find_field.length;
    find_term_valid = true;

    return 1;
}

/** Searches for the remembered term and selects the match, as the original leaves it (D507): the
 *  text selected with the cursor at its start and the view scrolled to it; exclusive skips a match
 *  beginning exactly at the cursor, which is Find Next's behavior once a Find left the cursor
 *  there. No match in the whole circle answers with the original's "Text not found." alert. */
static void do_find(sap_handle *h, bool exclusive)
{
    size_t start, end;
    int    old_line;

    ensure_layout(h);
    old_line = cursor_line();

    if(!wt_doc_find(&doc, (const uint8_t *)find_term, find_term_len, doc.cursor, !exclusive, &start, &end))
    {
        sap_dialog_alert(h, SAP_ICON_NOTE, WT_STR(WT_STR_NOT_FOUND), WT_STR(WT_STR_BTN_OK), 0);
        return;
    }

    wt_doc_sel_set(&doc, start, end);
    cursor_moved(h, old_line);
}

/** The Replace dialog (write.srs's DIALOG 102, D508): the Find and Replace with fields, both
 *  empty on each open as the original's are, the Replace all? buttons with No chosen, and OK and
 *  Cancel — the original's Enter does not choose OK here, so our OK carries no DEFAULT flag
 *  either and Tab reaches it. Returns 1 when OK was pressed with a Find term, the pair remembered
 *  in find_term/repl_term for Replace Next and the all flag in @p all; 0 when cancelled or the
 *  Find field is empty. */
static int ask_replace(sap_handle *h, bool *all)
{
    sap_object *root = sap_resource_dialog(h, SAPP_DLG_102, repl_objects, 24);
    sap_object *fields[2];
    int         rc;

    if(!root) return 0;

    if(collect_fields(root, fields, 2) != 2) return 0;

    set_checked(root, 202); /* No, as the original opens the dialog */

    for(int i = 0; i < 2; i++)
    {
        int max = (int)fields[i]->value; /* the maximum length, from the resource */

        if(max <= 0 || max >= (int)sizeof(repl_fields[i].text)) max = (int)sizeof(repl_fields[i].text) - 1;

        memset(&repl_fields[i], 0, sizeof(repl_fields[i]));
        repl_fields[i].max = max;
        fields[i]->value   = (uintptr_t)&repl_fields[i];
    }

    rc = sap_dialog_run(h, root);

    if(rc != 1 || repl_fields[0].length <= 0) return 0;

    memcpy(find_term, repl_fields[0].text, (size_t)repl_fields[0].length);
    find_term_len   = (size_t)repl_fields[0].length;
    find_term_valid = true;
    memcpy(repl_term, repl_fields[1].text, (size_t)repl_fields[1].length);
    repl_term_len   = (size_t)repl_fields[1].length;
    repl_pair_valid = true;
    *all            = is_checked(root, 201);

    return 1;
}

/** Replace Next (Alt+F7, D508): the next match from the cursor — inclusive of it, as the original
 *  replaces the match standing exactly at the cursor — replaced by the remembered text, the
 *  cursor left past the replacement. No match answers with the "Text not found." alert. */
static void do_replace_next(sap_handle *h)
{
    size_t       start, end;
    int          old_line;
    unsigned long gen;

    ensure_layout(h);
    old_line = cursor_line();

    if(!wt_doc_find(&doc, (const uint8_t *)find_term, find_term_len, doc.cursor, true, &start, &end))
    {
        sap_dialog_alert(h, SAP_ICON_NOTE, WT_STR(WT_STR_NOT_FOUND), WT_STR(WT_STR_BTN_OK), 0);
        return;
    }

    gen = doc.edit_gen;
    wt_doc_replace(&doc, start, end, (const uint8_t *)repl_term, repl_term_len);
    if(doc.edit_gen != gen) doc_modified = true;
    wt_doc_sel_clear(&doc);
    cursor_moved(h, old_line);
    mark_full(); /* an edit can re-wrap its whole paragraph */
}

/** Replace All (D508): every match in the whole document, once — from the cursor to the end, then from the start
 *  back to where the cursor was, for the original replaced the matches before the cursor too — each replaced and
 *  the search continued past the replacement. Text a replacement put in is never searched again, so a replacement
 *  that contains the term ends like any other. The original's stop key is F10, which our host keeps for the
 *  application menu (D418), so Escape stops the loop here; the queue is pumped between steps so it arrives,
 *  anything else waiting for the loop to end as in the original's modal loop. */
static void do_replace_all(sap_handle *h)
{
    size_t pos   = doc.cursor;
    size_t limit = doc.cursor; /* where the cursor was: the end of the second part, moved by its replacements */
    bool   wrapped = false;
    int    old_line;

    ensure_layout(h);
    old_line = cursor_line();

    for(;;)
    {
        size_t       start, end;
        sap_event    e;
        unsigned long gen;

        if(!wt_doc_find(&doc, (const uint8_t *)find_term, find_term_len, pos, true, &start, &end))
            break;

        /* The search came round: the second part, from the start up to where the cursor was. A second time
         * round, or a match past that point, is text already searched. */
        if(start < pos)
        {
            if(wrapped) break;
            wrapped = true;
        }

        if(wrapped && end > limit) break;

        gen = doc.edit_gen;
        wt_doc_replace(&doc, start, end, (const uint8_t *)repl_term, repl_term_len);
        if(doc.edit_gen != gen) doc_modified = true;
        pos = start + repl_term_len;

        if(wrapped) limit = limit + repl_term_len - (end - start);

        sap_event_wait(h, &e, 0);
        if(e.kind == SAP_EVENT_KEY && e.key == WT_KEY_ESC) break;
    }

    wt_doc_sel_clear(&doc);
    cursor_moved(h, old_line);
    mark_full();
    sync_scrollbar(h);
}

/** The Go To dialog (write.srs's DIALOG 103, D509): the Go To Page and Go To Line fields, both
 *  empty on each open as the original's are, with OK and Cancel — Enter takes OK, as the
 *  original's does. Exactly one field is enabled, matching the pagination mode as the original
 *  greys the other: the Page field when pagination is on, the Line field when it is off; the
 *  disabled one, and its label, are marked DISABLED, which also keeps the field out of the focus
 *  cycle, so the enabled one takes the initial focus. Returns 1 with the number in @p number and
 *  @p page telling which field it came from; 0 when cancelled or the enabled field holds no
 *  number. */
static int ask_goto(sap_handle *h, int *number, bool *page)
{
    sap_object *root = sap_resource_dialog(h, SAPP_DLG_103, goto_objects, 16);
    sap_object *fields[2];
    sap_object *c, *prev = NULL, *off;
    int         rc, i;

    if(!root) return 0;

    if(collect_fields(root, fields, 2) != 2) return 0;

    /* fields[0] is the Page field and fields[1] the Line field, in the resource's order; the one
     * that does not match the pagination mode is disabled, as the original greys it. */
    off = fields[page_format.pagination ? 1 : 0];

    for(c = root->child; c; c = c->next)
    {
        if(c == off)
        {
            c->state |= SAP_OBJ_STATE_DISABLED;
            if(prev && prev->kind == SAP_OBJ_TEXT) prev->state |= SAP_OBJ_STATE_DISABLED;
        }
        prev = c;
    }

    for(i = 0; i < 2; i++)
    {
        int max = (int)fields[i]->value; /* the maximum length, from the resource */

        if(max <= 0 || max >= (int)sizeof(goto_fields[i].text)) max = (int)sizeof(goto_fields[i].text) - 1;

        memset(&goto_fields[i], 0, sizeof(goto_fields[i]));
        goto_fields[i].max = max;
        fields[i]->value   = (uintptr_t)&goto_fields[i];
    }

    rc = sap_dialog_run(h, root);

    if(rc != 1) return 0;

    i = page_format.pagination ? 0 : 1; /* the enabled field */

    if(field_number(&goto_fields[i], number) || *number < 1) return 0;

    *page = page_format.pagination;
    return 1;
}

/** Go To (D509): with pagination on, the first counted line of the chosen page — the original's
 *  status showed "Page N Line 1" there — or the last page's first counted line when the number is
 *  past the end; with pagination off, the absolute display line, counting every row including the
 *  command lines as the status line does, clamped to the last. The cursor lands at the line's
 *  start, any selection cleared, and the view scrolls to it. */
static void do_goto(sap_handle *h, int number, bool page)
{
    int     old_line, idx = -1, count, i;
    wt_line ln;

    ensure_layout(h);
    old_line = cursor_line();
    count    = wt_doc_line_count(&doc);

    if(page && doc.pg_page)
    {
        int last = 0;

        for(i = 0; i < count; i++)
            if(doc.pg_page[i] > last) last = doc.pg_page[i];

        if(number > last) number = last;

        /* The first counted line of the page: pg_line 1 on it; a page opening with command lines
         * (pg_line 0) starts at its first counted row. */
        for(i = 0; i < count; i++)
            if(doc.pg_page[i] == number && doc.pg_line[i] == 1) { idx = i; break; }

        if(idx < 0) /* a page of only command lines: its first row */
            for(i = 0; i < count; i++)
                if(doc.pg_page[i] == number) { idx = i; break; }
    }
    else
    {
        idx = number - 1; /* the absolute display line, 1-based */
        if(idx >= count) idx = count - 1;
    }

    if(idx < 0 || idx >= count) return;

    if(!wt_doc_line_at(&doc, idx, &ln)) return;

    wt_doc_sel_clear(&doc);
    wt_doc_click(&doc, idx, 0); /* the line's start, a cluster boundary */
    cursor_moved(h, old_line);
}
static bool is_swd_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    char  magic[4];
    bool  swd = false;

    if(!f) return false;

    if(fread(magic, 1, 4, f) == 4 && memcmp(magic, "SWD\x1A", 4) == 0) swd = true;

    fclose(f);
    return swd;
}

/** True when the path ends in .SWD, case-insensitively: Save writes straight to it and asks for
 *  the name otherwise. */
static bool ends_with_swd(const char *path)
{
    size_t n = strlen(path);

    return n >= 4 && path[n - 4] == '.' && (path[n - 3] == 'S' || path[n - 3] == 's') &&
           (path[n - 2] == 'W' || path[n - 2] == 'w') && (path[n - 1] == 'D' || path[n - 1] == 'd');
}

/** Gathers the document's current non-text state for the .SWD writer (D494). */
static void fill_swd_info(wt_swd_info *info)
{
    int i;

    memset(info, 0, sizeof(*info));
    info->page = page_format;
    info->left = left_margin;
    info->right = right_margin < 0 ? 0 : right_margin;
    info->tab_count = tab_count < WT_FMT_MAX_STOPS ? tab_count : WT_FMT_MAX_STOPS;

    for(i = 0; i < info->tab_count; i++) info->tabs[i] = tab_stops[i];

    snprintf(info->font_name, sizeof(info->font_name), "%s", doc_font_name);
    info->font_size = doc_size;

    /* The INFO datetimes: the clock through libdos64, packed as DOS datetimes; the creation one
     *  is the loaded document's, kept across saves. */
    {
        dos64_time t;
        uint32_t   now = 0;

        if(dos64_get_time(&t) >= 0 && t.year >= 1980)
            now = ((uint32_t)(t.year - 1980) << 25) | ((uint32_t)t.month << 21) | ((uint32_t)t.day << 16) |
                  ((uint32_t)t.hour << 11) | ((uint32_t)t.minute << 5) | ((uint32_t)t.second / 2);

        if(!doc_created) doc_created = now;

        info->created  = doc_created;
        info->modified = now;
    }
}

/** Applies a loaded .SWD file's non-text state, as apply_format does for a .FMT companion: the
 *  font's name and size (D526) among them. */
static void apply_swd_info(sap_handle *h, const wt_swd_info *info)
{
    int i;

    doc_created  = info->created;
    page_format  = info->page;
    left_margin  = info->left > 0 ? info->left : 0;
    right_margin = info->right > left_margin ? info->right : -1;
    drag_margin  = 0;
    ruler_on     = false;

    tab_count = info->tab_count < WT_MAX_TAB_STOPS ? info->tab_count : WT_MAX_TAB_STOPS;

    for(i = 0; i < tab_count; i++) tab_stops[i] = info->tabs[i];

    sync_toggle_texts();

    if(strcmp(info->font_name, doc_font_name))
        set_doc_font(h, info->font_name); /* an empty name takes set_doc_font's ARIMO fallback */

    if(info->font_size >= 4 && info->font_size <= 256 && info->font_size != doc_size)
        set_doc_size(h, info->font_size);
}

/** Asks before unsaved changes are lost (D519); returns 1 when there is nothing to lose or the
 *  user accepts losing them. Cancel is the default button, so Enter and Escape keep the document
 *  — a departure from the original, whose Enter takes the destructive OK. */
static bool confirm_lose_changes(sap_handle *h, int string)
{
    if(!doc_modified) return 1;

    return sap_dialog_alert(h, SAP_ICON_READ, WT_STR(string), WT_STR(WT_STR_BTN_OK_CANCEL), 1) == 0;
}

/** Renames an existing save target to its .BAK before the write overwrites it, when Create *.BAK
 *  files is on, as GEM Write does (D519), verified in the MS-DOS VM: the old file keeps its time
 *  as the .BAK, a previous .BAK is replaced, and a name without an extension gains one. */
static void make_backup(const char *target)
{
    char  bak[128];
    char *slash, *dot;

    if(!bak_on) return;
    if(dos64_get_attributes(target) < 0) return; /* nothing existing to back up */

    snprintf(bak, sizeof(bak), "%s", target);

    slash = strrchr(bak, '\\');
    dot   = strrchr(bak, '.');

    if(dot && (!slash || dot > slash)) *dot = 0; /* the extension is replaced by .BAK */

    snprintf(bak + strlen(bak), sizeof(bak) - strlen(bak), ".BAK");

    dos64_delete(bak); /* DOS's rename refuses an existing target */
    dos64_rename(target, bak);
}

/** Runs a command; returns false when the program must end. */
static bool dispatch_command(sap_handle *h, int command)
{
    /* Any other command leaves a Move/Copy waiting for its click, as a key does (D512): it may change the text
     * under the held range's offsets. */
    if(place_len && command != WT_CMD_MOVE && command != WT_CMD_COPY) place_cancel(h);

    switch(command)
    {
        case WT_CMD_QUIT:
            if(!confirm_lose_changes(h, WT_STR_UNSAVED_QUIT)) break;
            return false;

        case WT_CMD_INFO: show_about(h); break;

        case WT_CMD_NEW:
            if(!confirm_lose_changes(h, WT_STR_UNSAVED)) break;
            if(tabs_win) tabs_panel_close(h);
            wt_doc_clear(&doc);
            doc_created  = 0;
            doc_modified = false;
            load_format(NULL);
            reset_doc_defaults(h);
            sap_window_set_title(h, doc_win, WT_STR(WT_STR_UNTITLED_TITLE));
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_OPEN:
        {
            char path[128];
            bool swd;

            if(!confirm_lose_changes(h, WT_STR_UNSAVED)) break;

            /* The pattern lists every file so our own .SWD documents show next to GEM Write's
             * .DOC ones; the magic decides the reader. */
            if(!sap_file_selector(h, WT_STR(WT_STR_OPEN_TITLE), last_dir, "*.*", path, sizeof(path))) break;

            swd = is_swd_file(path);

            if(swd)
            {
                wt_swd_info info;

                if(!wt_swd_load(path, &doc, &info))
                {
                    sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                    break;
                }

                apply_swd_info(h, &info);
            }
            else if(!wt_import_doc(&doc, path))
            {
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                break;
            }
            else
            {
                load_format(path);
                reset_doc_defaults(h);
            }

            caret_reset();
            note_dir(path);
            doc_modified = false;
            if(tabs_win) tabs_panel_close(h);
            sap_window_set_title(h, doc_win, doc.path);
            mark_full();
            sync_scrollbar(h);
            break;
        }

        case WT_CMD_INSERT_TEXT:
        {
            char   path[128];
            wt_doc tmp;
            bool   ok;

            /* Insert Text... (File menu, Alt+F2): a whole document inserted at the cursor, as
             * the original's does (D513). The selector lists every file so our own .SWD
             * documents show next to GEM Write's .DOC ones; the magic decides the reader, as
             * Open does. Only the text comes across, as the original's takes only the .DOC
             * bytes. */
            if(!sap_file_selector(h, WT_STR(WT_STR_INSERT_TITLE), last_dir, "*.*", path, sizeof(path))) break;

            wt_doc_init(&tmp);

            if(is_swd_file(path))
            {
                wt_swd_info info;

                ok = wt_swd_load(path, &tmp, &info);
            }
            else ok = wt_import_doc(&tmp, path);

            if(!ok)
            {
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                wt_doc_free(&tmp);
                break;
            }

            note_dir(path);

            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            if(!wt_doc_insert_doc(&doc, tmp.buf, tmp.len))
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
            else
                doc_modified = true;

            wt_doc_free(&tmp);
            mark_full();
            sync_scrollbar(h);
            break;
        }

        case WT_CMD_INSERT_GRAPHICS:
        {
            char        path[128];
            wt_pic_image img;
            uint16_t    id;

            /* Insert Graphics... (File menu): a picture embedded at the cursor as the format's
             * picture anchor, as the original anchors its ..GEM reference (D515). Unlike the
             * original, which names an external file, the pixels come into the document's own
             * picture store, so the document keeps them (D514). The selector lists every file;
             * the extension decides the reader — a GEM Paint .IMG, a Windows .BMP, or a GEM Paint
             * .GEM wrapper whose sibling .IMG carries the pixels; a vector .GEM is refused. */
            if(!sap_file_selector(h, WT_STR(WT_STR_PIC_TITLE), last_dir, "*.*", path, sizeof(path))) break;

            if(wt_pic_load(path, &img) != 0)
            {
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                break;
            }

            note_dir(path);

            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            wt_doc_pictures_prune(&doc); /* the ids of pictures deleted from the text are free again */
            id = wt_doc_picture_next_id(&doc);

            if(wt_doc_picture_add(&doc, id, img.width, img.height, img.name, path, img.rows) != 0 ||
               !wt_doc_insert_picture(&doc, id))
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
            else
                doc_modified = true;

            wt_pic_free(&img);
            mark_full();
            sync_scrollbar(h);
            break;
        }

        case WT_CMD_SAVE:
        {
            char        path[128];
            const char *target = doc.path;
            wt_swd_info info;

            /* Save writes our own format (D494): a document opened from GEM Write's .DOC asks for
             * the .SWD name, as an untitled one does. An existing target first becomes its .BAK
             * when Create *.BAK files is on (D519). */
            if(!target[0] || !ends_with_swd(target))
            {
                if(!sap_file_selector_save(h, WT_STR(WT_STR_SAVE_TITLE), last_dir, "*.SWD", path, sizeof(path)))
                    break;

                target = path;
            }

            make_backup(target);

            fill_swd_info(&info);

            if(!wt_swd_save(target, &doc, &info))
            {
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_SAVE), WT_STR(WT_STR_BTN_OK), 0);
                break;
            }

            snprintf(doc.path, sizeof(doc.path), "%s", target);
            note_dir(target);
            doc_modified = false;
            sap_window_set_title(h, doc_win, doc.path);
            break;
        }

        case WT_CMD_SAVE_AS:
        {
            char        path[128];
            wt_swd_info info;

            /* Save As always asks the name through the selector, and a name that already exists
             * asks first, as the original's alert has it (D519). Unlike the original, which
             * writes a copy and keeps the old name, ours adopts the new one (recorded departure,
             * chosen for the modern expectation). */
            if(!sap_file_selector_save(h, WT_STR(WT_STR_SAVE_TITLE), last_dir, "*.SWD", path, sizeof(path)))
                break;

            if(dos64_get_attributes(path) >= 0 &&
               sap_dialog_alert(h, SAP_ICON_READ, WT_STR(WT_STR_EXISTS), WT_STR(WT_STR_BTN_OK_CANCEL), 1) != 0)
                break;

            make_backup(path);

            fill_swd_info(&info);

            if(!wt_swd_save(path, &doc, &info))
            {
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_SAVE), WT_STR(WT_STR_BTN_OK), 0);
                break;
            }

            snprintf(doc.path, sizeof(doc.path), "%s", path);
            note_dir(path);
            doc_modified = false;
            sap_window_set_title(h, doc_win, doc.path);
            break;
        }

        case WT_CMD_ABANDON:
        {
            /* Abandon reverts the document to its last saved version, as the original's does
             * (D519), verified in the MS-DOS VM: the changes made since the save are lost and the
             * saved content returns. A document never saved returns to an empty untitled one. */
            wt_swd_info info;

            /* A caret-only override is not a document modification, but Abandon still drops it. */
            if(!doc_modified)
            {
                caret_reset();
                mark_full();
                break;
            }

            if(!confirm_lose_changes(h, WT_STR_UNSAVED)) break;

            if(tabs_win) tabs_panel_close(h);

            if(doc.path[0] && is_swd_file(doc.path))
            {
                if(!wt_swd_load(doc.path, &doc, &info))
                {
                    sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                    break;
                }

                apply_swd_info(h, &info);
            }
            else if(doc.path[0])
            {
                if(!wt_import_doc(&doc, doc.path))
                {
                    sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                    break;
                }

                load_format(doc.path);
                reset_doc_defaults(h);
            }
            else
            {
                wt_doc_clear(&doc);
                doc_created = 0;
                load_format(NULL);
                reset_doc_defaults(h);
            }

            caret_reset();
            doc_modified = false;
            sap_window_set_title(h, doc_win, doc.path[0] ? doc.path : WT_STR(WT_STR_UNTITLED_TITLE));
            mark_full();
            sync_scrollbar(h);
            break;
        }

        case WT_CMD_GRAPHICS:
            graphics_on = !graphics_on;
            sync_toggle_texts();
            mark_full(); /* the pictures draw, or the placeholder does (D514) */
            break;

        case WT_CMD_AUTORREFORMAT:
            autoreformat_on = !autoreformat_on;
            sync_toggle_texts();
            break;

        case WT_CMD_INSERT_MODE:
            insert_mode_on = !insert_mode_on;
            sync_toggle_texts();
            break;

        case WT_CMD_RULER:
            ruler_on = !ruler_on;
            sync_toggle_texts();
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_TABS_MARGINS: tabs_panel_open(h); break;

        case WT_CMD_FORMAT:
            if(ask_page_format(h, &page_format))
            {
                doc_modified = true;
                mark_full();
            }
            break;

        case WT_CMD_PREFERENCES:
            ask_preferences(h);
            break;

        case WT_CMD_SHORTCUTS:
            ask_shortcuts(h);
            break;

        case WT_CMD_NORMAL:
        case WT_CMD_BOLD:
        case WT_CMD_ITALIC:
        case WT_CMD_UNDERLINE:
            apply_attr(h, command);
            break;

        case WT_CMD_REFORMAT:
            /* A recorded departure: the logical paragraphs re-wrap live at the current width, so
             *  there is nothing to reformat (D494). The item stays for the interface's fidelity. */
            break;

        case WT_CMD_SIZE_10: apply_size(h, 10); break;
        case WT_CMD_SIZE_12: apply_size(h, 12); break;
        case WT_CMD_SIZE_14: apply_size(h, 14); break;
        case WT_CMD_SIZE_16: apply_size(h, 16); break;
        case WT_CMD_SIZE_20: apply_size(h, 20); break;
        case WT_CMD_SIZE_24: apply_size(h, 24); break;

        case WT_CMD_FONT_PICK: ask_font(h); break;

        case WT_CMD_SYMBOLS:
            doc.symbols = !doc.symbols;
            if(doc.symbols) wt_doc_sel_clear(&doc); /* selection is disabled while symbols show */
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_FIND:
            if(doc.symbols) break; /* selection is disabled while the symbols show */
            if(ask_find(h)) do_find(h, false);
            break;

        case WT_CMD_FIND_NEXT:
            if(doc.symbols) break;
            /* F7 with no term remembered opens the Find dialog, as the original does. */
            if(!find_term_valid)
            {
                if(ask_find(h)) do_find(h, false);
                break;
            }
            do_find(h, true);
            break;

        case WT_CMD_REPLACE:
        {
            bool all;

            if(doc.symbols) break; /* selection is disabled while the symbols show */
            if(!ask_replace(h, &all)) break;

            if(all) do_replace_all(h);
            else     do_find(h, false); /* OK with No: find and select the next match only */
            break;
        }

        case WT_CMD_REPLACE_NEXT:
            if(doc.symbols) break;
            /* Alt+F7 with no pair remembered opens the Replace dialog, symmetric with the
             * observed F7 behavior; the original's key when the item is greyed was not seen. */
            if(!repl_pair_valid)
            {
                bool all;

                if(!ask_replace(h, &all)) break;
                if(all) do_replace_all(h);
                else     do_find(h, false);
                break;
            }
            do_replace_next(h);
            break;

        case WT_CMD_GOTO:
        {
            int  number;
            bool page;

            if(!ask_goto(h, &number, &page)) break;
            do_goto(h, number, page);
            break;
        }

        case WT_CMD_DELETE_LINE:
            ensure_layout(h);

            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            wt_doc_delete_line(&doc);
            doc_modified = true;
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_INSERT_LINE:
            ensure_layout(h);

            /* The text moves under a selection's offsets: it goes, as Delete Line's does. */
            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            if(wt_doc_insert_line(&doc))
            {
                doc_modified = true;
                mark_full();
                sync_scrollbar(h);
            }
            break;

        case WT_CMD_CENTER_LINE:
        {
            wt_line ln;
            int     lw, aw;
            size_t  spaces = 0;

            /* The original centers the cursor's line between the margins with literal leading
             *  spaces (D510): count them from the line's measured width against the wrap width,
             *  in the space's own advance, as the proportional font measures it. */
            ensure_layout(h);

            /* The text moves under a selection's offsets: it goes, as Delete Line's does. */
            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            wt_doc_line_of(&doc, doc.cursor, &ln);

            /* The width from its first text, without the leading spaces the centering replaces. */
            size_t text = ln.start;

            while(text < ln.end && doc.buf[text] == 0x20) text++;

            lw = wt_doc_col_of(&doc, &ln, ln.end) - wt_doc_col_of(&doc, &ln, text);
            aw = wrap_width(h);

            if(lw < aw && space_w > 0) spaces = (size_t)((aw - lw) / 2 / space_w);

            if(wt_doc_center_line(&doc, spaces))
            {
                doc_modified = true;
                ensure_layout(h);
                wt_doc_down(&doc); /* the original's cursor steps down after centering */
                mark_full();
                sync_scrollbar(h);
            }
            break;
        }

        case WT_CMD_DELETE:
        {
            size_t s, e;

            /* Delete removes the selected block at once, no destination click, as the original's
             * tutorial has it (D512). */
            if(doc.symbols || !wt_doc_selection(&doc, &s, &e)) break;

            wt_doc_replace(&doc, s, e, (const uint8_t *)"", 0);
            doc_modified = true;
            wt_doc_sel_clear(&doc);
            mark_full();
            sync_scrollbar(h);
            break;
        }

        case WT_CMD_MOVE:
        case WT_CMD_COPY:
        {
            size_t s, e;

            /* Move and Copy hold the selected bytes for the click that places them, the pointer
             * turning into an I-beam as the original's does (D512). */
            if(doc.symbols || !wt_doc_selection(&doc, &s, &e)) break;

            if(place_len) place_cancel(h);

            place_len = e - s;
            place_bytes = malloc(place_len);

            if(!place_bytes)
            {
                place_len = 0;
                break;
            }

            memcpy(place_bytes, doc.buf + s, place_len);
            place_src_start = s;
            place_src_end   = e;
            place_move      = command == WT_CMD_MOVE;

            place_pointer(h, true);
            mark_full(); /* the status line's hint */
            break;
        }

        default: break; /* the commands of the next increments answer here */
    }

    return true;
}

/** The command a shortcut key chooses, or 0: the original's keys, as the BIOS key words DOS64 gives
 *  them (lib/kbd's function_key()). The host keeps F1 for a Help menu only when a title's mnemonic
 *  is H, which none of this bar's is, and F10 for the application menu, so the original's F1 (Short
 *  Cuts) arrives here while its F10 (stop the selection) does not yet have a selection to stop. */
static int key_command(uint16_t key)
{
    switch(key)
    {
        case WT_KEY_ALT_F10: return WT_CMD_NEW;
        case WT_KEY_ALT_F2:  return WT_CMD_INSERT_TEXT;
        case WT_KEY_F2:      return WT_CMD_SAVE;
        case WT_KEY_ALT_F3:  return WT_CMD_INSERT_LINE;
        case WT_KEY_ALT_F9:  return WT_CMD_CENTER_LINE;
        case WT_KEY_CTRL_F4: return WT_CMD_DELETE_LINE;
        case WT_KEY_SHIFT_F5:  return WT_CMD_MOVE;
        case WT_KEY_ALT_F6:  return WT_CMD_COPY;
        case WT_KEY_ALT_F8:  return WT_CMD_DELETE;
        case WT_KEY_F7:      return WT_CMD_FIND_NEXT;
        case WT_KEY_ALT_F7:  return WT_CMD_REPLACE_NEXT;
        case WT_KEY_CTRL_F7: return WT_CMD_GOTO;
        case WT_KEY_SHIFT_F7:  return WT_CMD_BOLD;
        case WT_KEY_SHIFT_F10: return WT_CMD_ITALIC;
        case WT_KEY_SHIFT_F9:  return WT_CMD_UNDERLINE;
        case WT_KEY_F9:      return WT_CMD_TABS_MARGINS;
        case WT_KEY_CTRL_F1: return WT_CMD_FORMAT;
        case WT_KEY_F1:      return WT_CMD_SHORTCUTS;
        case WT_KEY_CTRL_F3: return WT_CMD_SYMBOLS;
        case WT_KEY_F8:      return WT_CMD_REFORMAT;
        default:             return 0;
    }
}

/* ----- The keyboard. */

/** Ordinary typing carries the caret's pending style (D531). Symbols mode remains a raw byte
 *  editor; Enter, paste, pictures, Move/Copy and Replace keep their own raw insertion paths. */
static void insert_typed(const uint8_t *bytes, size_t n)
{
    if(doc.symbols)
    {
        wt_doc_insert(&doc, bytes, n);
        return;
    }

    sync_caret_style();
    wt_doc_insert_styled(&doc, bytes, n, caret_attr, caret_size,
                         caret_font_len ? caret_font : NULL, caret_font_len);
}

/** Overwrite mode, insert mode off: takes away the character under the cursor for the one typed to replace it,
 *  as a typewriter strikes over it, but not at a paragraph's end, where the typed one is added. The character
 *  typed keeps the style the cursor had before; the text after it keeps its own. */
static void overwrite_at_cursor(void)
{
    if(doc.symbols || doc.cursor >= doc.len || doc.buf[doc.cursor] == 0) return;

    sync_caret_style();
    wt_doc_delete(&doc);

    /* The caret's style stays the one taken before the deletion, for the cursor where it is now. */
    caret_cursor = doc.cursor;
    caret_buf    = doc.buf;
    caret_len    = doc.len;
    caret_gen    = doc.edit_gen;
}

/** Enter: the paragraph-end symbol 0x14 with its CR-LF, as the original inserts at Enter. The
 *  cursor never rests after a trailing zero-width run (doc.c normalizes it back over one), so
 *  inserting here opens a new empty paragraph below rather than doubling the marker. */
static void wt_enter(void)
{
    /* Enter splits the paragraph at the cursor: the model's NUL separator. */
    uint8_t nul = 0;

    wt_doc_insert(&doc, &nul, 1);
}

/** The height of the text's display lines together: an edit that changes it moves every line below. */
static long text_height(void)
{
    long    total = 0;
    wt_line ln;

    for(int i = 0; wt_doc_line_at(&doc, i, &ln); i++) total += ln.height;

    return total;
}

/** Marks the lines an edit can have damaged, so a keystroke no longer repaints the whole window:
 *  from the line the cursor was on before the edit through the end of the paragraph it stands in
 *  after it, one line beyond each end. An edit re-wraps its paragraph live, and a delete at a
 *  paragraph's end pulls the next one up into it, so the range follows the paragraph, not the
 *  cursor; when the line count changes every line below shifts, and the damage runs to the bottom
 *  of the text area. The line beyond the end also carries the next line's page-break rule, which
 *  lives in this line's slot. A scroll still repairs whole, through ensure_visible. */
static void mark_edit_damage(sap_handle *h, int old_line, int lines_before, long height_before)
{
    wt_line ln;
    size_t  p;
    int     lo = old_line, hi, n;

    ensure_layout(h);

    if(cursor_line() < lo) lo = cursor_line();

    n = wt_doc_line_count(&doc);

    /* Fewer or more lines, or a line taller or shorter, as a large character typed or deleted makes it. */
    if(n != lines_before || text_height() != height_before)
        hi = doc.top + visible_rows(h); /* every line below shifted: repaint to the bottom */
    else
    {
        p = doc.cursor;

        while(p < doc.len && doc.buf[p] != 0) p++;

        hi = wt_doc_line_of(&doc, p, &ln);

        if(hi < lo) hi = lo;
        hi++;
    }

    if(lo > 0) lo--;

    for(int i = lo; i <= hi; i++) mark_line(i);

    pg_dirty = true;
}

/** Handles a key; returns false when the program must end. Typing keys insert their byte, the
 *  navigation keys move the cursor over the cells, and the original's shortcut keys choose their
 *  commands. */
static bool handle_key(sap_handle *h, const sap_event *e)
{
    /* A key while a Move/Copy waits for its click leaves the placing state: Escape only cancels,
     * any other key cancels and then answers as usual (D512). */
    if(place_len)
    {
        bool esc = e->key == WT_KEY_ESC;

        place_cancel(h);
        if(esc) return true;
    }

    int command = key_command(e->key);

    if(command) return dispatch_command(h, command);

    ensure_layout(h);

    int  old_line      = cursor_line();
    int  lines_before  = wt_doc_line_count(&doc);
    long height_before = text_height();
    bool handled       = true;
    bool typed        = false;
    bool edited       = false;

    switch(e->key)
    {
        case WT_KEY_F4: /* delete word, as the original's Short Cuts list has it */
            ensure_layout(h);

            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            wt_doc_delete_word(&doc);
            edited = true;
            sync_scrollbar(h);
            break;

        case WT_KEY_SHIFT_F4: /* delete the remainder of the line */
            ensure_layout(h);

            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            wt_doc_delete_rest_of_line(&doc);
            edited = true;
            sync_scrollbar(h);
            break;

        case WT_KEY_F5: /* begin the selection at the cursor; it follows until F6 */
            wt_doc_sel_begin(&doc);
            mark_full();
            break;

        case WT_KEY_F6: /* fix the selection, including the character at the cursor */
            wt_doc_sel_end(&doc);
            mark_full();
            break;

        case WT_KEY_ESC:
            /* De-select. The original's F10 belongs to the host's application menu (D418), so
             * Escape takes its place; a plain click de-selects too, as the original's tutorial
             * has it. */
            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }
            break;

        case 0x4B00: case 0x4BE0: wt_doc_left(&doc); break;  /* Left, and the grey Left */
        case 0x4D00: case 0x4DE0: wt_doc_right(&doc); break;
        case 0x4800: case 0x48E0: wt_doc_up(&doc); break;
        case 0x5000: case 0x50E0: wt_doc_down(&doc); break;
        case 0x4700: case 0x47E0: wt_doc_line_start(&doc); break; /* Home */
        case 0x4F00: case 0x4FE0: wt_doc_line_end(&doc); break;   /* End */

        case 0x4900: case 0x49E0: /* Page Up */
        case 0x5100: case 0x51E0: /* Page Down */
        {
            int rows = visible_rows(h);
            int n    = (e->key == 0x4900 || e->key == 0x49E0) ? rows : -rows;

            while(n > 0) { wt_doc_up(&doc); n--; }
            while(n < 0) { wt_doc_down(&doc); n++; }
            break;
        }

        case 0x0F09: /* Tab (BIOS word: scan 0x0F, ASCII 9): spaces up to the next tab stop */
        {
            wt_line ln;
            int     cur, next = -1, sw = space_w;

            wt_doc_line_of(&doc, doc.cursor, &ln);
            cur = left_margin + wt_doc_col_of(&doc, &ln, doc.cursor);

            if(!doc.symbols)
            {
                wt_metrics m;
                sap_font  *f;

                sync_caret_style();
                f = font_of_style(h, caret_size, caret_font_len ? caret_font : NULL, caret_font_len, &m);
                if(f) sap_draw_text_measure(h, f, " ", 1, &sw, NULL);
                if(sw <= 0) sw = grid_w;
            }

            for(int i = 0; i < tab_count; i++)
                if(tab_stops[i] > cur && tab_stops[i] <= eff_right_margin(h)) { next = tab_stops[i]; break; }

            int n = 1;

            if(next >= 0) n = (next - cur + sw - 1) / sw;
            if(n < 1) n = 1;
            if(n > 64) n = 64;

            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }

            {
                uint8_t spaces[64];
                memset(spaces, 0x20, (size_t)n);
                insert_typed(spaces, (size_t)n);
            }

            typed = true;
            break;
        }

        case 0x0F00: /* Shift+Tab: a temporary left margin at the cursor */
        {
            wt_line ln;
            int     x;

            wt_doc_line_of(&doc, doc.cursor, &ln);
            x = left_margin + wt_doc_col_of(&doc, &ln, doc.cursor);

            if(x > eff_right_margin(h) - 20) x = eff_right_margin(h) - 20;
            if(x < 0) x = 0;

            left_margin = x;
            edited      = true;
            mark_full();
            break;
        }

        case 0x0E08: /* Backspace */
        case 0x5300: case 0x53E0: /* Delete, and the grey Delete */
        case 0x1C0D: case 0xE00D: /* Enter, and the keypad Enter */
            if(doc.sel_anchor != WT_SEL_NONE)
            {
                wt_doc_sel_clear(&doc);
                mark_full();
            }
            if(e->key == 0x0E08) wt_doc_backspace(&doc);
            else if(e->key == 0x1C0D || e->key == 0xE00D) wt_enter();
            else wt_doc_delete(&doc);

            edited = true;
            break;

        default:
        {
            unsigned low = e->key & 0xFF;

            /* A typing key: its ASCII (or CP437) byte, encoded as the UTF-8 the model holds. The host
             * gives the grey keys no character, so E0h is a typed one; Ctrl+Backspace's 0x7F does not
             * type. Typing de-selects first. */
            if(low >= 0x20 && low != 0x7F)
            {
                char   utf8[4];
                size_t n = wt_cp437_to_utf8((uint8_t)low, utf8);

                if(doc.sel_anchor != WT_SEL_NONE)
                {
                    wt_doc_sel_clear(&doc);
                    mark_full();
                }

                if(!insert_mode_on) overwrite_at_cursor();

                insert_typed((const uint8_t *)utf8, n);
                typed = true;
            }
            else handled = false;
            break;
        }
    }

    if(!handled) return true;

    /* An edit re-wraps its paragraph live, so the damage follows the paragraph, not the whole
     * window. Auto-Reformat and F8 are recorded departures — the logical paragraphs never
     * pre-wrap (D494). */
    if(typed || edited)
    {
        doc_modified = true;
        cursor_moved(h, old_line);
        mark_edit_damage(h, old_line, lines_before, height_before);
    }
    else cursor_moved(h, old_line);
    return true;
}

int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    wt_strings_load(h);
    build_menu(h);
    sap_menu_bar_set(h, &menu_root);
    sync_toggle_texts();
    sync_menu_states();
    sync_size_marks();

    the_screen = sap_draw_screen(h);

    /* The document's typeface: the FONT chunk's file name, Sapphire's own TrueType proportional
     * font at the document's size, the default font when it cannot be loaded. */
    doc_font = sap_font_load(h, doc_font_name, doc_size);

    rebuild_advances(h);

    wt_doc_init(&doc);
    doc.advance             = char_advance;
    doc.advance_ctx         = h;
    doc.size_metrics        = size_metrics_cb;
    doc.size_metrics_ctx    = h;
    doc.advance_style       = char_advance_style;
    doc.advance_style_ctx   = h;
    doc.style_metrics       = style_metrics_cb;
    doc.style_metrics_ctx   = h;

    caret_reset();
    load_format(NULL);
    doc_open_window(h);

    /* The personalization (D518): WRITE.INF beside the program. A missing file or an empty name —
     * the first run — asks the welcome dialog; where GEM Write alerts and exits on a missing
     * WRITE.INF, ours asks instead, so a first run needs no hand-made file. */
    find_inf_path();

    if(!wt_inf_load(inf_path, &personalization) || !personalization.name[0]) ask_personalization(h);

    sap_event_timer(h, WT_TIMER_BLINK, 500);

    bool running = true;

    while(running)
    {
        draw_doc(h);

        /* The host draws on one screen surface, clipped to each window's content area, so the
         * document's own redraws paint over the panel where they overlap: the panel is drawn
         * after every document draw, and on the host's redraw events for it (D502). */
        if(tabs_win) draw_tabs_panel(h);

        sap_event e;
        sap_event_wait(h, &e, 100);

        switch(e.kind)
        {
            case SAP_EVENT_MENU: running = dispatch_command(h, e.command); break;

            case SAP_EVENT_KEY:
                if(tabs_win && (e.key == WT_KEY_ESC || e.key == 0x1C0D || e.key == 0xE00D))
                {
                    tabs_panel_close(h);
                    break;
                }
                running = handle_key(h, &e);
                break;

            case SAP_EVENT_TIMER:
                if(e.timer_id == WT_TIMER_BLINK)
                {
                    int cl;

                    cursor_on = !cursor_on;
                    cl        = cursor_line();
                    mark_line(cl);
                    mark_line(cl + 1); /* the line below's page-break rule lives in this slot */
                }
                break;

            case SAP_EVENT_MOUSE:
            {
                bool down = (e.buttons & SAP_MOUSE_LEFT) != 0;

                ensure_layout(h);

                /* The panel's own clicks: its buttons close it, and nothing else on it reaches
                 * the document. */
                if(tabs_win && e.window == tabs_win)
                {
                    int hot = point_in(tabs_ok_btn, e.x, e.y) ? 1 : point_in(tabs_cancel_btn, e.x, e.y) ? 2 : 0;

                    if(hot != tabs_hot)
                    {
                        tabs_hot = hot;
                        draw_tabs_panel(h);
                    }

                    if(down && !mouse_down && hot) tabs_panel_close(h);

                    mouse_down = down;
                    break;
                }

                if(tabs_win && tabs_hot)
                {
                    tabs_hot = 0;
                    draw_tabs_panel(h);
                }

                sap_rect area = text_area(h);
                sap_rect content = content_rect(h);
                bool in_window = e.window == doc_win;
                bool in_rows = e.y >= area.y && e.y < area.y + area.h;
                bool in_text = in_window && in_rows && e.x >= area.x - grid_w;
                bool in_strip = in_window && in_rows && e.x >= content.x && e.x < area.x;
                bool in_band = in_window && ruler_on && e.y >= area.y - ruler_height(h) && e.y < area.y;
                bool in_marks = in_band && e.y >= ruler_symbols_y(h);

                if(down && !mouse_down && in_marks)
                {
                    int x = e.x - area.x;

                    /* Pressing a margin mark starts its drag. */
                    if(x >= left_margin - 8 && x <= left_margin + 8) drag_margin = 1;
                    else if(x >= eff_right_margin(h) - 8 && x <= eff_right_margin(h) + 8) drag_margin = 2;
                    else
                    {
                        /* Anywhere else on the row toggles a tab stop: near a stop removes it,
                         * else one is added, snapped to the tenth-inch graduation. */
                        int nearest = -1;

                        for(int i = 0; i < tab_count; i++)
                            if(tab_stops[i] >= x - 8 && tab_stops[i] <= x + 8) nearest = i;

                        if(nearest >= 0)
                        {
                            memmove(&tab_stops[nearest], &tab_stops[nearest + 1],
                                    (tab_count - nearest - 1) * sizeof(tab_stops[0]));
                            tab_count--;
                            doc_modified = true;
                        }
                        else if(tab_count < WT_MAX_TAB_STOPS)
                        {
                            int stop = (x + 5) / WT_RULER_TENTH * WT_RULER_TENTH;
                            int i = 0;

                            if(stop < WT_RULER_TENTH) stop = WT_RULER_TENTH;
                            if(stop > area.w) stop = area.w / WT_RULER_TENTH * WT_RULER_TENTH;

                            while(i < tab_count && tab_stops[i] < stop) i++;
                            if(i >= tab_count || tab_stops[i] != stop)
                            {
                                memmove(&tab_stops[i + 1], &tab_stops[i],
                                        (tab_count - i) * sizeof(tab_stops[0]));
                                tab_stops[i] = stop;
                                tab_count++;
                                doc_modified = true;
                            }
                        }

                        mark_full();
                    }
                }
                else if(drag_margin && down)
                {
                    /* Dragging a margin mark sets the margin; the paragraphs re-wrap on F8, as the
                     * original's tutorial documents. */
                    int x = e.x - area.x;
                    int r = eff_right_margin(h);

                    if(drag_margin == 1)
                    {
                        if(x < 0) x = 0;
                        if(x > r - 20) x = r - 20;
                        left_margin = x;
                    }
                    else
                    {
                        if(x < left_margin + 20) x = left_margin + 20;
                        if(x > area.w) x = area.w;
                        right_margin = x;
                    }

                    doc_modified = true;
                    mark_full();
                }
                else if(drag_margin)
                {
                    drag_margin = 0;
                    mark_full();
                }
                else if(down && !mouse_down && !doc.symbols)
                {
                    if(in_strip)
                    {
                        /* The far-left column selects whole lines, as the original's Short Cuts
                         * have it. */
                        drag_lines = true;
                        drag_line0 = line_from_y(e.y - area.y);
                        wt_doc_sel_lines(&doc, drag_line0, drag_line0);
                        mark_full();
                    }
                    else if(in_text)
                    {
                        int idx = line_from_y(e.y - area.y);
                        int x   = e.x - area.x - left_margin;

                        if(x < 0) x = 0;

                        if(e.modifiers & SAP_MOD_SHIFT)
                        {
                            /* Shift+click begins or ends the selection, as the original's Short
                             * Cuts have it. */
                            size_t s, e2;

                            wt_doc_click(&doc, idx, x);

                            if(wt_doc_selection(&doc, &s, &e2)) wt_doc_sel_fix(&doc);
                            else wt_doc_sel_begin(&doc);
                        }
                        else if(place_len)
                        {
                            /* The click that places a Move/Copy's held bytes (D512). */
                            wt_doc_click(&doc, idx, x);
                            place_at_cursor(h);
                        }
                        else
                        {
                            /* A plain click de-selects and moves the cursor; dragging from it
                             * selects. */
                            wt_doc_sel_clear(&doc);
                            wt_doc_click(&doc, idx, x);
                            drag_sel   = true;
                            drag_anchor = doc.cursor;
                        }

                        mark_full();
                    }
                }
                else if(down && mouse_down && !doc.symbols)
                {
                    if(drag_lines && in_window && in_rows)
                    {
                        int idx = line_from_y(e.y - area.y);
                        wt_doc_sel_lines(&doc, drag_line0, idx);
                        mark_full();
                    }
                    else if(drag_sel && in_window)
                    {
                        int idx = line_from_y(e.y - area.y);
                        int x   = e.x - area.x - left_margin;

                        if(idx < 0) idx = 0;
                        if(x < 0) x = 0;

                        wt_doc_click(&doc, idx, x);

                        if(doc.cursor != drag_anchor) wt_doc_sel_begin_at(&doc, drag_anchor);

                        mark_full();
                    }
                }
                else if(!down && mouse_down)
                {
                    /* A drag that came back to where it started is a click: wt_doc_sel_fix() clears the anchor of
                     * an empty range, so no selection waits for the next key. */
                    if(drag_sel) wt_doc_sel_fix(&doc);

                    drag_sel   = false;
                    drag_lines = false;
                    mark_full();
                }
                else if(down && !mouse_down && doc.symbols && in_text)
                {
                    /* Symbols mode: the cursor moves, selection stays disabled. */
                    int idx = line_from_y(e.y - area.y);
                    int x   = e.x - area.x - left_margin;

                    if(x < 0) x = 0;

                    wt_doc_click(&doc, idx, x);
                    mark_full();
                }

                mouse_down = down;
                break;
            }

            case SAP_EVENT_SCROLLED:
                /* The host moved the bar itself and names the part and the new first line (D253). */
                if(e.window == doc_win &&
                   (e.rect.x == SAP_PART_UP || e.rect.x == SAP_PART_DOWN || e.rect.x == SAP_PART_PAGE_UP ||
                    e.rect.x == SAP_PART_PAGE_DOWN || e.rect.x == SAP_PART_VSLIDER))
                {
                    doc.top = e.rect.y;
                    mark_full();
                    sync_scrollbar(h);
                }
                break;

            case SAP_EVENT_SIZED:
            case SAP_EVENT_MOVED:
                if(e.window == doc_win && e.rect.w > 0 && e.rect.h > 0)
                {
                    doc_wr = e.rect;
                    mark_full();
                    sync_scrollbar(h);
                }
                else if(e.window == tabs_win && e.rect.w > 0 && e.rect.h > 0)
                {
                    tabs_wr = e.rect;
                    tabs_layout(h);
                    draw_tabs_panel(h);
                }
                break;

            case SAP_EVENT_REDRAW:
            case SAP_EVENT_TOPPED:
                if(!e.window || e.window == doc_win) mark_full();
                if(e.window == tabs_win) draw_tabs_panel(h);
                else if(e.window == doc_win && tabs_win) sap_window_top(h, tabs_win);
                break;

            case SAP_EVENT_CLOSED:
                /* The one document window closing ends the program, as GEM Write's quitting does,
                 * but the unsaved changes are confirmed first (D519); Cancel keeps the window. */
                if(e.window == doc_win)
                {
                    if(confirm_lose_changes(h, WT_STR_UNSAVED_QUIT)) running = false;
                }
                else if(e.window == tabs_win) tabs_panel_close(h);
                break;

            default: break;
        }

        sync_caret_style();
        sync_menu_states();
        sync_size_marks();
    }

    sap_event_timer(h, WT_TIMER_BLINK, 0);
    wt_doc_free(&doc);
    return 0;
}
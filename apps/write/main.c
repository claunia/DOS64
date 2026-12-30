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
 * The increment's next parts add the Set Tabs & Margins panel on F9, a second window of the app's
 * own while the SDK has no modeless dialog (D502), and the Page Format dialog on Ctrl+F1.
 */

#include "write.h"

#include "doc.h"

#include "fmt.h"

#include <stdio.h>
#include <string.h>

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

/* The original's shortcut keys, as the BIOS key words DOS64 gives them. */
#define WT_KEY_F1        0x3B00
#define WT_KEY_F2        0x3C00
#define WT_KEY_F5        0x3F00
#define WT_KEY_F6        0x4000
#define WT_KEY_F7        0x4100
#define WT_KEY_F8        0x4200
#define WT_KEY_F9        0x4300
#define WT_KEY_ESC       0x011B
#define WT_KEY_SHIFT_F7  0x5A00
#define WT_KEY_SHIFT_F9  0x5C00
#define WT_KEY_SHIFT_F10 0x5D00
#define WT_KEY_CTRL_F1   0x5E00
#define WT_KEY_CTRL_F3   0x6000
#define WT_KEY_CTRL_F4   0x6100
#define WT_KEY_CTRL_F7   0x6400
#define WT_KEY_ALT_F2    0x6900
#define WT_KEY_ALT_F3    0x6A00
#define WT_KEY_ALT_F5    0x6C00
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
    {WT_STR_MENU_MOVE, WT_CMD_MOVE, SAP_OBJ_STATE_DISABLED, WT_KEY_ALT_F5},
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

/* The Font menu: the document's size first, then the selection's attributes, which are greyed
 * without one, as the original's. */
static const wt_item_def font_items[] = {
    {WT_STR_MENU_SIZE_10, WT_CMD_SIZE_10, 0, 0},
    {WT_STR_MENU_SIZE_12, WT_CMD_SIZE_12, 0, 0},
    {WT_STR_MENU_SIZE_14, WT_CMD_SIZE_14, 0, 0},
    {WT_STR_MENU_SIZE_16, WT_CMD_SIZE_16, 0, 0},
    {WT_STR_MENU_SIZE_20, WT_CMD_SIZE_20, 0, 0},
    {WT_STR_MENU_SIZE_24, WT_CMD_SIZE_24, 0, 0},
    {0, 0, 0, 0},
    {WT_STR_MENU_NORMAL, WT_CMD_NORMAL, SAP_OBJ_STATE_DISABLED, 0},
    {WT_STR_MENU_BOLD, WT_CMD_BOLD, SAP_OBJ_STATE_DISABLED, WT_KEY_SHIFT_F7},
    {WT_STR_MENU_ITALIC, WT_CMD_ITALIC, SAP_OBJ_STATE_DISABLED, WT_KEY_SHIFT_F10},
    {WT_STR_MENU_UNDERLINE, WT_CMD_UNDERLINE, SAP_OBJ_STATE_DISABLED, WT_KEY_SHIFT_F9},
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
static sap_object *normal_item, *bold_item, *italic_item, *underline_item;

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
static int         doc_size = 16;      /* the document's type size in pixels */
static int         advance_table[256]; /* each byte's display width in the document's font */
static int         grid_w = 8;         /* the symbols-mode cell and the far-left strip's width */
static int         line_h = 16;        /* the document font's line height */
static char        last_dir[128] = "C:\\DOCUMENT"; /* GEM Write's document disk and directory */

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
static int  left_margin     = 0;  /* the left margin, in pixels from the text area's left edge */
static int  right_margin    = -1; /* the right margin; -1: follow the text area's width */
static int  drag_margin     = 0;  /* 1: dragging the left mark, 2: the right one */

/** The document's page format, from its .FMT companion or the defaults (D501); the Page Format
 * dialog edits it. */
static wt_page_format page_format;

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

static int visible_rows(sap_handle *h)
{
    sap_rect area = text_area(h);
    int      rows = area.h / line_h;

    if(rows < 1) rows = 1;

    return rows;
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
}

/* ----- Drawing. */

/** CP437's high half, as Unicode code points, for drawing the .DOC file's high bytes on Sapphire's
 *  UTF-8 text path. */
static const uint16_t cp437_high[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

/** Writes a .DOC byte as UTF-8, returning its length. */
static size_t cp437_to_utf8(uint8_t b, char out[4])
{
    unsigned cp = b < 0x80 ? b : cp437_high[b - 0x80];

    if(cp < 0x80)
    {
        out[0] = (char)cp;
        return 1;
    }

    if(cp < 0x800)
    {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }

    out[0] = (char)(0xE0 | (cp >> 12));
    out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[2] = (char)(0x80 | (cp & 0x3F));
    return 3;
}

/** The display width of one document byte, for doc.c's column functions: the byte's own advance in
 *  the document's font, measured per character as the original's proportional width table does; in
 *  symbols mode every byte is one grid cell. */
static int char_advance(uint8_t b, void *ctx)
{
    (void)ctx;

    if(doc.symbols) return grid_w;

    return advance_table[b];
}

/** Measures the document font's per-byte advances, its grid cell and its line height. */
static void rebuild_advances(sap_handle *h)
{
    char utf8[4];
    int  w = 0, hgt = 0;

    sap_draw_text_measure(h, doc_font, "0", 1, &grid_w, NULL);

    if(grid_w <= 0) grid_w = 8;

    for(int b = 0; b < 256; b++)
    {
        advance_table[b] = 0;

        if(!wt_byte_is_cell((uint8_t)b)) continue;

        /* The blank character measures as a space. */
        size_t n = cp437_to_utf8(b == 0x00 ? (uint8_t)' ' : (uint8_t)b, utf8);

        w = 0;
        sap_draw_text_measure(h, doc_font, utf8, n, &w, &hgt);
        advance_table[b] = w > 0 ? w : grid_w;
    }

    sap_draw_text_measure(h, doc_font, "", 0, NULL, &line_h);

    if(line_h <= 0) line_h = 16;
}

/** The display line idx and the cursor's line, 0-based. */
static int cursor_line(void)
{
    wt_line ln;
    return wt_doc_line_of(&doc, doc.cursor, &ln);
}

/** Draws one cell's character with its attribute effects. */
static void draw_cell_char(sap_handle *h, uint8_t b, unsigned state, int x, int y, const sap_theme *theme)
{
    char          utf8[4];
    size_t        n = cp437_to_utf8(b, utf8);
    sap_text_attr attr;

    memset(&attr, 0, sizeof(attr));

    if(state & WT_ATTR_BOLD)      attr.effects |= SAP_TEXT_BOLD;
    if(state & WT_ATTR_ITALIC)    attr.effects |= SAP_TEXT_ITALIC;
    if(state & WT_ATTR_UNDERLINE) attr.effects |= SAP_TEXT_UNDERLINED;

    sap_draw_text_ex(h, the_screen, doc_font, x, y, utf8, n, theme->text, (sap_colour){0, 0, 0, 0},
                     attr.effects ? &attr : NULL);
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
static void draw_symbols_cell(sap_handle *h, uint8_t b, unsigned *state, int x, int y, const sap_theme *theme)
{
    sap_colour ink = theme->text;

    switch(b)
    {
        case 0x12:
            glyph_bowtie(h, x, y, grid_w, line_h, ink, !(*state & WT_ATTR_BOLD));
            *state ^= WT_ATTR_BOLD;
            return;
        case 0x1D:
            glyph_arrow(h, x, y, grid_w, line_h, ink);
            *state ^= WT_ATTR_ITALIC;
            return;
        case 0x1F:
            glyph_tri_down(h, x, y, grid_w, line_h, ink);
            *state ^= WT_ATTR_UNDERLINE;
            return;
        case 0x14:
            glyph_pilcrow(h, x, y, grid_w, line_h, ink);
            *state = 0;
            return;
        default:
            if(!wt_byte_is_cell(b))
            {
                sap_draw_fill(h, the_screen, (sap_rect){x + grid_w / 2 - 1, y + line_h / 2 - 1, 2, 2}, ink);
                return;
            }
            if(b == 0x00) return; /* the blank character */
            draw_cell_char(h, b, *state, x, y, theme);
            return;
    }
}

/** Draws one display line: its cells at their per-character widths with their attribute effects,
 *  the selection inverted, the marker glyphs in symbols mode, and the cursor when it rests here. */
static void draw_text_line(sap_handle *h, int idx, const sap_theme *theme)
{
    wt_line ln;
    sap_rect area = text_area(h);

    if(!wt_doc_line_at(&doc, idx, &ln)) return;

    int y = area.y + (idx - doc.top) * line_h;

    sap_draw_fill(h, the_screen, (sap_rect){area.x - 4, y, area.w + 8, line_h}, theme->paper);

    unsigned state = wt_attr_state_at(&doc, ln.start);
    int      x     = area.x + left_margin;

    for(size_t p = ln.start; p < ln.end; p++)
    {
        uint8_t b = doc.buf[p];

        if(doc.symbols)
        {
            draw_symbols_cell(h, b, &state, x, y, theme);
            x += grid_w;
            continue;
        }

        switch(b)
        {
            case 0x14: state = 0; continue; /* zero-width; the state resets at the paragraph end */
            case 0x12: state ^= WT_ATTR_BOLD; continue;
            case 0x1D: state ^= WT_ATTR_ITALIC; continue;
            case 0x1F: state ^= WT_ATTR_UNDERLINE; continue;
            default: break;
        }

        if(!wt_byte_is_cell(b)) continue; /* other zero-width bytes: no cell, not drawn */

        if(b != 0x00) /* the blank character takes its cell but draws nothing */
            draw_cell_char(h, b, state, x, y, theme);

        x += advance_table[b];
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
                    sap_draw_invert(h, the_screen, (sap_rect){x0, y, x1 - x0, line_h});
            }
        }
    }

    if(cursor_on && idx == cursor_line())
    {
        int ccol = wt_doc_col_of(&doc, &ln, doc.cursor);

        sap_draw_fill(h, the_screen, (sap_rect){area.x + left_margin + ccol, y, 2, line_h}, theme->text);
    }
}

/** The status line: "Page N Line M", the line being the cursor's; in symbols mode the original's
 *  note instead. The pagination flag comes from the document's .FMT companion (D501) — with
 *  pagination off the original shows the line alone — and the page number stays 1 until the
 *  Pagination increment. */
static void draw_status(sap_handle *h, const sap_theme *theme)
{
    sap_rect content = content_rect(h);
    int      sh      = status_height(h);
    sap_rect status  = {content.x, content.y + content.h - sh, content.w, sh};
    char     text[64];

    sap_draw_fill(h, the_screen, status, theme->paper);
    sap_draw_fill(h, the_screen, (sap_rect){status.x, status.y, status.w, 1}, theme->text);

    if(doc.symbols)
        snprintf(text, sizeof(text), "%s", WT_STR(WT_STR_SYMBOLS_NOTE));
    else if(page_format.pagination)
        snprintf(text, sizeof(text), WT_STR(WT_STR_STATUS), 1, cursor_line() + 1);
    else
        snprintf(text, sizeof(text), WT_STR(WT_STR_STATUS_LINE), cursor_line() + 1);

    sap_draw_text(h, the_screen, NULL, status.x + 8, status.y + 4, text, strlen(text), theme->text,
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

static void draw_doc(sap_handle *h)
{
    const sap_theme *theme   = sap_theme_get(h);
    sap_rect         content = content_rect(h);

    if(!doc_win) return;

    sap_draw_set_window(h, doc_win);

    if(full_dirty)
    {
        int rows = visible_rows(h);

        sap_draw_fill(h, the_screen, content, theme->paper);

        draw_ruler(h, theme);

        for(int i = 0; i < rows; i++) draw_text_line(h, doc.top + i, theme);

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

        if(lo <= hi && hi >= doc.top && lo < doc.top + rows)
            y = area.y + (lo - doc.top) * line_h;

        sap_rect dmg = {content.x, y, content.w, content.y + content.h - y};

        sap_draw_clip(h, the_screen, dmg);

        if(lo <= hi && hi >= doc.top && lo < doc.top + rows)
            for(int i = lo; i <= hi; i++) draw_text_line(h, i, theme);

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
    int rows  = visible_rows(h);
    int total = wt_doc_line_count(&doc);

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

/** The Font menu's commands and Edit's Move, Copy and Delete act on a selection, so the original
 *  dims them without one (its tutorial says so); they light up when there is one. Selection is
 *  disabled while the symbols show, as the original's status note has it. */
static void sync_menu_states(void)
{
    size_t s, e;
    bool   sel = !doc.symbols && wt_doc_selection(&doc, &s, &e);
    sap_object *items[] = {move_item, copy_item, delete_item, normal_item, bold_item, italic_item, underline_item};

    for(unsigned i = 0; i < sizeof(items) / sizeof(items[0]); i++)
        if(items[i]) items[i]->state = sel ? 0 : SAP_OBJ_STATE_DISABLED;
}

/** Ticks the Font menu's size item the document's size is on. */
static void sync_size_marks(void)
{
    for(unsigned i = 0; i < WT_ITEMS(size_defs); i++)
        if(size_defs[i].item)
            size_defs[i].item->state = size_defs[i].size == doc_size ? SAP_OBJ_STATE_CHECKED : 0;
}

/** Sets the document's type size: reloads the font, remeasures and redraws. */
static void set_doc_size(sap_handle *h, int size)
{
    doc_size = size;

    if(doc_font)
    {
        sap_font_free(h, doc_font);
        doc_font = NULL;
    }

    doc_font = sap_font_load(h, "ARIMO.TTF", doc_size);

    rebuild_advances(h);
    mark_full();
    sync_scrollbar(h);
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

/** Runs a command; returns false when the program must end. */
static bool dispatch_command(sap_handle *h, int command)
{
    switch(command)
    {
        case WT_CMD_QUIT: return false;

        case WT_CMD_INFO: sap_dialog_alert(h, SAP_ICON_NOTE, WT_STR(WT_STR_ABOUT), WT_STR(WT_STR_BTN_OK), 0); break;

        case WT_CMD_NEW:
            if(tabs_win) tabs_panel_close(h);
            wt_doc_clear(&doc);
            load_format(NULL);
            sap_window_set_title(h, doc_win, WT_STR(WT_STR_UNTITLED_TITLE));
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_OPEN:
        {
            char path[128];

            /* Wired early so the .DOC reading can be tried; the whole file-command set, with Save,
             * Save As, Abandon and the .BAK backups, comes with its own increment. */
            if(!sap_file_selector(h, WT_STR(WT_STR_OPEN_TITLE), last_dir, "*.DOC", path, sizeof(path))) break;

            if(!wt_doc_load(&doc, path))
            {
                sap_dialog_alert(h, SAP_ICON_STOP, WT_STR(WT_STR_CANNOT_OPEN), WT_STR(WT_STR_BTN_OK), 0);
                break;
            }

            note_dir(path);
            if(tabs_win) tabs_panel_close(h);
            load_format(path);
            sap_window_set_title(h, doc_win, doc.path);
            mark_full();
            sync_scrollbar(h);
            break;
        }

        case WT_CMD_GRAPHICS:
            graphics_on = !graphics_on;
            sync_toggle_texts();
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

        case WT_CMD_NORMAL:
            wt_doc_attr_normal(&doc);
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_BOLD:
            wt_doc_attr_toggle(&doc, WT_ATTR_BOLD);
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_ITALIC:
            wt_doc_attr_toggle(&doc, WT_ATTR_ITALIC);
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_UNDERLINE:
            wt_doc_attr_toggle(&doc, WT_ATTR_UNDERLINE);
            mark_full();
            sync_scrollbar(h);
            break;

        case WT_CMD_REFORMAT:
        {
            int old_line = cursor_line();

            wt_doc_reformat(&doc, wrap_width(h));
            mark_full();
            cursor_moved(h, old_line);
            break;
        }

        case WT_CMD_SIZE_10: set_doc_size(h, 10); break;
        case WT_CMD_SIZE_12: set_doc_size(h, 12); break;
        case WT_CMD_SIZE_14: set_doc_size(h, 14); break;
        case WT_CMD_SIZE_16: set_doc_size(h, 16); break;
        case WT_CMD_SIZE_20: set_doc_size(h, 20); break;
        case WT_CMD_SIZE_24: set_doc_size(h, 24); break;

        case WT_CMD_SYMBOLS:
            doc.symbols = !doc.symbols;
            if(doc.symbols) wt_doc_sel_clear(&doc); /* selection is disabled while symbols show */
            mark_full();
            sync_scrollbar(h);
            break;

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
        case WT_KEY_ALT_F5:  return WT_CMD_MOVE;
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

/** Enter: the paragraph-end symbol 0x14 with its CR-LF, as the original inserts at Enter. The
 *  cursor never rests after a trailing zero-width run (doc.c normalizes it back over one), so
 *  inserting here opens a new empty paragraph below rather than doubling the marker. */
static void wt_enter(void)
{
    static const uint8_t para_end[] = {0x14, '\r', '\n'};

    wt_doc_insert(&doc, para_end, sizeof(para_end));
}

/** Handles a key; returns false when the program must end. Typing keys insert their byte, the
 *  navigation keys move the cursor over the cells, and the original's shortcut keys choose their
 *  commands. */
static bool handle_key(sap_handle *h, const sap_event *e)
{
    int command = key_command(e->key);

    if(command) return dispatch_command(h, command);

    int  old_line = cursor_line();
    int  before   = wt_doc_line_count(&doc);
    bool handled  = true;
    bool typed    = false;

    switch(e->key)
    {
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
            int     space_w = advance_table[' '];
            int     cur, next = -1;

            if(space_w <= 0) space_w = 1;

            wt_doc_line_of(&doc, doc.cursor, &ln);
            cur = left_margin + wt_doc_col_of(&doc, &ln, doc.cursor);

            for(int i = 0; i < tab_count; i++)
                if(tab_stops[i] > cur && tab_stops[i] <= eff_right_margin(h)) { next = tab_stops[i]; break; }

            int n = 1;

            if(next >= 0) n = (next - cur + space_w - 1) / space_w;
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
                wt_doc_insert(&doc, spaces, (size_t)n);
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
            break;

        default:
        {
            unsigned low = e->key & 0xFF;

            /* A typing key: its ASCII (or CP437) byte. The grey keys carry 0xE0 in the low byte and
             * Ctrl+Backspace 0x7F; neither types. Typing de-selects first. */
            if(low >= 0x20 && low != 0x7F && low != 0xE0)
            {
                uint8_t b = (uint8_t)low;

                if(doc.sel_anchor != WT_SEL_NONE)
                {
                    wt_doc_sel_clear(&doc);
                    mark_full();
                }

                wt_doc_insert(&doc, &b, 1);
                typed = true;
            }
            else handled = false;
            break;
        }
    }

    if(!handled) return true;

    /* Typing at the margin wraps, as the original does even with Auto-Reformat off: the line
     * splits at the last space before the width. With Auto-Reformat on, a typed char reformats the
     * whole paragraph instead. */
    if(typed)
    {
        if(autoreformat_on)
        {
            wt_doc_reformat(&doc, wrap_width(h));
            mark_full();
        }
        else if(wt_doc_wrap_line(&doc, wrap_width(h))) mark_full();
    }

    /* A changed line count means lines below shifted: repair the whole text. */
    if(wt_doc_line_count(&doc) != before) mark_full();

    cursor_moved(h, old_line);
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

    /* The document's typeface: Sapphire's own TrueType proportional font at the document's size,
     * the default font when it cannot be loaded. */
    doc_font = sap_font_load(h, "ARIMO.TTF", doc_size);

    rebuild_advances(h);

    wt_doc_init(&doc);
    doc.advance = char_advance;

    load_format(NULL);
    doc_open_window(h);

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
                    cursor_on = !cursor_on;
                    mark_line(cursor_line());
                }
                break;

            case SAP_EVENT_MOUSE:
            {
                bool down = (e.buttons & SAP_MOUSE_LEFT) != 0;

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
                int rows = visible_rows(h);
                bool in_window = e.window == doc_win;
                bool in_rows = e.y >= area.y && e.y < area.y + rows * line_h;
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
                        drag_line0 = doc.top + (e.y - area.y) / line_h;
                        wt_doc_sel_lines(&doc, drag_line0, drag_line0);
                        mark_full();
                    }
                    else if(in_text)
                    {
                        int idx = doc.top + (e.y - area.y) / line_h;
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
                        int idx = doc.top + (e.y - area.y) / line_h;
                        wt_doc_sel_lines(&doc, drag_line0, idx);
                        mark_full();
                    }
                    else if(drag_sel && in_window)
                    {
                        int idx = doc.top + (e.y - area.y) / line_h;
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
                    if(drag_sel && doc.cursor != drag_anchor) wt_doc_sel_fix(&doc);

                    drag_sel   = false;
                    drag_lines = false;
                    mark_full();
                }
                else if(down && !mouse_down && doc.symbols && in_text)
                {
                    /* Symbols mode: the cursor moves, selection stays disabled. */
                    int idx = doc.top + (e.y - area.y) / line_h;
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
                /* The one document window closing ends the program, as GEM Write's quitting does. */
                if(e.window == doc_win) running = false;
                else if(e.window == tabs_win) tabs_panel_close(h);
                break;

            default: break;
        }

        sync_menu_states();
    }

    sap_event_timer(h, WT_TIMER_BLINK, 0);
    wt_doc_free(&doc);
    return 0;
}
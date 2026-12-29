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
 * as the clean room rule has it, and none of its code is translated or copied. This first increment
 * lays out the interface: the menu bar with the original's items, shortcuts and greyed-out states,
 * and the one document window with its full-path title, its vertical scroll bar and the
 * "Page N Line M" status line. The document, its text and the commands come in the next increments.
 */

#include "write.h"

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
#define WT_KEY_F7        0x4100
#define WT_KEY_F8        0x4200
#define WT_KEY_F9        0x4300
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

/* The Font menu's items apply an attribute to a selection, so they are greyed without one. */
static const wt_item_def font_items[] = {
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
                    default: break;
                }
            }

            append_child(pulldown, o);
        }

        append_child(&menu_root, title);
    }
}

/* ----- The document window. GEM Write holds one document at a time in one window, titled with the
 * document's full path, with a vertical scroll bar always shown and the "Page N Line M" status line
 * at the bottom; this increment's document is the empty untitled one. */

static sap_window *doc_win;
static sap_rect    doc_wr;
static sap_surface *the_screen;
static int         scroll_first; /* the first visible line */
static int         page = 1, line = 1;
static bool        doc_redraw;

/* The Page menu's toggle states, whose items name the opposite state. */
static bool graphics_on     = true;
static bool autoreformat_on = false;
static bool insert_mode_on  = false;
static bool ruler_on        = false;

static sap_rect content_rect(sap_handle *h)
{
    sap_rect c       = sap_window_content(h, doc_win);
    sap_rect content = {doc_wr.x + c.x, doc_wr.y + c.y, c.w, c.h};
    return content;
}

/* The status line's strip at the bottom of the content, as tall as a text line plus its padding. */
static int status_height(sap_handle *h)
{
    int line_h = 16;
    sap_draw_text_measure(h, NULL, "", 0, NULL, &line_h);
    return line_h + 6;
}

static void doc_sync_scrollbar(sap_handle *h)
{
    sap_rect content = content_rect(h);
    int      line_h  = 16;
    sap_draw_text_measure(h, NULL, "", 0, NULL, &line_h);

    int rows = (content.h - status_height(h)) / line_h;

    if(rows < 1) rows = 1;

    /* One line at least, so the bar stays shown as GEM Write's does even when the text fits. */
    sap_window_set_vscroll(h, doc_win, (sap_scroll){1, rows, scroll_first});
}

static void draw_doc(sap_handle *h)
{
    const sap_theme *theme   = sap_theme_get(h);
    sap_rect         content = content_rect(h);
    int              sh      = status_height(h);
    sap_rect         text    = {content.x, content.y, content.w, content.h - sh};
    sap_rect         status  = {content.x, content.y + content.h - sh, content.w, sh};

    sap_draw_set_window(h, doc_win);

    sap_draw_fill(h, the_screen, text, theme->paper);
    sap_draw_fill(h, the_screen, status, theme->paper);

    /* The status line's separator and its text, "Page N Line M" as the original's reads. */
    sap_draw_fill(h, the_screen, (sap_rect){status.x, status.y, status.w, 1}, theme->text);

    char text_buf[64];
    snprintf(text_buf, sizeof(text_buf), WT_STR(WT_STR_STATUS), page, line);
    sap_draw_text(h, the_screen, NULL, status.x + 8, status.y + 4, text_buf, strlen(text_buf), theme->text,
                  (sap_colour){0, 0, 0, 0});

    sap_draw_flush(h, content);
}

static void doc_open(sap_handle *h)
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
    doc_sync_scrollbar(h);
    doc_redraw = true;
}

/* ----- The commands. This increment wires Quit and Info; the rest answer when their own increments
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

/** Runs a command; returns false when the program must end. */
static bool dispatch_command(sap_handle *h, int command)
{
    switch(command)
    {
        case WT_CMD_QUIT: return false;

        case WT_CMD_INFO: sap_dialog_alert(h, SAP_ICON_NOTE, WT_STR(WT_STR_ABOUT), WT_STR(WT_STR_BTN_OK), 0); break;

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
        /* F8 (reformat the paragraph) and Ctrl+F3 (show/hide the symbols) come with the word wrap and
         * the attributes increments. */
        default:             return 0;
    }
}

int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    wt_strings_load(h);
    build_menu(h);
    sap_menu_bar_set(h, &menu_root);
    sync_toggle_texts();

    the_screen = sap_draw_screen(h);

    doc_open(h);

    bool running = true;

    while(running)
    {
        if(doc_win && doc_redraw)
        {
            draw_doc(h);
            doc_redraw = false;
        }

        sap_event e;
        sap_event_wait(h, &e, 100);

        switch(e.kind)
        {
            case SAP_EVENT_MENU: running = dispatch_command(h, e.command); break;

            case SAP_EVENT_KEY:
            {
                int command = key_command(e.key);

                if(command) running = dispatch_command(h, command);
                break;
            }

            case SAP_EVENT_SCROLLED:
                /* The host moved the bar itself and names the part and the new first line (D253). */
                if(e.window == doc_win &&
                   (e.rect.x == SAP_PART_UP || e.rect.x == SAP_PART_DOWN || e.rect.x == SAP_PART_PAGE_UP ||
                    e.rect.x == SAP_PART_PAGE_DOWN || e.rect.x == SAP_PART_VSLIDER))
                {
                    scroll_first = e.rect.y;
                    doc_redraw   = true;
                }
                break;

            case SAP_EVENT_SIZED:
            case SAP_EVENT_MOVED:
                if(e.window == doc_win && e.rect.w > 0 && e.rect.h > 0)
                {
                    doc_wr      = e.rect;
                    doc_redraw  = true;
                    doc_sync_scrollbar(h);
                }
                break;

            case SAP_EVENT_REDRAW:
                if(!e.window || e.window == doc_win) doc_redraw = true;
                break;

            case SAP_EVENT_CLOSED:
                /* The one document window closing ends the program, as GEM Write's quitting does. */
                if(e.window == doc_win) running = false;
                break;

            default: break;
        }
    }

    return 0;
}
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
 * @file ui.c
 * @brief SYSINFO's screens: the menu bar, the list of pages on the left, the page shown on the right, and the status
 * bar.
 *
 * A page is collected when it is first shown and kept until F5 collects it again. Its document is laid out for the
 * width of its window: headings in the headings' colour with a line after them, names in the window's colour and
 * values brighter, bars as gauges. Tab moves between the two windows; the mouse selects pages and scrolls.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/dos64.h>
#include <tui/tui.h>

#include "sysinfo.h"

#define SIDEBAR 24  ///< Columns of the list of pages, its frame included.

enum
{
    COMMAND_SAVE = 1,
    COMMAND_REFRESH,
    COMMAND_EXIT,
    COMMAND_ABOUT,
};

static const tui_menu_item file_items[] = {
    {"&Save report...", "Ctrl+S",    COMMAND_SAVE,                  0},
    {       "&Refresh",     "F5", COMMAND_REFRESH,                  0},
    {               "",     NULL,               0, TUI_ITEM_SEPARATOR},
    {          "E&xit",    "Esc",    COMMAND_EXIT,                  0},
};

static const tui_menu_item help_items[] = {
    {"&About SYSINFO...", "F1", COMMAND_ABOUT, 0},
};

static tui_menu menus[] = {
    {"&File", file_items, sizeof(file_items) / sizeof(file_items[0])},
    {"&Help", help_items, sizeof(help_items) / sizeof(help_items[0])},
};

static tui_menu_bar bar = {menus, 2, 0};

/** What the program shows. */
typedef struct
{
    tui_screen screen;
    tui_table  list;
    int        shown;  ///< The page whose document is laid out.
    doc        page;
    doc_lines  lines;
    int        top;          ///< The first line shown.
    bool       on_document;  ///< The document's window has the focus.
} ui;

static const tui_column page_column[] = {
    {"", 0, false}
};

static const char *page_name(void *context, unsigned row, unsigned column)
{
    (void)context;
    (void)column;
    return pages[row].name;
}

static tui_rect list_rect(const ui *u) { return (tui_rect){2, 1, (int)u->screen.rows - 4, SIDEBAR - 2}; }

static tui_rect document_rect(const ui *u)
{ return (tui_rect){2, SIDEBAR + 1, (int)u->screen.rows - 4, (int)u->screen.columns - SIDEBAR - 2}; }

/** Collects the page selected, when it is another, or again with @p again. */
static void collect(ui *u, bool again)
{
    if(u->shown == u->list.selected && !again) return;

    tui_status(&u->screen, "Collecting...");
    tui_flush(&u->screen);

    doc_lines_free(&u->lines);
    doc_free(&u->page);
    doc_init(&u->page);
    pages[u->list.selected].collect(&u->page);

    // A column for the scroll bar.
    doc_layout(&u->page, document_rect(u).columns - 1, &u->lines);
    u->shown = u->list.selected;
    u->top   = 0;
}

static void draw_line(ui *u, int row, int column, int width, const doc_line *l)
{
    const tui_theme *t     = u->screen.theme;
    int              split = l->split < width ? l->split : width;

    switch(l->kind)
    {
        case LINE_HEADING:
        {
            int n = tui_text(&u->screen, row, column, width, l->text, t->heading, false);

            if(n + 1 < width)
            {
                tui_put(&u->screen, row, column + n, ' ', t->list);

                for(int i = n + 1; i < width; i++)
                    tui_put(&u->screen, row, column + i, tui_line(&u->screen, 0xC4), t->heading);
            }

            break;
        }
        case LINE_PAIR:
            tui_text(&u->screen, row, column, split, l->text, t->list, false);

            if((int)strlen(l->text) > split)
                tui_text(&u->screen, row, column + split, width - split, l->text + split, t->dialog_hotkey, false);

            break;
        case LINE_TABLE_HEADING:
            tui_text(&u->screen, row, column, width, l->text, t->heading, false);
            break;
        case LINE_BAR:
        {
            int length = (int)strlen(l->text), end = split + l->width;

            tui_text(&u->screen, row, column, split, l->text, t->list, false);

            if(end <= width)
                tui_gauge(&u->screen, row, column + split, l->width, l->amount, l->maximum, NULL, t->progress,
                          t->progress_done);

            if(end + 1 < width && length > end)
                tui_text(&u->screen, row, column + end + 1, width - end - 1, l->text + end + 1, t->dialog_hotkey,
                         false);

            break;
        }
        default:
            tui_text(&u->screen, row, column, width, l->text, t->list, false);
            break;
    }
}

static void draw(ui *u)
{
    const tui_theme *t     = u->screen.theme;
    int              rows  = (int)u->screen.rows;
    tui_rect         left  = {1, 0, rows - 2, SIDEBAR};
    tui_rect         right = {1, SIDEBAR, rows - 2, (int)u->screen.columns - SIDEBAR};
    tui_rect         body  = document_rect(u);

    tui_menu_bar_draw(&u->screen, &bar, -1, false);

    // The window with the focus has a double frame.
    tui_fill(&u->screen, left, ' ', t->list);
    tui_frame(&u->screen, left, t->list, !u->on_document, "Pages", t->list);
    tui_table_draw(&u->screen, list_rect(u), &u->list, !u->on_document);

    tui_fill(&u->screen, right, ' ', t->list);
    tui_frame(&u->screen, right, t->list, u->on_document, pages[u->shown].name, t->list);

    for(int r = 0; r < body.rows && u->top + r < (int)u->lines.count; r++)
        draw_line(u, body.row + r, body.column, body.columns - 1, &u->lines.lines[u->top + r]);

    if((int)u->lines.count > body.rows)
        tui_scroll_bar(&u->screen, body.row, body.column + body.columns - 1, body.rows, u->top, (int)u->lines.count,
                       body.rows, t->list);

    tui_status(&u->screen, "F1=About  F5=Refresh  Tab=Window  Ctrl+S=Save report  Alt=Menu  Esc=Exit");

    // No text cursor: nothing here is typed in.
    u->screen.backend.cursor(u->screen.backend.context, 0, 0, false);
}

static void scroll(ui *u, int lines)
{
    int shown = document_rect(u).rows, last = (int)u->lines.count - shown;

    u->top += lines;

    if(u->top > last) u->top = last;

    if(u->top < 0) u->top = 0;
}

/** Keys and the mouse for the document's window. */
static bool document_event(ui *u, const tui_event *e)
{
    tui_rect r = document_rect(u);

    if(e->kind == TUI_EVENT_MOUSE)
    {
        if(e->row < r.row || e->row >= r.row + r.rows || e->column < r.column || e->column >= r.column + r.columns)
            return false;

        if(e->wheel) scroll(u, 3 * e->wheel);

        // Its scroll bar: arrows a line, the track a page.
        if((e->pressed || e->repeat) && e->column == r.column + r.columns - 1)
        {
            int line = e->row - r.row;

            scroll(u, line == 0 ? -1 : line == r.rows - 1 ? 1 : line < r.rows / 2 ? -r.rows : r.rows);
        }

        if(e->pressed) u->on_document = true;

        return true;
    }

    if(!u->on_document || e->kind != TUI_EVENT_KEY) return false;

    switch(e->key)
    {
        case TUI_KEY_UP:
            scroll(u, -1);
            break;
        case TUI_KEY_DOWN:
            scroll(u, 1);
            break;
        case TUI_KEY_PAGE_UP:
            scroll(u, -r.rows);
            break;
        case TUI_KEY_PAGE_DOWN:
            scroll(u, r.rows);
            break;
        case TUI_KEY_HOME:
            u->top = 0;
            break;
        case TUI_KEY_END:
            scroll(u, (int)u->lines.count);
            break;
        default:
            return false;
    }

    return true;
}

static void save(ui *u)
{
    char        path[128]  = "SYSINFO.TXT";
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&File name:"},
        {.kind = TUI_FIELD, .row = 1, .column = 14, .width = 36, .text = path, .size = sizeof(path)},
        {.kind = TUI_BUTTON, .row = 3, .column = 12, .width = 10, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 3, .column = 28, .width = 10, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {"Save report", -1, -1, 7, 56, controls, 4, 1, false};

    if(tui_dialog_run(&u->screen, &dialog) != 1 || !path[0]) return;

    tui_status(&u->screen, "Writing the report...");
    tui_flush(&u->screen);

    char text[200];

    if(sysinfo_report(path))
    {
        snprintf(text, sizeof(text), "The report is written in\n%s.", path);
        tui_message(&u->screen, "Save report", text, "OK", false);
    }
    else
    {
        snprintf(text, sizeof(text), "%s cannot be written.", path);
        tui_message(&u->screen, "Save report", text, "OK", true);
    }

    // The report collected every page again: so does the window.
    collect(u, true);
}

static void about(ui *u)
{
    char text[400];

    snprintf(text, sizeof(text),
             "SYSINFO, DOS64's system information\n\n"
             "PCI names: pci.ids %s\nUSB names: usb.ids %s\n\n"
             "The PCI ID Database, by Martin Mares and Albert Pool,\nand the Linux USB ID Repository.",
             sysinfo_names ? ids_pci_version(sysinfo_names) : "(none)",
             sysinfo_names ? ids_usb_version(sysinfo_names) : "(none)");
    tui_message(&u->screen, "About SYSINFO", text, "OK", false);
}

int sysinfo_ui(bool mono)
{
    static ui u;

    if(!tui_dos64_open(&u.screen, mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("The screen cannot be used.\n");
        return 1;
    }

    u.list =
        (tui_table){.columns = page_column, .column_count = 1, .rows = page_count, .cell = page_name, .selected = 0};
    u.shown = -1;
    doc_init(&u.page);
    collect(&u, false);

    for(;;)
    {
        tui_event e;
        int       command = 0;

        draw(&u);

        if(!tui_event_next(&u.screen, &e, true)) continue;

        if(tui_menu_opens(&bar, &e)) { command = tui_menu_run(&u.screen, &bar, &e); }
        else if(e.kind == TUI_EVENT_KEY)
        {
            if(e.key == 27 || (e.key == 'X' && (e.modifiers & TUI_MOD_ALT)))
                command = COMMAND_EXIT;
            else if(e.key == TUI_KEY_F1)
                command = COMMAND_ABOUT;
            else if(e.key == TUI_KEY_F1 + 4)
                command = COMMAND_REFRESH;
            else if(e.key == 19)  // Ctrl+S.
                command = COMMAND_SAVE;
            else if(e.key == '\t' || e.key == TUI_KEY_BACKTAB)
                u.on_document = !u.on_document;
        }

        switch(command)
        {
            case COMMAND_EXIT:
                doc_lines_free(&u.lines);
                doc_free(&u.page);
                tui_dos64_close(&u.screen);
                return 0;
            case COMMAND_ABOUT:
                about(&u);
                continue;
            case COMMAND_REFRESH:
                collect(&u, true);
                continue;
            case COMMAND_SAVE:
                save(&u);
                continue;
            default:
                break;
        }

        if(document_event(&u, &e)) continue;

        bool clicked = e.kind == TUI_EVENT_MOUSE && e.pressed && e.column < SIDEBAR;

        if(tui_table_event(&u.list, list_rect(&u), &e, !u.on_document))
        {
            if(clicked) u.on_document = false;

            collect(&u, false);
        }
    }
}
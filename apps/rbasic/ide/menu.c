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
 * @file menu.c
 * @brief QBasic's menu bar and menus, as QBasic 1.1 draws them: their places, widths, colours and status line.
 *
 * Measured on QBasic 1.1: the titles start at column 3, two blanks apart, Help at the right end; a menu's box starts
 * a column before its title's highlight (Help's ends at column 77), each of its own width; a checked item has a bullet
 * before it; the status line says what the highlighted item does. lib/tui's menus are MS-DOS EDIT's, whose widths
 * follow their items, so the IDE draws QBasic's itself with lib/tui's cells.
 */

#include <stdio.h>
#include <string.h>

#include "ide/ide.h"

typedef struct
{
    const char *label;  ///< With '&' before its letter; NULL for a separator.
    const char *shortcut;
    int         command;
    const char *help;  ///< What the status line says of it.
} item;

typedef struct
{
    const char *label;
    const item *items;
    int         count;
    int         width;  ///< The box's, its frame included.
} menu;

static const item file_items[] = {
    {       "&New", NULL,     CMD_NEW, "Removes currently loaded file from memory"},
    {   "&Open...", NULL,    CMD_OPEN,                "Loads new file into memory"},
    {      "&Save", NULL,    CMD_SAVE,                        "Saves current file"},
    {"Save &As...", NULL, CMD_SAVE_AS,    "Saves current file with specified name"},
    {         NULL, NULL,           0,                                        NULL},
    {  "&Print...", NULL,   CMD_PRINT,                     "Prints specified text"},
    {         NULL, NULL,           0,                                        NULL},
    {      "E&xit", NULL,    CMD_EXIT,           "Exits editor and returns to DOS"},
};

static const item edit_items[] = {
    {            "Cu&t", "Shift+Del",          CMD_CUT,      "Deletes selected text and copies it to buffer"},
    {           "&Copy",  "Ctrl+Ins",         CMD_COPY,                     "Copies selected text to buffer"},
    {          "&Paste", "Shift+Ins",        CMD_PASTE,        "Inserts buffer contents at current location"},
    {          "Cl&ear",       "Del",        CMD_CLEAR, "Deletes selected text without copying it to buffer"},
    {              NULL,        NULL,                0,                                                 NULL},
    {     "New &SUB...",        NULL,      CMD_NEW_SUB,                "Opens a window for a new subprogram"},
    {"New &FUNCTION...",        NULL, CMD_NEW_FUNCTION,        "Opens a window for a new FUNCTION procedure"},
};

static const item view_items[] = {
    {      "&SUBs...", "F2",   CMD_SUBS,    "Displays a loaded SUB or FUNCTION"},
    {        "S&plit", NULL,  CMD_SPLIT, "Divides screen into two View windows"},
    {"&Output Screen", "F4", CMD_OUTPUT,               "Displays output screen"},
};

static const item search_items[] = {
    {         "&Find...", NULL,   CMD_FIND,                                       "Finds specified text"},
    {"&Repeat Last Find", "F3", CMD_REPEAT, "Finds next occurrence of text specified in previous search"},
    {       "&Change...", NULL, CMD_CHANGE,                           "Finds and changes specified text"},
};

// QBasic 1.1's three, then QuickBASIC 4.5's Modify COMMAND$ and Make EXE File, which RBASIC adds (D336).
static const item run_items[] = {
    {             "&Start", "Shift+F5",    CMD_START,                                           "Runs current program"},
    {           "&Restart",       NULL,  CMD_RESTART, "Clears variables in preparation for restarting single stepping"},
    {          "&Continue",       "F5", CMD_CONTINUE,                              "Continues execution after a break"},
    {"Modify COMMAND&$...",       NULL,  CMD_COMMAND,                       "Sets the text COMMAND$ gives the program"},
    {                 NULL,       NULL,            0,                                                             NULL},
    {  "Make E&XE File...",       NULL, CMD_MAKE_EXE,                                "Creates executable file on disk"},
};

// clang-format off
static const item debug_items[] = {
    {"&Step", "F8", CMD_STEP, "Executes next program statement"},
    {"&Procedure Step", "F10", CMD_PROCEDURE_STEP, "Executes next program statement, tracing over procedure calls"},
    {NULL, NULL, 0, NULL},
    {"&Trace On", NULL, CMD_TRACE, "Highlights statement currently executing"},
    {NULL, NULL, 0, NULL},
    {"Toggle &Breakpoint", "F9", CMD_BREAKPOINT, "Sets/clears breakpoint at cursor location"},
    {"&Clear All Breakpoints", NULL, CMD_CLEAR_BREAKPOINTS, "Removes all breakpoints"},
    {"Set &Next Statement", NULL, CMD_NEXT_STATEMENT,
     "Makes the statement at the cursor the next statement to execute"},
};
// clang-format on

static const item options_items[] = {
    {     "&Display...", NULL,         CMD_DISPLAY,                "Changes display attributes"},
    {   "Help &Path...", NULL,       CMD_HELP_PATH,           "Sets search path for Help files"},
    {"&Syntax Checking", NULL, CMD_SYNTAX_CHECKING, "Turns editor's syntax checking on or off."},
};

static const item help_items[] = {
    {     "&Index",       NULL,    CMD_HELP_INDEX,                                           "Displays help index"},
    {  "&Contents",       NULL, CMD_HELP_CONTENTS,                               "Displays help table of contents"},
    {    "&Topic:",       "F1",    CMD_HELP_TOPIC, "Displays information about the Basic keyword the cursor is on"},
    {"Using &Help", "Shift+F1",    CMD_HELP_USING,             "Displays information about how to use online Help"},
    {         NULL,       NULL,                 0,                                                            NULL},
    {  "&About...",       NULL,         CMD_ABOUT,            "Displays product version and copyright information"},
};

#define COUNT(a) (int)(sizeof(a) / sizeof(a[0]))

static const menu menus[] = {
    {   "&File",    file_items,    COUNT(file_items), 18},
    {   "&Edit",    edit_items,    COUNT(edit_items), 24},
    {   "&View",    view_items,    COUNT(view_items), 25},
    { "&Search",  search_items,  COUNT(search_items), 28},
    {    "&Run",     run_items,     COUNT(run_items), 23},
    {  "&Debug",   debug_items,   COUNT(debug_items), 31},
    {"&Options", options_items, COUNT(options_items), 19},
    {   "&Help",    help_items,    COUNT(help_items), 29},
};

#define MENUS COUNT(menus)

/** Where menu @p index's highlight starts on the bar: QBasic's titles from column 3, Help at the right. */
static int title_column(const ide *e, int index)
{
    if(index == MENUS - 1) return (int)e->screen.columns - 7;

    int column = 2;

    for(int i = 0; i < index; i++) column += tui_label_width(menus[i].label) + 2;

    return column;
}

static int title_at(const ide *e, int column)
{
    for(int i = 0; i < MENUS; i++)
        if(column >= title_column(e, i) && column < title_column(e, i) + tui_label_width(menus[i].label) + 2) return i;

    return -1;
}

static int menu_of_letter(uint16_t key)
{
    char letter = (char)(key >= 'a' && key <= 'z' ? key - 32 : key);

    for(int i = 0; i < MENUS && key < 0x100; i++)
        if(tui_label_hotkey(menus[i].label) == letter) return i;

    return -1;
}

void ide_menu_bar_draw(ide *e, int highlighted, bool letters)
{
    tui_screen      *s = &e->screen;
    const tui_theme *t = s->theme;

    tui_fill(s, (tui_rect){0, 0, 1, (int)s->columns}, ' ', t->menu_bar);

    for(int i = 0; i < MENUS; i++)
    {
        bool    on     = i == highlighted;
        uint8_t normal = on ? t->menu_selected : t->menu_bar;
        uint8_t hot    = letters ? (on ? t->menu_selected_hotkey : t->menu_hotkey) : normal;
        int     column = title_column(e, i);

        tui_put(s, 0, column, ' ', normal);
        column += 1 + tui_label(s, 0, column + 1, menus[i].label, normal, hot);
        tui_put(s, 0, column, ' ', normal);
    }
}

bool ide_menu_opens(const ide *e, const tui_event *event)
{
    if(event->kind == TUI_EVENT_MOUSE) return event->pressed && event->row == 0 && title_at(e, event->column) >= 0;

    if(event->kind != TUI_EVENT_KEY) return false;

    if(event->key == TUI_KEY_ALT || (event->key == TUI_KEY_F1 + 9 && !event->modifiers)) return true;

    return (event->modifiers & TUI_MOD_ALT) && menu_of_letter(event->key) >= 0;
}

/** The box of menu @p index, its frame included. */
static tui_rect box_of(const ide *e, int index)
{
    int column = title_column(e, index) - 1;

    if(index == MENUS - 1) column = (int)e->screen.columns - 3 - menus[index].width + 1;

    return (tui_rect){1, column, menus[index].count + 2, menus[index].width};
}

/** Whether an item is disabled now. */
static bool disabled(const ide *e, int command)
{
    const rbe_view *v = e->active < 2 ? &e->views[e->active].view : &e->immediate.view;
    rbe_pos         from, to;
    bool            lines;
    bool            selected = e->active == 3 ? e->help.marking : rbe_selection(v, &from, &to, &lines);

    // The help window's text is only copied.
    if(e->active == 3 && (command == CMD_CUT || command == CMD_CLEAR || command == CMD_PASTE)) return true;

    switch(command)
    {
        case CMD_CUT:
        case CMD_COPY:
        case CMD_CLEAR:
            return !selected;
        case CMD_PASTE:
            return !e->clip;
        case CMD_CONTINUE:
            return false;
        case CMD_STEP:
        case CMD_PROCEDURE_STEP:
        case CMD_TRACE:
        case CMD_BREAKPOINT:
        case CMD_CLEAR_BREAKPOINTS:
        case CMD_NEXT_STATEMENT:
            // The debugger comes with later work (M26).
            return true;
        default:
            return false;
    }
}

static void draw_menu(ide *e, int index, int selected)
{
    tui_screen      *s   = &e->screen;
    const tui_theme *t   = s->theme;
    const menu      *m   = &menus[index];
    tui_rect         box = box_of(e, index);

    tui_fill(s, box, ' ', t->menu_bar);
    tui_frame(s, box, t->menu_bar, false, NULL, 0);
    tui_shadow(s, box);

    for(int i = 0; i < m->count; i++)
    {
        const item *it  = &m->items[i];
        int         row = box.row + 1 + i;

        if(!it->label)
        {
            tui_put(s, row, box.column, tui_line(s, 0xC3), t->menu_bar);

            for(int c = 1; c < box.columns - 1; c++) tui_put(s, row, box.column + c, tui_line(s, 0xC4), t->menu_bar);

            tui_put(s, row, box.column + box.columns - 1, tui_line(s, 0xB4), t->menu_bar);
            continue;
        }

        bool    on     = i == selected;
        bool    off    = disabled(e, it->command);
        uint8_t normal = on ? t->menu_selected : off ? t->menu_disabled : t->menu_bar;
        uint8_t hot    = off ? normal : on ? t->menu_selected_hotkey : t->menu_hotkey;

        tui_fill(s, (tui_rect){row, box.column + 1, 1, box.columns - 2}, ' ', normal);

        // Syntax Checking's bullet, as QBasic marks an option that is on.
        if(it->command == CMD_SYNTAX_CHECKING && e->options.syntax_checking)
            tui_put(s, row, box.column + 1, 0x07, normal);

        // Topic: names the word at the cursor, as QBasic's does.
        char topic[48];

        if(it->command == CMD_HELP_TOPIC)
        {
            char word[24];

            ide_help_word(e, word, sizeof(word));
            snprintf(topic, sizeof(topic), "&Topic: %s", word);
        }

        tui_label(s, row, box.column + 2, it->command == CMD_HELP_TOPIC ? topic : it->label, normal, hot);

        if(it->shortcut)
            tui_text(s, row, box.column + box.columns - 2 - (int)strlen(it->shortcut), box.columns, it->shortcut,
                     normal, false);
    }
}

/** The status line while an item is highlighted: F1 and what it does, the cursor's place after it. */
static void item_status(ide *e, const item *it)
{
    char text[96];

    snprintf(text, sizeof(text), " F1=Help %c %-50s", 0xB3, it && it->help ? it->help : "");
    ide_status(e, text);
}

static int step_item(const menu *m, int from, int step)
{
    for(int n = 0, at = from; n < m->count; n++)
    {
        at = (at + step + m->count) % m->count;

        if(m->items[at].label) return at;
    }

    return -1;
}

int ide_menu_run(ide *e, const tui_event *event)
{
    tui_screen *s       = &e->screen;
    int         current = 0, selected = -1, result = 0;
    bool        open = false, held = false, have = false;
    uint16_t   *saved = NULL;
    tui_rect    area  = {0};
    tui_event   ev    = *event;

    if(ev.kind == TUI_EVENT_KEY && (ev.modifiers & TUI_MOD_ALT) && menu_of_letter(ev.key) >= 0)
    {
        current = menu_of_letter(ev.key);
        open    = true;
    }
    else if(ev.kind == TUI_EVENT_MOUSE && ev.row == 0 && title_at(e, ev.column) >= 0)
    {
        current = title_at(e, ev.column);
        open    = true;
        held    = (ev.pressed & TUI_MOUSE_LEFT) != 0;
    }

    for(bool done = false; !done;)
    {
        if(saved)
        {
            tui_restore(s, area, saved);
            saved = NULL;
        }

        ide_menu_bar_draw(e, current, !open);

        if(open)
        {
            const menu *m = &menus[current];

            if(selected < 0 || !m->items[selected].label) selected = step_item(m, -1, 1);

            tui_rect box = box_of(e, current);

            area  = (tui_rect){box.row, box.column, box.rows + 1, box.columns + 2};
            saved = tui_save(s, area);
            draw_menu(e, current, selected);
            item_status(e, selected >= 0 ? &m->items[selected] : NULL);
        }
        else
            ide_status(e, " F1=Help   Enter=Display Menu   Esc=Cancel   Arrow=Next Item");

        tui_cursor(s, 0, 0, false);

        if(!have && !tui_event_next(s, &ev, true)) break;

        have = false;

        const menu *m = &menus[current];

        if(ev.kind == TUI_EVENT_MOUSE)
        {
            tui_rect box   = box_of(e, current);
            int      title = ev.row == 0 ? title_at(e, ev.column) : -1;
            int      it    = open && ev.row > box.row && ev.row < box.row + box.rows - 1 && ev.column > box.column &&
                                     ev.column < box.column + box.columns - 1
                                 ? ev.row - box.row - 1
                                 : -1;

            if(ev.wheel || ev.repeat) continue;

            if(ev.pressed || (ev.buttons && !ev.released))
            {
                if(ev.pressed) held = true;

                if(title >= 0 && (title != current || !open))
                {
                    current  = title;
                    selected = -1;
                    open     = true;
                }
                else if(it >= 0 && m->items[it].label)
                    selected = it;
                else if(title < 0 && it < 0 && ev.pressed)
                    done = true;
            }
            else if(ev.released && held)
            {
                held = false;

                if(it >= 0)
                {
                    if(m->items[it].label && !disabled(e, m->items[it].command))
                    {
                        result = m->items[it].command;
                        done   = true;
                    }
                }
                else if(title < 0)
                    done = true;
            }

            continue;
        }

        if(ev.kind != TUI_EVENT_KEY) continue;

        switch(ev.key)
        {
            case 27:
            case TUI_KEY_ALT:
                done = true;
                break;
            case TUI_KEY_F1 + 9:
                done = !ev.modifiers;
                break;
            case TUI_KEY_LEFT:
                current  = (current + MENUS - 1) % MENUS;
                selected = -1;
                break;
            case TUI_KEY_RIGHT:
                current  = (current + 1) % MENUS;
                selected = -1;
                break;
            case TUI_KEY_DOWN:
                if(!open)
                    open = true;
                else
                    selected = step_item(m, selected, 1);
                break;
            case TUI_KEY_UP:
                if(!open)
                    open = true;
                else
                    selected = step_item(m, selected, -1);
                break;
            case TUI_KEY_HOME:
                if(open) selected = step_item(m, -1, 1);
                break;
            case TUI_KEY_END:
                if(open) selected = step_item(m, 0, -1);
                break;
            case '\r':
                if(!open)
                    open = true;
                else if(selected >= 0 && !disabled(e, m->items[selected].command))
                {
                    result = m->items[selected].command;
                    done   = true;
                }
                break;
            default:
            {
                char letter = (char)(ev.key >= 'a' && ev.key <= 'z' ? ev.key - 32 : ev.key);

                if(!open || (ev.modifiers & TUI_MOD_ALT))
                {
                    int found = menu_of_letter(ev.key);

                    if(found >= 0)
                    {
                        current  = found;
                        selected = -1;
                        open     = true;
                    }

                    break;
                }

                for(int i = 0; i < m->count && ev.key < 0x100; i++)
                    if(m->items[i].label && tui_label_hotkey(m->items[i].label) == letter &&
                       !disabled(e, m->items[i].command))
                    {
                        result = m->items[i].command;
                        done   = true;
                        break;
                    }

                break;
            }
        }
    }

    if(saved) tui_restore(s, area, saved);

    e->menu_shown = result ? current : -1;
    ide_menu_bar_draw(e, e->menu_shown, false);
    return result;
}